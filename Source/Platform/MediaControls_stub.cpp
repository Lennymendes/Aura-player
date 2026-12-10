// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Linux and other systems: MPRIS2 on the session bus when there is one (DbusLinux.cpp), else nothing.
#include "MediaControls.h"
#include "DbusLinux.h"

#if ! defined (__APPLE__) && ! defined (_WIN32)
namespace nx
{
namespace dbus { std::unique_ptr<MediaControls> createMpris (MediaControls::Callbacks callbacks); }

namespace
{
    struct NoMediaControls final : MediaControls
    {
        void update (const NowPlayingInfo&) override {}
        juce::String getName() const override { return "aucune"; }
    };
}

std::unique_ptr<MediaControls> MediaControls::create (Callbacks callbacks, void*)
{
   #if JUCE_LINUX
    if (dbus::available()) return dbus::createMpris (std::move (callbacks));
   #endif
    juce::ignoreUnused (callbacks);
    return std::make_unique<NoMediaControls>();
}

const char* MediaControls::compiledBackend()
{
   #if JUCE_LINUX
    return "MPRIS2 (D-Bus)";
   #else
    return "aucune";
   #endif
}
} // namespace nx
#endif
