// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "SleepTimer.h"
#include "../Engine/PlaybackEngine.h"
#include "../Core/Text.h"

namespace nx
{

void SleepTimer::startMinutes (int minutes) { startTimed (now() + (juce::int64) minutes * 60000, Mode::Duration); }

void SleepTimer::startAt (int hour, int minute)
{
    const juce::Time t (now());
    auto at = juce::Time (t.getYear(), t.getMonth(), t.getDayOfMonth(), juce::jlimit (0, 23, hour), juce::jlimit (0, 59, minute), 0, 0, true);
    if (at.toMilliseconds() <= now()) at += juce::RelativeTime::days (1);
    startTimed (at.toMilliseconds(), Mode::Clock);
}

void SleepTimer::startTimed (juce::int64 deadline, Mode m)
{
    cancel();
    deadlineMs = deadline;
    mode = m;
}

void SleepTimer::startEndOfTrack()
{
    cancel();
    target = lastIndex = eng.getCurrentIndex();
    if (target < 0) return;
    eng.setStopAfterIndex (target);
    mode = Mode::EndOfTrack;
}

void SleepTimer::startEndOfAlbum()
{
    cancel();
    lastIndex = eng.getCurrentIndex();
    if (lastIndex < 0) return;
    target = lastIndexOfAlbum();
    eng.setStopAfterIndex (target);
    mode = Mode::EndOfAlbum;
}

int SleepTimer::lastIndexOfAlbum() const
{
    const int cur = eng.getCurrentIndex();
    if (! albumOf) return cur;
    const auto key = albumOf (cur);
    int i = cur;
    // the play order (shuffle included): the last track of the run of this album that starts here
    for (int guard = (int) eng.getQueue().size(); guard > 0; --guard)
    {
        const int n = eng.getNextIndex (i, false);
        if (n < 0 || n == i || n == cur || albumOf (n) != key) break;
        i = n;
    }
    return i;
}

void SleepTimer::cancel()
{
    restoreLevel();
    if ((mode == Mode::EndOfTrack || mode == Mode::EndOfAlbum) && eng.getStopAfterIndex() == target) eng.setStopAfterIndex (-1);
    mode = Mode::Off;
    target = -1;
}

void SleepTimer::restoreLevel()
{
    fading = false;
    if (eng.getSleepFade() != 1.0) eng.setSleepFade (1.0);
}

void SleepTimer::finish (bool fired)
{
    cancel();
    if (fired && onFired) onFired();
}

double SleepTimer::secondsLeft() const
{
    return mode == Mode::Duration || mode == Mode::Clock ? juce::jmax (0.0, (double) (deadlineMs - now()) / 1000.0) : 0.0;
}

void SleepTimer::tick()
{
    using S = PlaybackEngine::State;
    const auto state = eng.getState();
    switch (mode)
    {
        case Mode::Off: return;
        case Mode::Duration:
        case Mode::Clock:
        {
            if (fading && state != S::Playing) { cancel(); return; }      // the user stopped / paused during the fade
            const double left = (double) (deadlineMs - now()) / 1000.0;
            if (left <= 0.0)
            {
                const bool music = state != S::Stopped;
                if (music) eng.stop();
                finish (music);
                return;
            }
            // fade: PCM with the software volume only; DSD / DoP / fixed volume stop as is at the deadline
            if (left <= fadeSeconds && state == S::Playing && ! eng.isFixedVolume() && eng.getOutputStatus().wire == WireFormat::Pcm)
            {
                fading = true;
                const double x = left / fadeSeconds;
                eng.setSleepFade (x * x);       // even in loudness to the ear, rather than linear
            }
            return;
        }
        case Mode::EndOfTrack:
        case Mode::EndOfAlbum:
            if (eng.getStopAfterIndex() != target) { finish (false); return; }    // the user started another track / queue, or stopped
            if (state == S::Stopped) finish (true);                                // the queue ended there
            return;
    }
}

void SleepTimer::trackChanged()
{
    if (mode != Mode::EndOfTrack && mode != Mode::EndOfAlbum) return;
    const int cur = eng.getCurrentIndex();
    // set during the last seconds of the target: the decoder had already queued the next track, stop on its start
    if (eng.getStopAfterIndex() == target && lastIndex == target && cur != target && eng.getState() == PlaybackEngine::State::Playing)
    {
        eng.stop();
        finish (true);
        return;
    }
    lastIndex = cur;
}

juce::String SleepTimer::statusText() const
{
    switch (mode)
    {
        case Mode::Off: return {};
        case Mode::EndOfTrack: return "Arrêt à la fin du morceau"_t;
        case Mode::EndOfAlbum: return "Arrêt à la fin de l'album"_t;
        case Mode::Duration:
        case Mode::Clock: break;
    }
    const int s = (int) std::ceil (secondsLeft());
    const auto left = s >= 3600 ? juce::String::formatted ("%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60)
                                : juce::String::formatted ("%d:%02d", s / 60, s % 60);
    return "Arrêt dans "_t + left + " — " + "à "_t + juce::Time (deadlineMs).formatted ("%H:%M");
}

} // namespace nx
