// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// JUCE-side adapters for the native Windows outputs (Source/Output/win).
#include "WindowsBackends.h"

#if JUCE_WINDOWS
#include "win/WasapiExclusiveDevice.h"
#if NX_HAS_ASIO
 #include "win/AsioDevice.h"
#endif
#include <juce_events/juce_events.h>
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#undef DeviceCapabilities           // a winspool macro: it would rename nx::DeviceCapabilities below
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

namespace nx
{

namespace
{
    /** A message of the native devices (plain C++, French): translated whole, or its head before " : " (the name or
        number after it kept). Their keys are in en.json by hand: tools/i18n_extract.py skips Source/Output/win. */
    juce::String winText (const std::string& message)
    {
        const auto s = juce::String::fromUTF8 (message.c_str());
        if (tr (s) != s || ! s.contains (" : ")) return tr (s);
        return tr (s.upToLastOccurrenceOf (" : ", true, false)) + s.fromLastOccurrenceOf (" : ", false, false);
    }

    void postError (OutputBackend* b, const std::string& message)
    {
        auto msg = winText (message);
        std::weak_ptr<int> alive = b->lifeToken;
        juce::MessageManager::callAsync ([b, msg, alive]
        {
            if (! alive.expired() && b->onDeviceError) b->onDeviceError (msg);
        });
    }

//==============================================================================
class WasapiExclusiveBackend final : public OutputBackend
{
public:
    juce::String getTypeName() const override { return "WASAPI exclusif"; }
    // opened, started, stopped and closed on the engine's device thread, which holds COM (MTA) for its whole life:
    // the IAudioClient made there stays in that apartment, the render thread joins the same MTA
    bool wantsDeviceThread() const noexcept override { return true; }
    void deviceThreadStarted() override { comHeld = CoInitializeEx (nullptr, COINIT_MULTITHREADED); }
    void deviceThreadEnding() override { if (SUCCEEDED (comHeld)) CoUninitialize(); comHeld = E_FAIL; }

    juce::StringArray getDeviceNames() override
    {
        ids.clear();
        juce::StringArray names;
        for (auto& e : nxwin::enumerateRenderEndpoints())
        {
            auto n = juce::String::fromUTF8 (e.name.c_str());
            if (names.contains (n)) n << " (" << (names.size() + 1) << ")";
            names.add (n);
            ids[n] = e.id;
        }
        return names;
    }

    juce::String getStableId (const juce::String& name) override
    {
        const auto it = ids.find (name);
        return it != ids.end() ? juce::String (it->second.c_str()) : juce::String();
    }

    DeviceCapabilities probe (const juce::String& name) override
    {
        if (ids.empty()) getDeviceNames();
        DeviceCapabilities caps;
        const auto c = nxwin::probeExclusive (idFor (name), 2);
        for (auto r : c.sampleRates) caps.sampleRates.add (r);
        caps.maxBits = c.maxValidBits > 0 ? c.maxValidBits : 24;
        caps.exclusiveAvailable = ! c.sampleRates.empty();
        caps.outputChannels = nxwin::probeExclusive (idFor (name), 6).sampleRates.empty() ? 2 : 6;   // 5.1 endpoint or stereo
        caps.wireless = looksWireless (name);
        return caps;
    }

    bool open (const OutputConfig& c, juce::String& error) override
    {
        if (c.wire == WireFormat::NativeDsd) { error = "DSD natif : utilisez ASIO (ou DoP)"_t; return false; }
        if (ids.empty()) getDeviceNames();
        std::string err;
        if (! device.open (idFor (c.deviceName), c.sampleRate, c.numChannels, c.bufferFrames, err))
        {
            error = winText (err);
            return false;
        }
        status = {};
        status.open = true;
        status.backendName = getTypeName();
        status.deviceName = c.deviceName;
        status.sampleRate = device.getSampleRate();
        status.deviceBits = device.getValidBits();
        status.exactBits = device.getValidBits();
        status.exclusive = status.osMixerBypassed = true;
        status.wire = c.wire;
        status.bufferFrames = device.getBufferFrames();
        status.outputLatencySeconds = device.getLatencySeconds();
        status.detail = (c.wire == WireFormat::DoP ? juce::String ("DoP · "_t) : juce::String())
                        + "PCM entier " + juce::String (device.getValidBits()) + " bits"
                        + (device.getContainerBits() != device.getValidBits() ? " dans " + juce::String (device.getContainerBits()) : juce::String())
                        + " · exclusif"_t;
        return true;
    }

    bool start (RenderCallback* cb) override
    {
        return device.start ([cb] (int32_t* const* ch, int n, int f) { cb->renderInt (ch, n, f); },
                             [this] (const std::string& m) { postError (this, m); });
    }

