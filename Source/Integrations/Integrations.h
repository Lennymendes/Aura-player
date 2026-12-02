// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The integrations thread ("Aura intégrations"): Discord Rich Presence (local IPC) and, later, scrobbling (HTTP).
// Created and started only when an integration is switched on: switched off (the default), no thread, no socket, no
// request. The UI thread only copies a snapshot in (update); the audio thread is never involved. Shutdown waits a
// bounded time (the windows are already hidden then).
#pragma once

#include "DiscordPresence.h"

namespace nx
{

class Integrations : private juce::Thread
{
public:
    explicit Integrations (const juce::File& dataDir);
    ~Integrations() override;

    void start();
    /** Asks the thread to finish; true when it did within waitMs. */
    bool shutdown (int waitMs);
    bool isRunning() const { return isThreadRunning(); }

    /** UI thread: the latest settings and what is playing (a copy under a short lock, nothing else). */
    void update (const DiscordConfig& cfg, const PresenceInfo& info);
    juce::String discordStatus() const { return discord.statusText(); }

    DiscordClient discord;          // set its test hooks before start()
    int tickMs = 250;

private:
    void run() override;
    juce::CriticalSection lock;
    DiscordConfig cfg;
    PresenceInfo info;
};

} // namespace nx
