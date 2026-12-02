// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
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

inline void audioLog (const juce::String& line)
{
    static juce::CriticalSection writing;          // the integrations thread logs too
    const juce::ScopedLock l (writing);
    auto f = audioLogFile();
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 512 * 1024)
    {
        const auto all = f.loadFileAsString();
        f.replaceWithText (all.substring (all.length() / 2).fromFirstOccurrenceOf ("\n", false, false));
    }
    f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  " + secrets::redact (line) + "\n");
}

} // namespace nx
