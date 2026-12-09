// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// A virtual DAC: records exactly what the engine sends. Used by PlayerSelfTest to prove the
// bit-perfect path, gapless joins and DoP framing, and usable as a silent output for benchmarking.
#pragma once

#include "OutputBackend.h"
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace nx
{

class CaptureBackend final : public OutputBackend
{
public:
    DeviceCapabilities capabilities;
    juce::String name = "Capture (DAC virtuel)";
    int bitsAccepted = 24;          // what this virtual DAC stores per word
    bool record = true;
    bool* renderFlag = nullptr;     // set to true while the engine renders (allocation tests)
    bool realtime = false;          // true: the engine's start watchdog applies (tests of a DAC that never clocks)
    bool startFails = false;        // true: start() refuses, like a DAC stuck on its USB side
    int starts = 0;
    bool deviceThread = false;      // true: the engine drives this DAC from its device thread (as a real one)
    int startDelayMs = 0;           // start() blocks this long first (a DAC that takes seconds to answer)
    int closeDelayMs = 0;           // close() blocks this long (a driver slow to let go)
    std::atomic<int> threadHooks { 0 };          // deviceThreadStarted / Ending calls
    std::thread::id openThread, closeThread;     // where the last open / close ran
    std::atomic<bool> starting { false };

    CaptureBackend()
    {
        capabilities.sampleRates = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0 };
        capabilities.maxBits = 24;
        capabilities.exclusiveAvailable = true;
    }

    juce::String getTypeName() const override { return "Capture"; }
    juce::StringArray getDeviceNames() override
    {
        std::lock_guard<std::mutex> l (listLock);
        auto n = juce::StringArray { name };
        n.addArray (others);
        return n;
    }
    juce::String getStableId (const juce::String& n) override
    {
        std::lock_guard<std::mutex> l (listLock);
        const auto it = stableIds.find (n);
        return it != stableIds.end() ? it->second : juce::String();
    }
    /** More devices listed after `name` (device links, a DAC unplugged and plugged back), and their system ids. */
    void setOtherDevices (const juce::StringArray& names, std::map<juce::String, juce::String> ids = {})
    {
        std::lock_guard<std::mutex> l (listLock);
        others = names;
        stableIds = std::move (ids);
    }
    DeviceCapabilities probe (const juce::String&) override { return capabilities; }

    bool open (const OutputConfig& c, juce::String& error) override
    {
        if (c.wire == WireFormat::NativeDsd ? ! capabilities.nativeDsdRates.contains (c.sampleRate)
                                            : ! capabilities.sampleRates.contains (c.sampleRate))
        {
            error = "fréquence refusée : "_t + juce::String (c.sampleRate);
            return false;
        }
        config = c;
        openThread = std::this_thread::get_id();
        status = {};
        status.open = true;
        status.backendName = "Capture";
        status.deviceName = name;
        status.sampleRate = c.sampleRate;
        status.deviceBits = c.wire == WireFormat::NativeDsd ? 1 : bitsAccepted;
        status.exactBits = status.deviceBits;
        status.exclusive = status.osMixerBypassed = c.exclusive;
        status.wire = c.wire;
        status.detail = juce::String (toString (c.wire)) + " · "_t + juce::String (status.deviceBits) + " bits";
        ++opens;
        return true;
    }

    bool start (RenderCallback* cb) override
    {
        starting = true;
        if (startDelayMs > 0) juce::Thread::sleep (startDelayMs);
        ++starts;
        starting = false;
        if (startFails) return false;
        callback = cb;
        return true;
    }
    bool isRealtime() const noexcept override { return realtime; }
    bool wantsDeviceThread() const noexcept override { return deviceThread; }
    void stop() override { callback = nullptr; }
    void close() override
    {
        if (closeDelayMs > 0 && status.open) juce::Thread::sleep (closeDelayMs);
        callback = nullptr;
        status.open = false;
        closeThread = std::this_thread::get_id();
    }
    void deviceThreadStarted() override { ++threadHooks; }
    void deviceThreadEnding() override { ++threadHooks; }
    OutputStatus getStatus() const override { return status; }

    /** Pulls numFrames (PCM / DoP frames, or DSD bytes per channel) from the engine. */
    void pump (int numFrames)
    {
        auto* const cb = callback.load();       // the engine's device thread may stop this DAC meanwhile
        if (cb == nullptr) return;
        const int ch = config.numChannels;
        if (config.wire == WireFormat::NativeDsd)
        {
            dsdBuf.resize ((size_t) ch * (size_t) numFrames);
            std::vector<uint8_t*> ptrs;
            for (int c = 0; c < ch; ++c) ptrs.push_back (dsdBuf.data() + (size_t) c * numFrames);
            if (renderFlag) *renderFlag = true;
            cb->renderDsd (ptrs.data(), ch, numFrames);
            if (renderFlag) *renderFlag = false;
            if (record)
                for (int i = 0; i < numFrames; ++i)
                    for (int c = 0; c < ch; ++c) capturedDsd.push_back (ptrs[(size_t) c][i]);
            return;
        }
        intBuf.resize ((size_t) ch * (size_t) numFrames);
        std::vector<int32_t*> ptrs;
        for (int c = 0; c < ch; ++c) ptrs.push_back (intBuf.data() + (size_t) c * numFrames);
        if (renderFlag) *renderFlag = true;
        cb->renderInt (ptrs.data(), ch, numFrames);
        if (renderFlag) *renderFlag = false;
        if (record)
            for (int i = 0; i < numFrames; ++i)
                for (int c = 0; c < ch; ++c) capturedInt.push_back (ptrs[(size_t) c][i]);
    }

    bool isRunning() const noexcept { return callback != nullptr; }

    OutputConfig config;
    OutputStatus status;
    int opens = 0;
    std::vector<int32_t> capturedInt;   // interleaved
    std::vector<uint8_t> capturedDsd;   // interleaved by byte

private:
    std::mutex listLock;
    juce::StringArray others;
    std::map<juce::String, juce::String> stableIds;
    std::atomic<RenderCallback*> callback { nullptr };
    std::vector<int32_t> intBuf;
    std::vector<uint8_t> dsdBuf;
};

} // namespace nx
