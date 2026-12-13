// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// A small HTTP server on 127.0.0.1 for the tests (Range streams, Google sign-in and Drive): each request goes to a
// handler, on the server's own threads. No internet involved.
#pragma once

#include "../Source/Remote/RemoteServer.h"
#include <atomic>
#include <functional>
#include <thread>
#if ! JUCE_WINDOWS
 #include <csignal>
#endif

namespace nxtest
{

struct FakeResponse
{
    int status = 200;
    juce::MemoryBlock body;
    juce::StringPairArray headers;          // extra headers (Content-Range...)
    juce::String mime = "application/json";
    int cutAfter = -1;                      // >= 0: the connection drops after this many body bytes
    static FakeResponse json (int status, const juce::String& text)
    {
        FakeResponse r;
        r.status = status;
        r.body.append (text.toRawUTF8(), text.getNumBytesAsUTF8());
        return r;
    }
};

class FakeHttpServer
{
public:
    using Handler = std::function<FakeResponse (const nx::RemoteServer::Request&)>;

    explicit FakeHttpServer (Handler h) : handler (std::move (h))
    {
       #if ! JUCE_WINDOWS
        ::signal (SIGPIPE, SIG_IGN);              // a client that stops reading (a cancelled range) must not end the bench
       #endif
        for (int i = 0; i < 20 && ! listener.createListener (0, "127.0.0.1"); ++i) juce::Thread::sleep (20);
        port = listener.getBoundPort();
        accept = std::thread ([this] { run(); });
    }
    ~FakeHttpServer()
    {
        stop = true;
        listener.close();
        if (accept.joinable()) accept.join();
        for (auto& t : workers) if (t.joinable()) t.join();
    }
    juce::String base() const { return "http://127.0.0.1:" + juce::String (port); }
    int getPort() const noexcept { return port; }
    std::atomic<int> requests { 0 }, accepted { 0 }, unreadable { 0 };

private:
    void run()
    {
        while (! stop.load())
        {
            // poll: close() does not wake a blocked accept() on a listener bound to port 0 (JUCE connects to port 0)
            if (listener.waitUntilReady (true, 100) != 1) continue;
            std::shared_ptr<juce::StreamingSocket> s (listener.waitForNextConnection());
            if (s == nullptr) { if (! stop.load()) juce::Thread::sleep (2); continue; }
            ++accepted;
            workers.emplace_back ([this, s] { serve (*s); });
        }
    }
    void serve (juce::StreamingSocket& s)
    {
        const auto req = nx::RemoteServer::readRequest (s);
        if (! req.ok) { ++unreadable; return; }
        ++requests;
        const auto r = handler (req);
        const char* text = r.status == 200 ? "OK" : r.status == 206 ? "Partial Content" : r.status == 401 ? "Unauthorized" : r.status == 404 ? "Not Found" : "Error";
        juce::String head;
        head << "HTTP/1.1 " << r.status << " " << text << "\r\nContent-Type: " << r.mime << "\r\nContent-Length: " << (juce::int64) r.body.getSize()
             << "\r\nConnection: close\r\n";
        for (auto& k : r.headers.getAllKeys()) head << k << ": " << r.headers[k] << "\r\n";
        head << "\r\n";
        s.write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
        const auto n = r.cutAfter >= 0 ? std::min ((size_t) r.cutAfter, r.body.getSize()) : r.body.getSize();
        int stalls = 0;
        for (size_t at = 0; at < n;)
        {
            // readRequest left the socket non-blocking: a full send buffer is "try again", not the end
            const int w = s.write (static_cast<const char*> (r.body.getData()) + at, (int) std::min<size_t> (n - at, 65536));
            if (w <= 0) { if (++stalls < 500 && s.waitUntilReady (false, 100) >= 0) continue; break; }    // bounded: a gone client ends it
            stalls = 0;
            at += (size_t) w;
        }
        s.close();
    }

    Handler handler;
    juce::StreamingSocket listener;
    int port = 0;
    std::atomic<bool> stop { false };
    std::thread accept;
    std::vector<std::thread> workers;
};

/** Answers a Range request on `data` like Drive's alt=media (206 + Content-Range), or 200 with the whole body. */
inline FakeResponse rangeResponse (const juce::MemoryBlock& data, const juce::String& range, bool honourRange = true)
{
    FakeResponse r;
    r.mime = "application/octet-stream";
    juce::int64 from = 0, to = (juce::int64) data.getSize() - 1;
    if (honourRange && range.startsWith ("bytes="))
    {
        from = range.fromFirstOccurrenceOf ("=", false, false).upToFirstOccurrenceOf ("-", false, false).getLargeIntValue();
        const auto end = range.fromFirstOccurrenceOf ("-", false, false);
        if (end.isNotEmpty()) to = std::min (to, end.getLargeIntValue());
        r.status = 206;
        r.headers.set ("Content-Range", "bytes " + juce::String (from) + "-" + juce::String (to) + "/" + juce::String ((juce::int64) data.getSize()));
    }
    if (from <= to) r.body.append (static_cast<const char*> (data.getData()) + from, (size_t) (to - from + 1));
    return r;
}

} // namespace nxtest