    void stop() override  { device.stop(); }
    void close() override { device.close(); status.open = false; }
    OutputStatus getStatus() const override { return status; }

private:
    std::wstring idFor (const juce::String& name) const
    {
        auto it = ids.find (name);
        return it != ids.end() ? it->second : std::wstring();
    }

    nxwin::WasapiExclusiveDevice device;
    std::map<juce::String, std::wstring> ids;
    OutputStatus status;
    HRESULT comHeld = E_FAIL;
};

#if NX_HAS_ASIO
//==============================================================================
/** A thread in a COM single-threaded apartment with its own message loop. Every call to an ASIO driver runs here: the
    SDK creates the driver with CoCreateInstance in the caller's apartment, drivers expect to be driven from that one
    thread, and some post window messages to it. A call that does not come back in time is reported (the driver is
    then taken as hung and not called again), so neither the interface nor the device thread waits forever. */
class StaThread
{
public:
    StaThread() : st (std::make_shared<State>())
    {
        std::thread t ([s = st] { run (*s); });   // the thread shares the state: it may outlive this object
        id = t.get_id();
        th = std::move (t);
    }

    ~StaThread()
    {
        { std::lock_guard<std::mutex> l (st->m); st->quit = true; }
        SetEvent (st->wake);
        // a driver stuck in a call: its thread is left behind with the state it holds, so Aura can still quit
        if (st->hung) th.detach();
        else th.join();
    }

    /** Runs f on the STA thread. False when it did not finish within timeoutMs: the driver is then considered hung
        and later calls fail at once. f must own what it uses (shared pointers, copies): after a timeout it still runs. */
    bool call (std::function<void()> f, int timeoutMs)
    {
        if (std::this_thread::get_id() == id) { f(); return true; }
        if (st->hung) return false;
        auto job = std::make_shared<Job>();
        job->fn = std::move (f);
        { std::lock_guard<std::mutex> l (st->m); st->jobs.push_back (job); }
        SetEvent (st->wake);
        std::unique_lock<std::mutex> l (job->m);
        if (job->cv.wait_for (l, std::chrono::milliseconds (timeoutMs), [&job] { return job->done; })) return true;
        st->hung = true;
        return false;
    }

    bool isHung() const noexcept { return st->hung; }

private:
    struct Job
    {
        std::function<void()> fn;
        std::mutex m;
        std::condition_variable cv;
        bool done = false;
    };
    struct State
    {
        HANDLE wake = CreateEventW (nullptr, FALSE, FALSE, nullptr);
        std::mutex m;
        std::deque<std::shared_ptr<Job>> jobs;
        bool quit = false;
        std::atomic<bool> hung { false };
        ~State() { CloseHandle (wake); }
    };

    static void run (State& s)
    {
        const HRESULT hr = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        for (;;)
        {
            // drivers may post window messages to the thread that created them: pump them while idle
            MsgWaitForMultipleObjects (1, &s.wake, FALSE, 100, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&msg); DispatchMessageW (&msg); }
            std::deque<std::shared_ptr<Job>> todo;
            {
                std::lock_guard<std::mutex> l (s.m);
                todo.swap (s.jobs);
                if (s.quit && todo.empty()) break;
            }
            for (auto& j : todo)
            {
                j->fn();
                { std::lock_guard<std::mutex> jl (j->m); j->done = true; }
                j->cv.notify_all();
            }
        }
        if (SUCCEEDED (hr)) CoUninitialize();
    }

    std::shared_ptr<State> st;
    std::thread th;
    std::thread::id id;
};

//==============================================================================
class AsioBackend final : public OutputBackend
{
public:
    AsioBackend()
    {
        auto d = std::make_shared<std::shared_ptr<nxwin::AsioDevice>>();
        if (sta.call ([d] { *d = std::make_shared<nxwin::AsioDevice>(); }, 5000)) device = *d;
    }

    ~AsioBackend() override
    {
        // closed and unloaded on its own thread; if the driver is hung, whatever call holds it keeps it alive
        if (device != nullptr && ! sta.isHung()) sta.call ([dev = std::move (device)]() mutable { dev.reset(); }, 5000);
    }

    juce::String getTypeName() const override { return "ASIO"; }
    bool wantsDeviceThread() const noexcept override { return true; }

    juce::StringArray getDeviceNames() override
    {
        // the list read on the driver thread; a driver hung there: the last list known
        auto names = std::make_shared<std::vector<std::string>>();
        if (sta.call ([names] { *names = nxwin::AsioDevice::getDriverNames(); }, 3000))
        {
            cachedNames.clear();
            for (auto& n : *names) cachedNames.add (juce::String (n.c_str()));
        }
        return cachedNames;
    }

