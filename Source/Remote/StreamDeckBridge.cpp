// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "StreamDeckBridge.h"
#include "RemoteServer.h"
#include "../Core/Text.h"
#include <juce_events/juce_events.h>
#include <thread>

#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <csignal>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

namespace nx
{

namespace
{
    std::string sseEvent (const juce::String& event, const juce::String& json)
    {
        // one "data:" line: the JSON is written without line breaks
        return ("event: " + event + "\ndata: " + json.removeCharacters ("\r\n") + "\n\n").toStdString();
    }

    bool writeAll (juce::StreamingSocket& s, const std::string& data)
    {
        size_t done = 0;
        while (done < data.size())
        {
            const int n = s.write (data.data() + done, (int) (data.size() - done));
            if (n <= 0) return false;
            done += (size_t) n;
        }
        return true;
    }
}

StreamDeckBridge::StreamDeckBridge() : juce::Thread ("Aura Stream Deck") {}

StreamDeckBridge::~StreamDeckBridge()
{
    alive->store (false);
    stop();
}

juce::String StreamDeckBridge::newToken()
{
    auto& r = juce::Random::getSystemRandom();
    juce::String t;
    for (int i = 0; i < 4; ++i) t << juce::String::toHexString ((juce::int64) (juce::uint32) r.nextInt()).paddedLeft ('0', 8);
    return t;
}

juce::String StreamDeckBridge::getToken() const { std::lock_guard<std::mutex> l (lock); return token; }

bool StreamDeckBridge::writePairingFile (const juce::File& file, int port, const juce::String& tok)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("port", port);
    o->setProperty ("token", tok);
   #if JUCE_WINDOWS
    o->setProperty ("pid", (int) ::_getpid());
   #else
    o->setProperty ("pid", (int) ::getpid());
   #endif
    o->setProperty ("version", 1);
    const auto text = juce::JSON::toString (juce::var (o), true);
    if (! file.getParentDirectory().createDirectory()) return false;
    // atomic: a temporary file beside it, readable by this user only, then renamed over the old one
    const auto tmp = file.getSiblingFile (file.getFileName() + ".tmp");
    tmp.deleteFile();
   #if ! JUCE_WINDOWS
    if (! tmp.create() || ::chmod (tmp.getFullPathName().toRawUTF8(), 0600) != 0) { tmp.deleteFile(); return false; }
   #endif
    {
        // written in place (replaceWithText would swap in a new file and lose the 0600)
        juce::FileOutputStream out (tmp);
        if (! out.openedOk() || ! out.writeText (text, false, false, "\n")) { tmp.deleteFile(); return false; }
        out.flush();
    }
    if (! tmp.moveFileTo (file)) { tmp.deleteFile(); return false; }
    return true;
}

bool StreamDeckBridge::start (int port, const juce::File& pairingFile, juce::String& error)
{
    if (running.load()) return true;
   #if ! JUCE_WINDOWS
    // a plugin that disconnects while an event is written must give an error, not end Aura (SIGPIPE)
    ::signal (SIGPIPE, SIG_IGN);
   #endif
    auto bind = [this] (int p)
    {
        listener = std::make_unique<juce::StreamingSocket>();
        return listener->createListener (p, "127.0.0.1");        // loopback only: never reachable from the network
    };
    bool ok = port > 0 && bind (port);
    for (int p = firstPort; p <= lastPort && ! ok; ++p) ok = bind (p);
    if (! ok) ok = bind (0);
    if (! ok)
    {
        listener.reset();
        error = "Pont Stream Deck : impossible d'ouvrir un port local"_t;
        return false;
    }
    boundPort = listener->getBoundPort();
    { std::lock_guard<std::mutex> l (lock); token = newToken(); }
    pairing = pairingFile;
    if (pairing != juce::File() && ! writePairingFile (pairing, boundPort.load(), getToken()))
    {
        listener->close();
        listener.reset();
        boundPort = 0;
        error = "Pont Stream Deck : impossible d'écrire streamdeck.json dans le dossier Aura"_t;
        return false;
    }
    running = true;
    workers = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Aura Stream Deck").withNumberOfThreads (2));
    writer = std::make_unique<std::thread> ([this] { writerLoop(); });
    startThread();
    return true;
}

void StreamDeckBridge::stop()
{
    if (! running.exchange (false)) return;
    signalThreadShouldExit();
    if (listener != nullptr) listener->close();
    stopThread (3000);
    wake.signal();
    if (writer != nullptr && writer->joinable()) writer->join();
    writer.reset();
    if (workers != nullptr) workers->removeAllJobs (true, 3000);
    workers.reset();
    {
        std::lock_guard<std::mutex> l (lock);
        for (auto& c : clients) c->socket->close();
        clients.clear();
    }
    clientCount = 0;
    listener.reset();
    boundPort = 0;
    // only our own file: another Aura may have taken over the pairing meanwhile
    if (pairing.existsAsFile() && pairing.loadFileAsString().contains (getToken())) pairing.deleteFile();
}

void StreamDeckBridge::setState (const juce::String& json) { std::lock_guard<std::mutex> l (lock); state = json; }

void StreamDeckBridge::publish (const juce::String& event, const juce::String& json)
{
    const auto msg = sseEvent (event, json);
    {
        std::lock_guard<std::mutex> l (lock);
        for (auto& c : clients)
        {
            if (c->pending.size() > 256) { c->dead = true; continue; }   // a client that stopped reading
            c->pending.push_back (msg);
        }
    }
    wake.signal();
}

