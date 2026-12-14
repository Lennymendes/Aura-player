// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Plain-text audio diagnostics (~/Library/Aura/audio.log on macOS). Any thread but the real-time callback; service
// tokens are masked (Secrets.h). Capped at 512 KB: the older half is dropped, the recent history stays.
#pragma once

#include <juce_core/juce_core.h>
#include "Secrets.h"

namespace nx
{

inline juce::File audioLogFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Aura").getChildFile ("audio.log");
}

/** One dated line, written and closed at once (on disk even if Aura is killed right after). Over `cap` bytes the older
    half goes: the most recent lines always stay. */
inline void appendLogLine (const juce::File& f, const juce::String& line, juce::int64 cap)
{
    static juce::CriticalSection writing;          // several threads log; nothing else is done under this lock
    const juce::ScopedLock l (writing);
    f.getParentDirectory().createDirectory();
    if (f.getSize() > cap)
    {
        const auto all = f.loadFileAsString();
        f.replaceWithText (all.substring (all.length() / 2).fromFirstOccurrenceOf ("\n", false, false));
    }
    f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S") + "  " + secrets::redact (line) + "\n", false, false, "\n");
}

inline void audioLog (const juce::String& line) { appendLogLine (audioLogFile(), line, 512 * 1024); }

/** Google Drive's own journal (gdrive.log, beside audio.log, 2 MB): streams, Range requests, tokens, syncs. */
inline juce::File driveLogFile() { return audioLogFile().getSiblingFile ("gdrive.log"); }
inline void driveLog (const juce::String& line) { appendLogLine (driveLogFile(), line, 2 * 1024 * 1024); }

} // namespace nx
