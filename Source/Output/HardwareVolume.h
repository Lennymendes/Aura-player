// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Hardware (DAC) volume: the level is the device's own, the audio stream is never touched.
//
//   HardwareVolumeBackend     one way to read / move a DAC's volume. Called from the controller's worker thread only.
//     - the OS (UAC2 volume control): CoreAudio, WASAPI IAudioEndpointVolume, ALSA mixer          [HardwareVolumeOs.cpp]
//     - extension point: registerHardwareVolumeFactory() puts a backend first. A FiiO KA17 USB HID backend (hidapi,
//       the volume shown on its OLED) plugs in there, for when the OS volume is detached or absent in exclusive mode.
//   HardwareVolumeController  the logic, free of any platform code (tested with a fake backend):
//     - attach(): reads the DAC's level FIRST and never writes it: no jump when the mode starts
//     - setLevel(): the slider's value, coalesced by a worker thread (one write every 40 ms at most, last value wins)
//     - takeExternalChange(): the DAC's own buttons / the system's keys, polled every 200 ms, never echoed back
//   Nothing here runs on the audio thread, and the engine bypasses its software gain when the mode is active
//   (PlaybackEngine::setHardwareVolume): the bits, DoP markers included, go out as they came in.
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace nx
{

class HardwareVolumeBackend
{
public:
    virtual ~HardwareVolumeBackend() = default;
    virtual juce::String getName() const = 0;            // "UAC2 · CoreAudio", "USB HID · FiiO KA17"
    virtual bool read (double& level) = 0;               // 0..1, the DAC's own scale
    virtual bool write (double level) = 0;               // 0..1
};

/** Returns a backend for this output device, or null when the device has no such control. */
using HardwareVolumeFactory = std::function<std::unique_ptr<HardwareVolumeBackend> (const juce::String& deviceName)>;

/** The system's own volume control of a device (CoreAudio / WASAPI / ALSA). Null if the device has none. */
std::unique_ptr<HardwareVolumeBackend> createOsHardwareVolume (const juce::String& deviceName);

/** Adds a backend that is tried before the OS one (e.g. the FiiO KA17 USB HID). Call once at start-up. */
void registerHardwareVolumeFactory (HardwareVolumeFactory factory);

class HardwareVolumeController
{
public:
    static constexpr juce::uint32 writeIntervalMs = 40;     // slider drag: at most one USB transfer per 40 ms
    static constexpr juce::uint32 pollIntervalMs = 200;     // the DAC's own buttons
    static constexpr juce::uint32 echoQuietMs = 300;        // no polling right after our own write (the DAC settles)
    static constexpr double externalThreshold = 0.006;      // below this, a read is the DAC's rounding, not a new level
    static constexpr int maxReadFailures = 5;               // the DAC is gone

    /** factories empty = the registered ones, then the OS. ownThread false: the caller drives step() (tests). */
    explicit HardwareVolumeController (std::vector<HardwareVolumeFactory> factories = {}, bool ownThread = true);
    ~HardwareVolumeController();

    //== message thread =====================================================
    /** Picks the first backend that can read the device, reads its level (no write), starts the worker. */
    bool attach (const juce::String& deviceName);
    void detach();
    /** Which backend would drive this device ("" = none), without taking it over. */
    juce::String probe (const juce::String& deviceName);

    bool isActive() const noexcept { return active.load(); }
    juce::String getDeviceName() const { return attachedDevice; }
    juce::String getBackendName() const { return backendName; }
    double level() const noexcept { return known.load(); }

    /** The slider's value (0..1). Ignored unless a level was read first. */
    void setLevel (double v) noexcept;
    /** True once per change made on the DAC itself; the new level goes in `v`. */
    bool takeExternalChange (double& v) noexcept;

    //== worker thread (or the test) =====================================
    void step (juce::uint32 nowMs);

private:
    struct Worker;
    std::vector<HardwareVolumeFactory> factoryList;
    bool useThread;
    std::unique_ptr<HardwareVolumeBackend> backend;
    std::unique_ptr<Worker> worker;
    juce::String attachedDevice, backendName;

    std::atomic<bool> active { false };
    std::atomic<double> known { 0.0 }, target { 0.0 }, externalValue { 0.0 };
    std::atomic<bool> dirty { false }, externalPending { false };
    juce::uint32 lastWriteMs = 0, lastPollMs = 0, quietUntilMs = 0;     // step() only
    int readFailures = 0;
};

} // namespace nx