void StreamDeckBridge::run()
{
    while (! threadShouldExit() && listener != nullptr)
    {
        std::unique_ptr<juce::StreamingSocket> client (listener->waitForNextConnection());
        if (client == nullptr) { if (threadShouldExit()) break; juce::Thread::sleep (5); continue; }
        if (threadShouldExit()) break;
        auto shared = std::make_shared<std::unique_ptr<juce::StreamingSocket>> (std::move (client));
        workers->addJob ([this, shared] { handle (std::move (*shared)); });
    }
}

void StreamDeckBridge::handle (std::unique_ptr<juce::StreamingSocket> s)
{
    const auto req = RemoteServer::readRequest (*s);
    if (! req.ok) return;
    ++requests;
    auto params = req.params;
    auto json = [&s] (int status, const juce::String& text) { RemoteServer::sendText (*s, status, "application/json", text); };
    if (! req.path.startsWith ("/api/streamdeck/")) { json (404, R"({"status":"bad_request","error":"route"})"); return; }
    if (! RemoteServer::tokenMatches (params["k"], getToken())) { json (403, R"({"status":"forbidden","error":"token"})"); return; }
    const auto route = req.path.fromLastOccurrenceOf ("/", false, false);

    if (route == "state") { json (200, [this] { std::lock_guard<std::mutex> l (lock); return state; }()); return; }
    if (route == "events")
    {
        if (clientCount.load() >= maxClients) { json (503, R"({"status":"unavailable","error":"clients"})"); return; }
        const std::string head = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\nCache-Control: no-store\r\n"
                                 "Connection: keep-alive\r\nX-Accel-Buffering: no\r\n\r\nretry: 2000\n\n";
        if (! writeAll (*s, head)) return;
        addClient (std::move (s));
        return;
    }
    if (route == "cmd")
    {
        const auto parsed = req.body.trimStart().startsWith ("{") ? juce::JSON::parse (req.body) : juce::var();   // {"c":"setVolume","v":0.5}
        if (auto* o = parsed.getDynamicObject())
            for (auto& p : o->getProperties()) params.set (p.name.toString(), p.value.toString());
        const auto command = params["c"];
        if (command.isEmpty()) { json (400, R"({"status":"bad_request","error":"c"})"); return; }
        auto fn = onCommand;
        if (! fn) { json (503, R"({"status":"unavailable"})"); return; }
        auto done = std::make_shared<juce::WaitableEvent>();
        auto result = std::make_shared<juce::String>();
        juce::MessageManager::callAsync ([fn, command, params, done, result]
        {
            *result = fn (command, params);
            done->signal();
        });
        if (! done->wait (3000)) { json (503, R"({"status":"unavailable","error":"busy"})"); return; }
        json (200, *result);
        return;
    }
    if (route == "cover")
    {
        const int size = juce::jlimit (48, 600, params["s"].isEmpty() ? 144 : params["s"].getIntValue());
        const auto data = getCover ? getCover (size) : juce::MemoryBlock();
        if (data.getSize() == 0) { json (404, R"({"status":"unavailable","error":"cover"})"); return; }
        RemoteServer::send (*s, 200, "image/jpeg", data.getData(), data.getSize());
        return;
    }
    json (404, R"({"status":"bad_request","error":"route"})");
}

void StreamDeckBridge::addClient (std::unique_ptr<juce::StreamingSocket> socket)
{
    auto c = std::make_unique<Client>();
    c->socket = std::move (socket);
    {
        std::lock_guard<std::mutex> l (lock);
        c->pending.push_back (sseEvent ("state", state));
        clients.push_back (std::move (c));
        clientCount = (int) clients.size();
    }
    wake.signal();
    clientsChanged();
}

void StreamDeckBridge::clientsChanged()
{
    auto fn = onClientsChanged;
    if (! fn) return;
    const int n = clientCount.load();
    std::weak_ptr<std::atomic<bool>> weak = alive;
    juce::MessageManager::callAsync ([fn, n, weak] { if (auto a = weak.lock(); a != nullptr && a->load()) fn (n); });
}

void StreamDeckBridge::writerLoop()
{
    auto lastPing = juce::Time::getMillisecondCounter();
    while (running.load())
    {
        wake.wait (1000);
        const auto now = juce::Time::getMillisecondCounter();
        const bool ping = now - lastPing >= (juce::uint32) pingSeconds * 1000u;
        if (ping) lastPing = now;
        // take the pending events; the sockets themselves are only used on this thread
        std::vector<std::pair<Client*, std::deque<std::string>>> work;
        {
            std::lock_guard<std::mutex> l (lock);
            for (auto& c : clients)
            {
                if (ping) c->pending.push_back (": ping\n\n");     // a closed connection fails here and frees its place
                if (! c->pending.empty()) work.emplace_back (c.get(), std::move (c->pending));
                c->pending.clear();
            }
        }
        bool removed = false;
        for (auto& [c, msgs] : work)
            for (auto& m : msgs)
                if (! c->dead && ! writeAll (*c->socket, m)) c->dead = true;
        {
            std::lock_guard<std::mutex> l (lock);
            for (auto it = clients.begin(); it != clients.end();)
            {
                if ((*it)->dead) { (*it)->socket->close(); it = clients.erase (it); removed = true; }
                else ++it;
            }
            clientCount = (int) clients.size();
        }
        if (removed) clientsChanged();
    }
}

} // namespace nx
