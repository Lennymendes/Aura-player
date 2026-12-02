// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Scrobbling (integrations thread only):
// - ScrobbleTracker turns the "what is playing" snapshots into events: Now Playing when a playback starts, one Scrobble
//   per playback once the time really listened (wall clock while playing: pauses do not count, seeks do not add
//   anything) reaches half the duration or 4 minutes. Tracks under 30 s, or without a duration, are never scrobbled.
//   A new playback: another track, a new track change from the engine (serial), or a repeat (the position wraps from
//   the end back to the start).
// - ScrobbleQueue keeps the scrobbles not sent yet in scrobbles-pending.json (1000 per service at most, the oldest go
//   first; Last.fm / Libre.fm refuse plays older than 14 days, those are dropped). Sent again as soon as a request
//   works, or every minute (up to 15 min when it keeps failing).
// - The tokens never go to the queue file or the log (Secrets.h masks them anyway).
#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include "DiscordPresence.h"
#include "HttpTransport.h"

namespace nx
{

struct ScrobbleTrack
{
    juce::String title, artist, album, albumArtist;
    double duration = 0.0;
    int trackNumber = 0;
    juce::int64 timestamp = 0;              // when the playback started (Unix seconds)
    juce::var toVar() const;
    static ScrobbleTrack fromVar (const juce::var& v);
};

class ScrobbleTracker
{
public:
    struct Event { enum Kind { NowPlaying, Scrobble } kind; ScrobbleTrack track; };
    std::vector<Event> update (const PresenceInfo& info, juce::int64 nowMs);
    double listenedSeconds() const noexcept { return listened; }
    static double threshold (double duration) { return juce::jmin (duration / 2.0, 240.0); }

private:
    bool active = false, lastPlaying = false, nowPlayingSent = false, scrobbled = false;
    juce::String key;
    int serial = -1;
    double lastPos = 0.0, listened = 0.0;
    juce::int64 lastWall = 0;
    ScrobbleTrack track;
};

class ScrobbleQueue
{
public:
    explicit ScrobbleQueue (juce::File file);
    void add (const juce::String& service, const ScrobbleTrack& t, juce::int64 nowMs);
    std::vector<ScrobbleTrack> peek (const juce::String& service, int max) const;
    void remove (const juce::String& service, int count);
    int size (const juce::String& service) const;
    void save() const;
    static constexpr int maxPerService = 1000;

private:
    void prune (const juce::String& service, juce::int64 nowMs);
    juce::File file;
    std::map<juce::String, std::vector<ScrobbleTrack>> pending;
};

struct ScrobbleResult
{
    enum Kind { Ok, Retry, Drop, AuthLost } kind = Retry;
    juce::String message;
    static ScrobbleResult fromStatus (int httpStatus);
};

class ScrobbleService
{
public:
    virtual ~ScrobbleService() = default;
    virtual juce::String id() const = 0;
    virtual juce::String name() const = 0;
    virtual int maxBatch() const = 0;
    virtual ScrobbleResult nowPlaying (const ScrobbleTrack& t) = 0;
    virtual ScrobbleResult scrobble (const std::vector<ScrobbleTrack>& batch) = 0;
    HttpTransport transport;
};

class ListenBrainzService final : public ScrobbleService
{
public:
    ListenBrainzService (juce::String userToken, HttpTransport http);
    juce::String id() const override { return "listenbrainz"; }
    juce::String name() const override { return "ListenBrainz"; }
    int maxBatch() const override { return 100; }
    ScrobbleResult nowPlaying (const ScrobbleTrack& t) override;
    ScrobbleResult scrobble (const std::vector<ScrobbleTrack>& batch) override;

