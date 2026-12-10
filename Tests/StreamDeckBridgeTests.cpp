// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck: 127.0.0.1 only, the token on every request, streamdeck.json written atomically (0600) and
// removed at stop (a file left by a crash is replaced), Server-Sent Events (snapshot at once, pushed events, 8 clients
// at most, a closed client frees its place), commands answered from the message thread.
#include "TestFramework.h"
#include "../Source/Remote/StreamDeckBridge.h"
#include "../Source/Remote/RemoteServer.h"
#include <juce_events/juce_events.h>
#include <thread>

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace
{
    /** One HTTP request to 127.0.0.1:port; the whole answer (status line, headers, body) until the server closes. */
    juce::String http (int port, const juce::String& requestHead, const juce::String& body = {})
    {
        juce::StreamingSocket s;
        if (! s.connect ("127.0.0.1", port, 2000)) return "connect failed";
        const auto req = requestHead + "Host: 127.0.0.1\r\nContent-Length: " + juce::String (body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
        s.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8());
        juce::MemoryOutputStream out;
        char buf[4096];
        while (s.waitUntilReady (true, 4000) == 1)
        {
            const int n = s.read (buf, sizeof (buf), false);
            if (n <= 0) break;
            out.write (buf, (size_t) n);
        }
        return out.toUTF8();
    }

    /** An SSE client: reads what arrives until `needle` shows up (or the time runs out). */
    struct SseClient
    {
        juce::StreamingSocket s;
        juce::String received;
        bool open (int port, const juce::String& token)
        {
            if (! s.connect ("127.0.0.1", port, 2000)) return false;
            const juce::String req = "GET /api/streamdeck/events HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer " + token + "\r\n\r\n";
            return s.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8()) > 0;
        }
        bool waitFor (const juce::String& needle, int ms = 3000)
        {
            const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
            char buf[4096];
            while (! received.contains (needle) && juce::Time::getMillisecondCounter() < end)
            {
                if (s.waitUntilReady (true, 50) != 1) continue;
                const int n = s.read (buf, sizeof (buf), false);
                if (n <= 0) break;
                received += juce::String::fromUTF8 (buf, n);
            }
            return received.contains (needle);
        }
    };

    void pumpUntil (std::function<bool()> done, int ms)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (! done() && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }
}

