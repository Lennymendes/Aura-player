// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// A read that waits for the network (RangeStream, Google Drive) gives up as soon as the thread reading it has something
// better to do: the thread asked to stop, or the engine's decoder thread asked to play something else (a new track, a
// seek, a stop). The engine sets `check` on its decoder thread; the streams ask `requested()` while they wait.
#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace nx::readinterrupt
{
inline thread_local std::function<bool()> check;

inline bool requested()
{
    return juce::Thread::currentThreadShouldExit() || (check && check());
}
} // namespace nx::readinterrupt