    struct Validation { bool valid = false, reachable = false; juce::String user; };
    /** GET /1/validate-token. Blocking: never on the UI thread. */
    static Validation validate (const juce::String& token, const HttpTransport& http);
    /** The submit-listens body (tests). */
    static juce::String payload (const juce::String& listenType, const std::vector<ScrobbleTrack>& tracks);
    static constexpr const char* api = "https://api.listenbrainz.org";

private:
    ScrobbleResult post (const juce::String& body);
    juce::String token;
};

/** Last.fm and Libre.fm: the AudioScrobbler 2.0 API (signed calls, XML answers). Desktop sign-in: auth.getToken,
    the user approves Aura in the browser, then auth.getSession (polled) gives the session key. */
class AudioScrobblerService final : public ScrobbleService
{
public:
    struct Endpoints { juce::String id, name, api, authPage; };
    static Endpoints lastfm();
    static Endpoints librefm();

    AudioScrobblerService (Endpoints ep, juce::String apiKey, juce::String apiSecret, juce::String sessionKey, HttpTransport http);
    juce::String id() const override { return endpoints.id; }
    juce::String name() const override { return endpoints.name; }
    int maxBatch() const override { return 50; }
    ScrobbleResult nowPlaying (const ScrobbleTrack& t) override;
    ScrobbleResult scrobble (const std::vector<ScrobbleTrack>& batch) override;

    /** md5 of the sorted name + value pairs (format and callback left out) followed by the secret. */
    static juce::String signature (const juce::StringPairArray& params, const juce::String& secret);
    /** The answer: Ok, or the error code mapped (9 invalid session -> AuthLost; 11, 16, 29 -> Retry; others -> Drop). */
    static ScrobbleResult resultOf (const HttpResponse& r);

    // sign-in (blocking: never on the UI thread)
    static juce::String getToken (const Endpoints& ep, const juce::String& key, const juce::String& secret, const HttpTransport& http);
    static juce::URL authorizeUrl (const Endpoints& ep, const juce::String& key, const juce::String& token);
    struct Session { bool ok = false, pending = false, reachable = true; juce::String user, key; };
    /** pending: the user has not approved yet (error 14). */
    static Session getSession (const Endpoints& ep, const juce::String& key, const juce::String& secret, const juce::String& token, const HttpTransport& http);

private:
    HttpResponse call (juce::StringPairArray params) const;
    Endpoints endpoints;
    juce::String apiKey, apiSecret, session;
};

struct ScrobbleConfig
{
    struct Account
    {
        bool enabled = false;
        juce::String token, user;            // ListenBrainz user token / Last.fm, Libre.fm session key
        juce::String apiKey, apiSecret;      // Last.fm, Libre.fm
        bool operator== (const Account&) const = default;
        bool usable() const { return enabled && token.isNotEmpty(); }
    };
    Account listenbrainz, lastfm, librefm;
    bool any() const { return listenbrainz.usable() || lastfm.usable() || librefm.usable(); }
    bool operator== (const ScrobbleConfig&) const = default;
};

class Scrobbler
{
public:
    explicit Scrobbler (juce::File queueFile) : queue (std::move (queueFile)) {}
    void tick (const ScrobbleConfig& cfg, const PresenceInfo& info, juce::int64 nowMs);

    /** Any thread. */
    int pendingCount (const juce::String& service) const;
    bool authLost (const juce::String& service) const;

    HttpTransport transport = defaultHttpTransport();
    int retryMs = 60000;
    ScrobbleTracker tracker;                // tests

private:
    void rebuild (const ScrobbleConfig& cfg);
    void flush (juce::int64 nowMs);
    void handle (ScrobbleService& s, const ScrobbleResult& r, const juce::String& what);

    ScrobbleConfig current;
    bool built = false;
    std::vector<std::unique_ptr<ScrobbleService>> services;
    ScrobbleQueue queue;
    std::map<juce::String, juce::int64> nextTry, delay;
    std::map<juce::String, int> counts;
    std::map<juce::String, bool> lost;
    mutable juce::CriticalSection statusLock;
};

} // namespace nx
