// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck: an HTTP server bound to 127.0.0.1 only (never reachable from the network) for the Elgato
// Stream Deck plugin com.nextdsp.aura. Independent of Aura Remote (its own port, token and threads).
//
//   GET  /api/streamdeck/events   Server-Sent Events: "state" (full snapshot) at once, then "patch" events (the sections
//                                 that changed, pushed by the app), ": ping" every 15 s; at most 8 clients
//   GET  /api/streamdeck/state    the full snapshot (JSON)
//   POST /api/streamdeck/cmd      c=<command>&...: run on the message thread, answered with its status (JSON)
//   GET  /api/streamdeck/cover?s= the current cover, a JPEG at most s x s (default 144)
// Every request carries the token (Authorization: Bearer <token>, or ?k=). Pairing: <Aura data>/streamdeck.json
// {"port", "token", "pid", "version"} is written atomically (0600 on macOS / Linux) while the bridge runs, deleted when
// it stops; a file left by a crash names a pid that is gone and a token that no longer works, and is replaced at start.
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nx
{

class StreamDeckBridge : private juce::Thread
{
public:
    static constexpr int firstPort = 8790, lastPort = 8799, maxClients = 8;
    static constexpr int pingSeconds = 15;

    StreamDeckBridge();
    ~StreamDeckBridge() override;

    /** Binds 127.0.0.1 (port: that one if free, else 8790..8799, else any), new token, writes `pairingFile`. */
    bool start (int port, const juce::File& pairingFile, juce::String& error);
    void stop();
    bool isRunning() const noexcept { return running.load(); }
    int getPort() const noexcept { return boundPort.load(); }
    juce::String getToken() const;
    int getClientCount() const noexcept { return clientCount.load(); }
    int getRequestCount() const noexcept { return requests.load(); }

    /** The full snapshot (the "state" event and GET /state). Any thread. */
    void setState (const juce::String& json);
    /** Sends an event to every SSE client ("patch" with the changed sections). Any thread, returns at once. */
    void publish (const juce::String& event, const juce::String& json);

    /** Runs on the message thread; returns the JSON answer ({"status":"ok"} ...). */
    std::function<juce::String (const juce::String& command, const juce::StringPairArray& params)> onCommand;
    /** Server thread: the current cover as JPEG bytes, at most maxSize (empty = none). */
    std::function<juce::MemoryBlock (int maxSize)> getCover;
    /** Message thread: the number of SSE clients changed (the app starts / stops its 10 Hz comparison). */
    std::function<void (int clients)> onClientsChanged;

    /** streamdeck.json written atomically (0600 off Windows); false if it could not be written. */
    static bool writePairingFile (const juce::File& file, int port, const juce::String& token);
    static juce::String newToken();

private:
    struct Client
    {
        std::unique_ptr<juce::StreamingSocket> socket;
        std::deque<std::string> pending;
        bool dead = false;
    };

    void run() override;                       // accept thread
    void handle (std::unique_ptr<juce::StreamingSocket> socket);
    void addClient (std::unique_ptr<juce::StreamingSocket> socket);
    void writerLoop();                         // SSE writer thread
    void clientsChanged();

    std::unique_ptr<juce::StreamingSocket> listener;
    std::unique_ptr<juce::ThreadPool> workers;     // ordinary requests (a command waits for the message thread)
    std::unique_ptr<std::thread> writer;
    std::atomic<bool> running { false };
    std::atomic<int> boundPort { 0 }, requests { 0 }, clientCount { 0 };
    juce::File pairing;
    mutable std::mutex lock;                   // token, state, clients
    juce::String token, state { "{}" };
    std::vector<std::unique_ptr<Client>> clients;
    juce::WaitableEvent wake;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};

} // namespace nx
