// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// A tiny HTTP/1.1 server on 127.0.0.1 for the tests: one handler (path + query -> status + body), every request kept
// with its User-Agent, and an optional delay before answering (a server that hangs).
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace nxtest
{

class FakeHttpServer : public juce::Thread
{
public:
    struct Request { juce::String target, userAgent; };
    struct Response { int status = 200; juce::String body; int delayMs = 0; };
    using Handler = std::function<Response (const juce::String& path, const juce::StringPairArray& query)>;

    explicit FakeHttpServer (Handler h) : juce::Thread ("fake http"), handler (std::move (h))
    {
        for (port = 38600; port < 38700; ++port)
            if (listener.createListener (port, "127.0.0.1")) break;
        startThread();
    }

    ~FakeHttpServer() override
    {
        signalThreadShouldExit();
        listener.close();
        stopThread (8000);
    }

    juce::String base() const { return "http://127.0.0.1:" + juce::String (port) + "/api"; }
    std::vector<Request> requests() const { std::lock_guard<std::mutex> l (lock); return log; }
    int count() const { std::lock_guard<std::mutex> l (lock); return (int) log.size(); }

    int port = 0;

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> c (listener.waitForNextConnection());
            if (c == nullptr) continue;
            juce::String head;
            char buf[2048];
            while (! head.contains ("\r\n\r\n") && c->waitUntilReady (true, 2000) == 1)
            {
                const int n = c->read (buf, sizeof (buf), false);
                if (n <= 0) break;
                head += juce::String::fromUTF8 (buf, n);
            }
            const auto target = head.upToFirstOccurrenceOf ("\r\n", false, false).fromFirstOccurrenceOf (" ", false, false)
                                    .upToLastOccurrenceOf (" ", false, false);
            juce::String ua;
            for (auto& line : juce::StringArray::fromLines (head))
                if (line.startsWithIgnoreCase ("User-Agent:")) ua = line.fromFirstOccurrenceOf (":", false, false).trim();
            {
                std::lock_guard<std::mutex> l (lock);
                log.push_back ({ target, ua });
            }
            juce::StringPairArray query;
            for (auto& kv : juce::StringArray::fromTokens (target.fromFirstOccurrenceOf ("?", false, false), "&", {}))
                query.set (kv.upToFirstOccurrenceOf ("=", false, false),
                           juce::URL::removeEscapeChars (kv.fromFirstOccurrenceOf ("=", false, false).replace ("+", " ")));
            const auto r = handler (target.upToFirstOccurrenceOf ("?", false, false), query);
            std::shared_ptr<juce::StreamingSocket> socket (c.release());
            auto answer = [socket, r]
            {
                juce::Thread::sleep (r.delayMs);
                const auto body = r.body.toStdString();
                const auto reply = "HTTP/1.1 " + juce::String (r.status) + (r.status == 200 ? " OK" : " Error") + "\r\nContent-Type: application/json\r\n"
                                   + "Content-Length: " + juce::String ((int) body.size()) + "\r\nConnection: close\r\n\r\n";
                socket->write (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8());
                socket->write (body.data(), (int) body.size());
            };
            if (r.delayMs > 0) juce::Thread::launch (answer);   // a hanging answer does not hold up the next requests
            else answer();
        }
    }

    Handler handler;
    juce::StreamingSocket listener;
    mutable std::mutex lock;
    std::vector<Request> log;
};

} // namespace nxtest
