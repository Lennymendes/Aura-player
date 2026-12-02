// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Sleep timer (message thread, ticked by the app timer): stops the music after a duration, at a clock time, at the end
// of the track or at the end of the album.
// - Timed stop, PCM with the software volume: a 5 s fade through PlaybackEngine::setSleepFade (the user volume is never
//   touched, so the next session starts at its usual level), then stop.
// - DSD / DoP / fixed volume: no gain at all, a plain engine stop (its usual click-free end, the DAC released as usual).
// - End of track / album: PlaybackEngine::setStopAfterIndex, the queue ends exactly there (gapless, no fade).
// A user Stop / pause during the fade, or a cancel, puts the level back at once (the engine glides it).
#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace nx
{

class PlaybackEngine;

class SleepTimer
{
public:
    enum class Mode { Off, Duration, Clock, EndOfTrack, EndOfAlbum };
    static constexpr double fadeSeconds = 5.0;

    explicit SleepTimer (PlaybackEngine& e) : eng (e) {}

    void startMinutes (int minutes);
    /** The next time this clock time comes (tomorrow if it has passed today). */
    void startAt (int hour, int minute);
    void startEndOfTrack();
    void startEndOfAlbum();
    void cancel();

    /** Call often (the app timer, 15-30 Hz): fade, stop, end-of-track bookkeeping. */
    void tick();
    /** Engine track change (message thread). */
    void trackChanged();

    Mode getMode() const noexcept { return mode; }
    bool isActive() const noexcept { return mode != Mode::Off; }
    bool isFading() const noexcept { return fading; }
    double secondsLeft() const;                    // Duration / Clock; 0 otherwise
    juce::Time getDeadline() const { return juce::Time (deadlineMs); }
    /** "Arrêt dans 12:34 — à 23:45", "À la fin du morceau"... empty when off. */
    juce::String statusText() const;

    /** Tests: wall clock and album of a queue index (the album key of the app's queue). */
    std::function<juce::int64()> now = [] { return juce::Time::currentTimeMillis(); };
    std::function<juce::String (int)> albumOf;
    /** Called once when the timer stopped the music (a toast). */
    std::function<void()> onFired;

private:
    void startTimed (juce::int64 deadline, Mode m);
    void restoreLevel();
    void finish (bool fired);
    int lastIndexOfAlbum() const;

    PlaybackEngine& eng;
    Mode mode = Mode::Off;
    juce::int64 deadlineMs = 0;
    bool fading = false;
    int target = -1, lastIndex = -1;
};

} // namespace nx