NX_TEST_SECTION (156, "Pont local Stream Deck : 127.0.0.1 seulement, jeton, streamdeck.json atomique (0600), SSE, 8 clients, commandes")
{
    auto dir = t.tempDir.getChildFile ("streamdeck156");
    dir.createDirectory();
    auto pairing = dir.getChildFile ("streamdeck.json");
    // a file left by a crash (another token, a gone pid): replaced at start
    pairing.replaceWithText (R"({"port":1,"token":"deadbeefdeadbeefdeadbeefdeadbeef","pid":999999,"version":1})");

    nx::StreamDeckBridge bridge;
    bridge.onCommand = [] (const juce::String& c, const juce::StringPairArray& p)
    {
        jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
        return c == "ping" ? juce::String (R"({"status":"ok","v":")" + p["v"] + "\"}") : juce::String (R"({"status":"bad_request"})");
    };
    bridge.setState (R"({"bridge":{"version":1}})");
    juce::String err;
    const bool started = bridge.start (0, pairing, err);
    const int port = bridge.getPort();
    const auto token = bridge.getToken();
    const auto saved = juce::JSON::parse (pairing.loadFileAsString());
    bool privateFile = true;
   #if ! JUCE_WINDOWS
    struct stat st {};
    privateFile = ::stat (pairing.getFullPathName().toRawUTF8(), &st) == 0 && (st.st_mode & 0777) == 0600;
   #endif
    t.check (started && (int) saved.getProperty ("port", 0) == port && saved.getProperty ("token", {}).toString() == token
                 && token.length() == 32 && (int) saved.getProperty ("pid", 0) > 0 && privateFile
                 && ! pairing.getSiblingFile ("streamdeck.json.tmp").exists(),
             "streamdeck.json réécrit à l'ouverture (fichier résiduel remplacé) : port, jeton, pid, lisible par l'utilisateur seul ("_t
                 + juce::String (port) + ")");

    // loopback only: not reachable on the computer's network address
    const auto lan = nx::RemoteServer::localIPv4();
    bool unreachable = true;
    if (! lan.startsWith ("127."))
    {
        juce::StreamingSocket s;
        unreachable = ! s.connect (lan, port, 1000);
    }
    const auto noToken = http (port, "GET /api/streamdeck/state HTTP/1.1\r\n");
    const auto badToken = http (port, "GET /api/streamdeck/state HTTP/1.1\r\nAuthorization: Bearer " + juce::String ("0").paddedLeft ('0', 32) + "\r\n");
    const auto ok = http (port, "GET /api/streamdeck/state HTTP/1.1\r\nAuthorization: Bearer " + token + "\r\n");
    const auto query = http (port, "GET /api/streamdeck/state?k=" + token + " HTTP/1.1\r\n");
    t.check (unreachable && noToken.startsWith ("HTTP/1.1 403") && badToken.startsWith ("HTTP/1.1 403") && ok.startsWith ("HTTP/1.1 200")
                 && ok.contains (R"("bridge")") && query.startsWith ("HTTP/1.1 200"),
             "127.0.0.1 seulement (adresse réseau "_t + lan + " refusée), 403 sans jeton ou avec un mauvais, 200 avec Bearer ou ?k=");

    // SSE: the snapshot at once, then what the app publishes
    SseClient a;
    const bool sseOpen = a.open (port, token) && a.waitFor ("event: state") && a.received.contains (R"("version":1)")
                         && a.received.contains ("text/event-stream");
    pumpUntil ([&] { return bridge.getClientCount() == 1; }, 2000);
    bridge.publish ("patch", R"({"volume":{"volume":0.5}})");
    const bool patched = a.waitFor (R"(event: patch)") && a.waitFor (R"("volume":0.5)");
    t.check (sseOpen && patched && bridge.getClientCount() == 1, "flux SSE : instantané à la connexion, puis chaque changement poussé"_t);

    // 8 clients at most; a closed one frees its place
    std::vector<std::unique_ptr<SseClient>> more;
    for (int i = 0; i < 7; ++i) { more.push_back (std::make_unique<SseClient>()); more.back()->open (port, token); more.back()->waitFor ("event: state"); }
    pumpUntil ([&] { return bridge.getClientCount() == 8; }, 3000);
    const auto ninth = http (port, "GET /api/streamdeck/events HTTP/1.1\r\nAuthorization: Bearer " + token + "\r\n");
    more.back()->s.close();
    more.pop_back();
    for (int i = 0; i < 20 && bridge.getClientCount() > 7; ++i)
    {
        bridge.publish ("patch", "{}");           // the write to the closed socket fails: its place is freed
        pumpUntil ([] { return false; }, 50);
    }
    t.check (ninth.startsWith ("HTTP/1.1 503") && bridge.getClientCount() == 7, "8 clients au plus (le 9e : 503), un client fermé libère sa place"_t);

    // commands: answered from the message thread (the request runs on another thread, as the plugin's)
    juce::String answer, jsonAnswer;
    std::thread req ([&]
    {
        answer = http (port, "POST /api/streamdeck/cmd HTTP/1.1\r\nAuthorization: Bearer " + token + "\r\nContent-Type: application/x-www-form-urlencoded\r\n", "c=ping&v=7");
        jsonAnswer = http (port, "POST /api/streamdeck/cmd HTTP/1.1\r\nAuthorization: Bearer " + token + "\r\nContent-Type: application/json\r\n", R"({"c":"ping","v":"9"})");
    });
    pumpUntil ([&] { return jsonAnswer.isNotEmpty(); }, 8000);
    req.join();
    t.check (answer.contains (R"({"status":"ok","v":"7"})") && jsonAnswer.contains (R"("v":"9")"), "commande exécutée sur le fil de messages, réponse avec son statut (formulaire ou JSON)"_t);

    more.clear();
    a.s.close();
    bridge.stop();
    t.check (! bridge.isRunning() && ! pairing.exists(), "arrêt : streamdeck.json supprimé"_t);
}
