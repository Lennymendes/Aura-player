// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "Integrations.h"

namespace nx
{

Integrations::Integrations (const juce::File& dataDir)
    : juce::Thread ("Aura integrations"), discord (dataDir.getChildFile ("discord-covers.json")),
      scrobbler (dataDir.getChildFile ("scrobbles-pending.json"))
{
}

Integrations::~Integrations() { shutdown (2000); }

void Integrations::start()
{
    if (! isThreadRunning()) startThread (juce::Thread::Priority::low);
}

bool Integrations::shutdown (int waitMs)
{
    signalThreadShouldExit();
    notify();
    return waitForThreadToExit (waitMs);
}

void Integrations::update (const DiscordConfig& c, const ScrobbleConfig& s, const PresenceInfo& i)
{
    {
        const juce::ScopedLock l (lock);
        if (c == cfg && s == scrobbleCfg && i == info) return;
        cfg = c;
        scrobbleCfg = s;
        info = i;
    }
    notify();
}

void Integrations::run()
{
    while (! threadShouldExit())
    {
        DiscordConfig c;
        ScrobbleConfig s;
        PresenceInfo i;
        {
            const juce::ScopedLock l (lock);
            c = cfg;
            s = scrobbleCfg;
            i = info;
        }
        const auto now = juce::Time::currentTimeMillis();
        discord.tick (c, i, now);
        scrobbler.tick (s, i, now);
        wait (tickMs);
    }
    discord.disconnect();       // Discord clears the activity when the connection closes
}

} // namespace nx
