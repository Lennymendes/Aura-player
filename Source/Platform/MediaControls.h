// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// System media controls: the keyboard's media keys (play / pause, next, previous) even when Aura is in
// the background, and the "Now Playing" metadata shown by the system.
//   macOS   : MPRemoteCommandCenter + MPNowPlayingInfoCenter (MediaControls_mac.mm)
//   Windows : SystemMediaTransportControls through ISystemMediaTransportControlsInterop (win/MediaControls_win.cpp)
//   Linux   : MPRIS2 on the session bus, libdbus-1 loaded at run time (DbusLinux.cpp); no-op without a bus
#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace nx
{

struct NowPlayingInfo
{
    juce::String title, artist, album;
    double duration = 0.0, position = 0.0;
    bool playing = false, hasTrack = false;
    juce::String artworkId;          // changes when the artwork changes (avoids re-sending the image)
    juce::MemoryBlock artworkPng;    // empty = no artwork (yet)
    int loop = 0;                    // 0 off, 1 the track, 2 the queue
    bool shuffle = false, canNext = false, canPrevious = false;
    double volume = 1.0;             // 0..1, the player's volume
    bool volumeLocked = false;       // fixed / locked volume (bit-perfect, RME DSD Direct): requests to change it are ignored
};

class MediaControls
{
public:
    struct Callbacks
    {
        std::function<void()> play, pause, toggle, next, previous, stop;
        std::function<void (double seconds)> seek;
        std::function<void (int loop)> setLoop;            // 0 off, 1 the track, 2 the queue
        std::function<void (bool)> setShuffle;
        std::function<void (double volume)> setVolume;      // 0..1
        juce::File artworkDir;                              // where a backend may keep the cover as a file (MPRIS)
    };

    virtual ~MediaControls() = default;
    virtual void update (const NowPlayingInfo& info) = 0;
    virtual juce::String getName() const = 0;

    /** Callbacks are called on the message thread. nativeWindow: the main window's handle (HWND on Windows). */
    static std::unique_ptr<MediaControls> create (Callbacks callbacks, void* nativeWindow);
    /** The system API compiled into this build. */
    static const char* compiledBackend();
};

} // namespace nx