    DeviceCapabilities probe (const juce::String& name) override
    {
        DeviceCapabilities caps;
        auto c = std::make_shared<nxwin::AsioDevice::Capabilities>();
        auto dev = device;
        const auto n = name.toStdString();
        if (dev == nullptr || ! sta.call ([dev, c, n] { *c = dev->probe (n); }, 8000)) return caps;
        for (auto r : c->pcmRates) caps.sampleRates.add (r);
        for (auto r : c->dsdRates) caps.nativeDsdRates.add (r);
        caps.maxBits = c->sampleBits == 0 ? 24 : juce::jmax (16, c->sampleBits);
        caps.exclusiveAvailable = true;
        caps.outputChannels = c->outputs;
        return caps;
    }

    bool open (const OutputConfig& c, juce::String& error) override
    {
        struct Result { bool ok = false; std::string err; double rate = 0; int bits = 0, frames = 0; bool isFloat = false; double latency = 0; std::string format; };
        auto res = std::make_shared<Result>();
        auto dev = device;
        const auto n = c.deviceName.toStdString();
        const bool dsd = c.wire == WireFormat::NativeDsd;
        const double rate = c.sampleRate;
        const int channels = c.numChannels, buffer = c.bufferFrames;
        // some drivers take seconds to create their buffers (DSD mode); 8 s, under the engine's 10 s wait for its thread
        if (dev == nullptr || ! sta.call ([dev, res, n, dsd, rate, channels, buffer]
                                          {
                                              res->ok = dev->open (n, rate, channels, dsd, buffer, res->err);
                                              if (! res->ok) return;
                                              res->rate = dev->getSampleRate();
                                              res->bits = dev->getSampleBits();
                                              res->frames = dev->getBufferFrames();
                                              res->isFloat = dev->isFloatFormat();
                                              res->latency = dev->getLatencySeconds();
                                              res->format = dev->getFormatDescription();
                                          }, 8000))
        {
            error = hungMessage (c.deviceName);
            return false;
        }
        if (! res->ok) { error = winText (res->err); return false; }
        status = {};
        status.open = true;
        status.backendName = getTypeName();
        status.deviceName = c.deviceName;
        status.sampleRate = res->rate;
        status.deviceBits = res->bits;
        status.exactBits = res->isFloat ? 24 : res->bits;
        status.exclusive = true;
        status.osMixerBypassed = ! res->isFloat;
        status.wire = c.wire;
        status.bufferFrames = res->frames;
        status.outputLatencySeconds = res->latency;
        status.detail = (c.wire == WireFormat::DoP ? juce::String ("DoP · "_t) : juce::String()) + juce::String::fromUTF8 (res->format.c_str());
        return true;
    }

    bool start (RenderCallback* cb) override
    {
        auto ok = std::make_shared<bool> (false);
        auto dev = device;
        std::weak_ptr<int> alive = lifeToken;
        auto* self = this;
        if (dev == nullptr) return false;
        // the render callbacks come from the driver's own thread, as before
        const bool done = sta.call ([dev, ok, cb, self, alive]
        {
            *ok = dev->start ([cb] (int32_t* const* ch, int n, int f) { cb->renderInt (ch, n, f); },
                              [cb] (uint8_t* const* ch, int n, int b) { cb->renderDsd (ch, n, b); },
                              [self, alive] (const std::string& m)
                              {
                                  if (! alive.expired()) postError (self, m == "reset" ? std::string ("le pilote ASIO demande une réinitialisation") : m);
                              });
        }, 8000);
        return done && *ok;
    }

    void stop() override
    {
        if (auto dev = device) sta.call ([dev] { dev->stop(); }, 5000);
    }

    void close() override
    {
        if (auto dev = device) sta.call ([dev] { dev->close(); }, 5000);
        status.open = false;
    }

    OutputStatus getStatus() const override { return status; }

private:
    static juce::String hungMessage (const juce::String& name)
    {
        return "Le pilote ASIO « "_t + name + " » ne répond plus. Quittez Aura, débranchez puis rebranchez le DAC (ou redémarrez son pilote), puis relancez Aura."_t;
    }

    StaThread sta;                                    // first: built before, destroyed after the device
    std::shared_ptr<nxwin::AsioDevice> device;       // made, driven and destroyed on sta
    juce::StringArray cachedNames;
    OutputStatus status;
};
#endif
} // namespace

std::vector<std::unique_ptr<OutputBackend>> createWindowsBackends()
{
    std::vector<std::unique_ptr<OutputBackend>> list;
   #if NX_HAS_ASIO
    list.push_back (std::make_unique<AsioBackend>());
   #endif
    list.push_back (std::make_unique<WasapiExclusiveBackend>());
    return list;
}

} // namespace nx
#endif
