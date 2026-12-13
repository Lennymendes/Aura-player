// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Service tokens never reach a log: every token / session key Aura holds is registered here, and redact() replaces
// each one by "••••" + its last 4 characters. audio.log (on write), the diagnostic summary and the exported zip all go
// through it. The tokens themselves live in accounts.json (owner-only), which is never exported.
#pragma once

#include <juce_core/juce_core.h>
#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace nx::secrets
{

inline juce::CriticalSection& lock() { static juce::CriticalSection l; return l; }
inline juce::StringArray& known() { static juce::StringArray s; return s; }

/** "••••1a2b" (just the dots for short values). */
inline juce::String mask (const juce::String& secret)
{
    const auto dots = juce::String::fromUTF8 ("\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2");
    return secret.length() >= 12 ? dots + secret.getLastCharacters (4) : dots;
}

/** Tokens shorter than 8 characters are not registered (they would mask ordinary words). */
inline void registerSecret (const juce::String& secret)
{
    const auto s = secret.trim();
    if (s.length() < 8) return;
    const juce::ScopedLock l (lock());
    known().addIfNotAlreadyThere (s);
}

inline juce::String redact (juce::String text)
{
    const juce::ScopedLock l (lock());
    for (auto& s : known())
        if (text.contains (s)) text = text.replace (s, mask (s));
    return text;
}

/** Writes `text` to `file` atomically, readable by this user only: a temporary file beside it is made 0600 before any
    byte is written (macOS / Linux; on Windows the user's profile folders are already private), then renamed over the
    old one. accounts.json (tokens) and streamdeck.json go through it. */
inline bool writePrivate (const juce::File& file, const juce::String& text)
{
    if (! file.getParentDirectory().createDirectory()) return false;
    const auto tmp = file.getSiblingFile (file.getFileName() + ".tmp");
    tmp.deleteFile();
   #if ! JUCE_WINDOWS
    if (! tmp.create() || ::chmod (tmp.getFullPathName().toRawUTF8(), 0600) != 0) { tmp.deleteFile(); return false; }
   #endif
    {
        juce::FileOutputStream out (tmp);                     // in place: replaceWithText would swap in a new file (0644)
        if (! out.openedOk() || ! out.writeText (text, false, false, "\n")) { tmp.deleteFile(); return false; }
        out.flush();
    }
    if (! tmp.replaceFileIn (file)) { tmp.deleteFile(); return false; }      // rename (POSIX), ReplaceFile (Windows)
    return true;
}

} // namespace nx::secrets
