// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// RangeStream + StreamCache (Google Drive streaming): bytes identical to the file read straight or with random seeks,
// a second reading from the cache without any request, a server that ignores Range (200), 429 / 401 / a dropped
// connection survived, requests only on the stream's own thread, the LRU never removing a file in use.
#include "TestFramework.h"
#include "MockHttpServer.h"
#include "../Source/Providers/RangeStream.h"
#include <set>
#include <thread>

namespace
{
    juce::MemoryBlock randomData (size_t n, int seed)
    {
        juce::MemoryBlock m (n);
        juce::Random r (seed);
        auto* p = static_cast<uint8_t*> (m.getData());
        for (size_t i = 0; i < n; ++i) p[i] = (uint8_t) r.nextInt (256);
        return m;
    }
    bool same (const juce::MemoryBlock& data, juce::int64 at, const void* got, int n)
    {
        return at + n <= (juce::int64) data.getSize() && std::memcmp (static_cast<const char*> (data.getData()) + at, got, (size_t) n) == 0;
    }
}

NX_TEST_SECTION (162, "RangeStream (Google Drive) : octets identiques en lecture et en sauts, cache sans requête, 200 / 206, 429, 401, coupure, éviction LRU sans toucher au fichier lu")
{
    const auto data = randomData ((size_t) (5.5 * 1024 * 1024), 162);
    std::atomic<int> fail429 { 0 }, fail401 { 0 }, cut { 0 };
    std::atomic<bool> honour { true };
    juce::String token = "tok1";
    std::mutex tokenLock;
    nxtest::MockHttpServer server ([&] (const nx::RemoteServer::Request& req)
    {
        if (req.path == "/stall") juce::Thread::sleep (4000);          // a network that hangs
        if (fail429.load() > 0) { --fail429; return nxtest::FakeResponse::json (429, R"({"error":"rateLimitExceeded"})"); }
        {
            std::lock_guard<std::mutex> l (tokenLock);
            if (fail401.load() > 0 && req.headers["authorization"] == "Bearer tok1") { --fail401; return nxtest::FakeResponse::json (401, R"({"error":"expired"})"); }
        }
        auto r = nxtest::rangeResponse (data, req.headers["range"], honour.load());
        if (cut.load() > 0 && r.body.getSize() > 300000) { --cut; r.cutAfter = 300000; }
        return r;
    });
    auto cacheDir = t.tempDir.getChildFile ("rangestream162");
    nx::StreamCache cache (cacheDir, 64ll << 20);
    std::set<std::thread::id> fetchThreads;
    std::mutex threadsLock;
    auto fetcher = [&] (const juce::String& path)
    {
        auto http = nx::httpRangeFetcher (juce::URL (server.base() + path), [&] { std::lock_guard<std::mutex> l (tokenLock); return "Authorization: Bearer " + token; }, 5000);
        return nx::RangeFetcher ([http, &fetchThreads, &threadsLock] (juce::int64 o, juce::int64 n, const std::function<bool (const void*, size_t)>& sink)
        {
            { std::lock_guard<std::mutex> l (threadsLock); fetchThreads.insert (std::this_thread::get_id()); }
            return http (o, n, sink);
        });
    };
    nx::RangeStream::Options fast;
    fast.retryMs = { 10, 20, 40, 80, 160, 320 };
    fast.readTimeoutMs = 15000;

    // 1. read straight through
    bool straight = true;
    juce::String why;
    {
        nx::RangeStream s (cache.acquire ("fileA", (juce::int64) data.getSize()), fetcher ("/a"), fast);
        std::vector<char> buf (65536);
        juce::int64 at = 0;
        while (! s.isExhausted())
        {
            const int n = s.read (buf.data(), (int) buf.size());
            if (n <= 0 || ! same (data, at, buf.data(), n)) { straight = false; break; }
            at += n;
        }
        straight = straight && at == (juce::int64) data.getSize();
        if (! straight) why = " (" + s.getError() + ", " + juce::String (s.getRequestCount()) + " requête(s), arrêt à " + juce::String (at) + ")";
    }
    t.check (straight, "lecture d'un bout à l'autre : octets identiques au fichier distant (5,5 Mo)"_t + why);

    // 2. random seeks on a new file, then the same file again: from the cache, no request at all
    bool seeks = true;
    {
        nx::RangeStream s (cache.acquire ("fileB", (juce::int64) data.getSize()), fetcher ("/b"), fast);
        juce::Random r (7);
        std::vector<char> buf (200000);
        for (int i = 0; i < 120 && seeks; ++i)
        {
            const auto at = (juce::int64) r.nextInt ((int) data.getSize() - 10);
            const int n = juce::jmin ((int) buf.size(), 1 + r.nextInt (150000), (int) ((juce::int64) data.getSize() - at));
            s.setPosition (at);
            int got = 0;
            while (got < n) { const int k = s.read (buf.data() + got, n - got); if (k <= 0) break; got += k; }
            seeks = got == n && same (data, at, buf.data(), n);
        }
    }
    const int before = server.requests.load();
    bool cached = true;
    {
        nx::RangeStream s (cache.acquire ("fileA", (juce::int64) data.getSize()), fetcher ("/a"), fast);
        std::vector<char> buf (1 << 20);
        for (juce::int64 at = 0; at < (juce::int64) data.getSize();)
        {
            const int n = s.read (buf.data(), (int) buf.size());
            if (n <= 0 || ! same (data, at, buf.data(), n)) { cached = false; break; }
            at += n;
        }
    }
    t.check (seeks && cached && server.requests.load() == before, "120 sauts au hasard identiques ; relecture depuis le cache disque : aucune requête"_t);

    // 3. a server that ignores Range (200 + whole body); 429 twice, a 401 (new token), a dropped connection
    honour = false;
    bool whole = true;
    {
        nx::RangeStream s (cache.acquire ("fileC", (juce::int64) data.getSize()), fetcher ("/c"), fast);
        std::vector<char> buf (100000);
        s.setPosition (3'000'000);
        whole = s.read (buf.data(), (int) buf.size()) == (int) buf.size() && same (data, 3'000'000, buf.data(), (int) buf.size());
    }
    honour = true;
    fail429 = 2;
    fail401 = 1;
    cut = 1;
    int refreshes = 0;
    bool resilient = true;
    {
        auto opts = fast;
        opts.onUnauthorized = [&] { std::lock_guard<std::mutex> l (tokenLock); token = "tok2"; ++refreshes; return true; };
        nx::RangeStream s (cache.acquire ("fileD", (juce::int64) data.getSize()), fetcher ("/d"), opts);
        std::vector<char> buf (65536);
        for (juce::int64 at = 0; at < (juce::int64) data.getSize();)
        {
            const int n = s.read (buf.data(), (int) buf.size());
            if (n <= 0 || ! same (data, at, buf.data(), n)) { resilient = false; break; }
            at += n;
        }
    }
    {
        std::lock_guard<std::mutex> l (threadsLock);
        resilient = resilient && fetchThreads.count (std::this_thread::get_id()) == 0;   // never on the reader's thread
    }
    t.check (whole && resilient && refreshes == 1 && fail429.load() == 0 && cut.load() == 0,
             "serveur sans Range (200) ; 429 deux fois, 401 (jeton renouvelé une fois), connexion coupée : lecture complète et identique, requêtes hors du fil lecteur"_t);

    // 4. the LRU: over the budget, the oldest goes, never a file still open
    bool lru;
    {
        auto playing = cache.acquire ("fileA", (juce::int64) data.getSize());     // pinned while held (the most used, too)
        cache.setMaxBytes (7ll << 20);
        lru = cacheDir.getChildFile ("fileA.bin").existsAsFile() && cache.usedBytes() <= (7ll << 20) + (juce::int64) data.getSize()
           && cache.isPinned ("fileA");
        cache.setMaxBytes (1);
        lru = lru && cacheDir.getChildFile ("fileA.bin").existsAsFile();           // still there: in use
    }
    cache.evict();
    lru = lru && ! cacheDir.getChildFile ("fileA.bin").existsAsFile() && cache.usedBytes() == 0;
    cache.setMaxBytes (64ll << 20);
    t.check (lru, "cache borné : les plus anciens partent, jamais le fichier en cours de lecture ; libéré, il part aussi"_t);

    // 5. a read that straddles a block already cached and the next one, missing: the request for the next one used to be
    //    cancelled at every attempt ("a seek back"), and playback stopped there for good (real Drive, ~34 s in)
    bool straddle;
    {
        auto o = fast;
        o.readAheadBytes = 0;                           // only what is read: block 0 cached, block 1 not
        o.readTimeoutMs = 4000;
        nx::RangeStream s (cache.acquire ("straddle", (juce::int64) data.getSize()), fetcher ("/s"), o);
        char head[100], cross[100];
        straddle = s.read (head, 100) == 100 && same (data, 0, head, 100);
        const auto at = nx::CachedFile::blockSize - 10;
        s.setPosition (at);
        straddle = straddle && s.read (cross, 100) == 100 && same (data, at, cross, 100) && ! s.isExhausted();
    }
    t.check (straddle, "lecture à cheval sur un bloc en cache et le suivant : le suivant est bien téléchargé"_t);

    // 6. a network that hangs: the decoder thread asked to stop leaves its read at once (a thread killed in the wait
    //    kept the stream's lock: Aura froze when quitting), and closing the stream does not wait for the request
    struct Reader final : juce::Thread
    {
        explicit Reader (nx::RangeStream& st) : juce::Thread ("decodeur"), s (st) {}
        void run() override { char b[16]; got = s.read (b, 16); }
        nx::RangeStream& s;
        std::atomic<int> got { -1 };
    };
    auto stalled = std::make_unique<nx::RangeStream> (cache.acquire ("stall", (juce::int64) data.getSize()),
                                                      nx::httpRangeFetcher (juce::URL (server.base() + "/stall"), {}, 20000), fast);
    Reader reader (*stalled);
    reader.startThread();
    juce::Thread::sleep (300);
    const auto t0 = juce::Time::getMillisecondCounter();
    const bool stopped = reader.stopThread (2000);
    stalled.reset();
    const auto took = juce::Time::getMillisecondCounter() - t0;
    t.check (stopped && reader.got.load() == 0 && took < 1500,
             "réseau bloqué : le fil décodeur arrêté sort de sa lecture, le flux se ferme sans attendre la requête ("_t + juce::String ((int) took) + " ms)");
}
