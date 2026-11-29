// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "HardwareVolume.h"
#include <algorithm>
#include <cmath>

namespace nx
{

namespace
{
    std::vector<HardwareVolumeFactory>& registry()
    {
        static std::vector<HardwareVolumeFactory> r;
        return r;
    }
}

void registerHardwareVolumeFactory (HardwareVolumeFactory factory) { registry().insert (registry().begin(), std::move (factory)); }

struct HardwareVolumeController::Worker final : juce::Thread
{
    explicit Worker (HardwareVolumeController& o) : juce::Thread ("Aura hardware volume"), owner (o) {}
    void run() override
    {
        while (! threadShouldExit())
        {
            owner.step (juce::Time::getMillisecondCounter());
            wait (10);
        }
    }
    HardwareVolumeController& owner;
};

HardwareVolumeController::HardwareVolumeController (std::vector<HardwareVolumeFactory> factories, bool ownThread)
    : factoryList (std::move (factories)), useThread (ownThread)
{
    if (factoryList.empty())
    {
        factoryList = registry();
        factoryList.push_back ([] (const juce::String& n) { return createOsHardwareVolume (n); });
    }
}

HardwareVolumeController::~HardwareVolumeController() { detach(); }

bool HardwareVolumeController::attach (const juce::String& deviceName)
{
    if (active.load() && deviceName == attachedDevice) return true;
    detach();
    double v = 0.0;
    for (auto& make : factoryList)
    {
        auto b = make (deviceName);
        if (b == nullptr || ! b->read (v)) continue;          // the DAC's own level first: nothing is written here
        backend = std::move (b);
        break;
    }
    if (backend == nullptr) return false;

    attachedDevice = deviceName;
    backendName = backend->getName();
    known = target = juce::jlimit (0.0, 1.0, v);
    dirty = false;
    externalPending = false;
    readFailures = 0;
    lastWriteMs = 0;
    lastPollMs = juce::Time::getMillisecondCounter();
    quietUntilMs = 0;
    active = true;
    if (useThread)
    {
        worker = std::make_unique<Worker> (*this);
        worker->startThread();
    }
    return true;
}

void HardwareVolumeController::detach()
{
    active = false;
    if (worker != nullptr) { worker->stopThread (2000); worker.reset(); }
    backend.reset();
    attachedDevice = {};
    backendName = {};
    dirty = false;
    externalPending = false;
}

juce::String HardwareVolumeController::probe (const juce::String& deviceName)
{
    if (active.load() && deviceName == attachedDevice) return backendName;
    for (auto& make : factoryList)
        if (auto b = make (deviceName))
        {
            double v = 0.0;
            if (b->read (v)) return b->getName();
        }
    return {};
}

void HardwareVolumeController::setLevel (double v) noexcept
{
    if (! active.load() || std::isnan (v)) return;
    target = juce::jlimit (0.0, 1.0, v);
    dirty = true;
}

bool HardwareVolumeController::takeExternalChange (double& v) noexcept
{
    if (! externalPending.exchange (false)) return false;
    v = externalValue.load();
    return true;
}

void HardwareVolumeController::step (juce::uint32 now)
{
    if (! active.load() || backend == nullptr) return;

    if (dirty.load())
    {
        if (now - lastWriteMs < writeIntervalMs) return;
        dirty = false;                                        // clear first, then read: a newer value re-arms it
        const double v = target.load();
        if (backend->write (v)) known = v;
        lastWriteMs = now;
        quietUntilMs = now + echoQuietMs;
        return;
    }
    if ((juce::int32) (quietUntilMs - now) > 0 || now - lastPollMs < pollIntervalMs) return;
    lastPollMs = now;

    double v = 0.0;
    if (! backend->read (v))
    {
        if (++readFailures >= maxReadFailures) active = false;   // unplugged: the owner falls back to its own volume
        return;
    }
    readFailures = 0;
    v = juce::jlimit (0.0, 1.0, v);
    if (std::abs (v - known.load()) >= externalThreshold)
    {
        known = v;
        externalValue = v;
        externalPending = true;
    }
}

} // namespace nx
