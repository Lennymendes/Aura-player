// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Service tokens never reach a log: every token / session key Aura holds is registered here, and redact() replaces
// each one by "••••" + its last 4 characters. audio.log (on write), the diagnostic summary and the exported zip all go
// through it. The tokens themselves live in accounts.json (owner-only), which is never exported.
#pragma once

#include <juce_core/juce_core.h>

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

} // namespace nx::secrets
