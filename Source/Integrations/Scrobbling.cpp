// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "Scrobbling.h"
#include "../Core/AudioLog.h"
#include <juce_cryptography/juce_cryptography.h>

namespace nx
{

juce::var ScrobbleTrack::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("title", title);
    o->setProperty ("artist", artist);
    o->setProperty ("album", album);
    o->setProperty ("albumArtist", albumArtist);
    o->setProperty ("duration", duration);
    o->setProperty ("track", trackNumber);
    o->setProperty ("ts", timestamp);
    return juce::var (o);
}

ScrobbleTrack ScrobbleTrack::fromVar (const juce::var& v)
{
    ScrobbleTrack t;
    t.title = v.getProperty ("title", {}).toString();
    t.artist = v.getProperty ("artist", {}).toString();
    t.album = v.getProperty ("album", {}).toString();
    t.albumArtist = v.getProperty ("albumArtist", {}).toString();
    t.duration = (double) v.getProperty ("duration", 0.0);
    t.trackNumber = (int) v.getProperty ("track", 0);
    t.timestamp = (juce::int64) v.getProperty ("ts", 0);
    return t;
}

//==============================================================================
std::vector<ScrobbleTracker::Event> ScrobbleTracker::update (const PresenceInfo& info, juce::int64 nowMs)
{
    std::vector<Event> events;
    if (! info.hasTrack || info.title.isEmpty()) { active = false; return events; }
    const auto k = info.title + "\x1f" + info.artist + "\x1f" + info.album + "\x1f" + juce::String (info.duration, 1);
    // a repeat: the position goes back to the start from the last seconds of the track
    const bool wrapped = active && info.duration > 0.0 && lastPos >= juce::jmax (info.duration - 3.0, info.duration * 0.9) && info.position < 3.0;
    if (! active || k != key || info.serial != serial || wrapped)
    {
        active = true;
        key = k;
        serial = info.serial;
        listened = 0.0;
        nowPlayingSent = scrobbled = false;
        track = {};
        track.title = info.title;
        track.artist = info.artist;
        track.album = info.album;
        track.albumArtist = info.albumArtist;
        track.duration = info.duration;
        track.trackNumber = info.trackNumber;
        track.timestamp = nowMs / 1000;
    }
    else if (lastPlaying && info.playing)
        listened += juce::jlimit (0.0, 15.0, (double) (nowMs - lastWall) / 1000.0);   // wall clock: a seek adds nothing
    lastWall = nowMs;
    lastPlaying = info.playing;
    lastPos = info.position;
    if (info.playing && ! nowPlayingSent)
    {
        nowPlayingSent = true;
        events.push_back ({ Event::NowPlaying, track });
    }
    if (! scrobbled && track.duration >= 30.0 && listened >= threshold (track.duration))
    {
        scrobbled = true;
        events.push_back ({ Event::Scrobble, track });
    }
    return events;
}

//==============================================================================
ScrobbleQueue::ScrobbleQueue (juce::File f) : file (std::move (f))
{
    if (const auto v = juce::JSON::parse (file); auto* o = v.getDynamicObject())
        for (auto& p : o->getProperties())
            if (auto* list = p.value.getArray())
                for (auto& item : *list) pending[p.name.toString()].push_back (ScrobbleTrack::fromVar (item));
}

void ScrobbleQueue::prune (const juce::String& service, juce::int64 nowMs)
{
    auto& list = pending[service];
    if (service != "listenbrainz")      // Last.fm / Libre.fm refuse plays older than 14 days
        list.erase (std::remove_if (list.begin(), list.end(), [nowMs] (const ScrobbleTrack& t) { return nowMs / 1000 - t.timestamp > 14 * 24 * 3600; }), list.end());
    if ((int) list.size() > maxPerService) list.erase (list.begin(), list.begin() + ((int) list.size() - maxPerService));
}

void ScrobbleQueue::add (const juce::String& service, const ScrobbleTrack& t, juce::int64 nowMs)
{
    pending[service].push_back (t);
    prune (service, nowMs);
}

std::vector<ScrobbleTrack> ScrobbleQueue::peek (const juce::String& service, int max) const
{
    const auto it = pending.find (service);
    if (it == pending.end()) return {};
    return { it->second.begin(), it->second.begin() + juce::jmin (max, (int) it->second.size()) };
}

void ScrobbleQueue::remove (const juce::String& service, int count)
{
    auto& list = pending[service];
    list.erase (list.begin(), list.begin() + juce::jmin (count, (int) list.size()));
}

int ScrobbleQueue::size (const juce::String& service) const
{
    const auto it = pending.find (service);
    return it == pending.end() ? 0 : (int) it->second.size();
}

void ScrobbleQueue::save() const
{
    auto* o = new juce::DynamicObject();
    for (auto& [service, list] : pending)
    {
        if (list.empty()) continue;
        juce::Array<juce::var> items;
        for (auto& t : list) items.add (t.toVar());
        o->setProperty (service, items);
    }
    if (o->getProperties().isEmpty()) { delete o; file.deleteFile(); return; }
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (o), true));      // written aside, then moved in place
}

//==============================================================================
ScrobbleResult ScrobbleResult::fromStatus (int status)
{
    ScrobbleResult r;
    if (status >= 200 && status < 300) r.kind = Ok;
    else if (status == 401 || status == 403) r.kind = AuthLost;
    else if (status == 400) r.kind = Drop;                                // the server refuses this data: retrying will not help
    else r.kind = Retry;                                                  // offline (0), 429, 5xx
    r.message = status == 0 ? juce::String ("hors ligne") : "HTTP " + juce::String (status);
    return r;
}

ListenBrainzService::ListenBrainzService (juce::String userToken, HttpTransport http) : token (std::move (userToken))
{
    transport = std::move (http);
}

juce::String ListenBrainzService::payload (const juce::String& listenType, const std::vector<ScrobbleTrack>& tracks)
{
    juce::Array<juce::var> listens;
    for (auto& t : tracks)
    {
        auto* info = new juce::DynamicObject();
        info->setProperty ("media_player", "Aura");
        info->setProperty ("submission_client", "Aura");
        info->setProperty ("submission_client_version", NX_VERSION);
        if (t.duration > 0.0) info->setProperty ("duration_ms", (juce::int64) std::llround (t.duration * 1000.0));
        if (t.trackNumber > 0) info->setProperty ("tracknumber", t.trackNumber);
        auto* meta = new juce::DynamicObject();
        meta->setProperty ("artist_name", t.artist);
        meta->setProperty ("track_name", t.title);
        if (t.album.isNotEmpty()) meta->setProperty ("release_name", t.album);
        meta->setProperty ("additional_info", juce::var (info));
        auto* listen = new juce::DynamicObject();
        if (listenType != "playing_now") listen->setProperty ("listened_at", t.timestamp);
        listen->setProperty ("track_metadata", juce::var (meta));
        listens.add (juce::var (listen));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("listen_type", listenType);
    root->setProperty ("payload", listens);
    return juce::JSON::toString (juce::var (root), true);
}

ScrobbleResult ListenBrainzService::post (const juce::String& body)
{
    juce::StringPairArray headers;
    headers.set ("Authorization", "Token " + token);
    headers.set ("Content-Type", "application/json");
    return ScrobbleResult::fromStatus (transport ("POST", juce::URL (juce::String (api) + "/1/submit-listens"), headers, body).status);
}

ScrobbleResult ListenBrainzService::nowPlaying (const ScrobbleTrack& t) { return post (payload ("playing_now", { t })); }

ScrobbleResult ListenBrainzService::scrobble (const std::vector<ScrobbleTrack>& batch)
{
    return post (payload (batch.size() == 1 ? "single" : "import", batch));
}

ListenBrainzService::Validation ListenBrainzService::validate (const juce::String& token, const HttpTransport& http)
{
    Validation v;
    juce::StringPairArray headers;
    headers.set ("Authorization", "Token " + token.trim());
    const auto r = http ("GET", juce::URL (juce::String (api) + "/1/validate-token"), headers, {});
    v.reachable = r.status != 0 && r.status < 500;
    const auto json = r.json();
    v.valid = r.ok() && (bool) json.getProperty ("valid", false);
    v.user = json.getProperty ("user_name", {}).toString();
    return v;
}

//==============================================================================
AudioScrobblerService::Endpoints AudioScrobblerService::lastfm()  { return { "lastfm", "Last.fm", "https://ws.audioscrobbler.com/2.0/", "https://www.last.fm/api/auth/" }; }
AudioScrobblerService::Endpoints AudioScrobblerService::librefm() { return { "librefm", "Libre.fm", "https://libre.fm/2.0/", "https://libre.fm/api/auth/" }; }

AudioScrobblerService::AudioScrobblerService (Endpoints ep, juce::String key, juce::String secret, juce::String sk, HttpTransport http)
    : endpoints (std::move (ep)), apiKey (std::move (key)), apiSecret (std::move (secret)), session (std::move (sk))
{
    transport = std::move (http);
}

juce::String AudioScrobblerService::signature (const juce::StringPairArray& params, const juce::String& secret)
{
    auto keys = params.getAllKeys();
    keys.sort (false);                                  // byte order, as the API asks
    juce::String s;
    for (auto& k : keys)
        if (k != "format" && k != "callback") s << k << params[k];
    s << secret;
    return juce::MD5 (s.toUTF8()).toHexString();
}

ScrobbleResult AudioScrobblerService::resultOf (const HttpResponse& r)
{
    ScrobbleResult res;
    if (r.status == 0) { res.kind = ScrobbleResult::Retry; res.message = "hors ligne"; return res; }
    const auto xml = juce::parseXML (r.body);
    if (xml != nullptr && xml->getStringAttribute ("status") == "ok") { res.kind = ScrobbleResult::Ok; return res; }
    const auto* err = xml != nullptr ? xml->getChildByName ("error") : nullptr;
    const int code = err != nullptr ? err->getIntAttribute ("code") : 0;
    res.message = code != 0 ? "erreur " + juce::String (code) : "HTTP " + juce::String (r.status);
    if (code == 9 || code == 4 || code == 10 || code == 26) res.kind = ScrobbleResult::AuthLost;   // session / key no longer valid
    else if (code == 11 || code == 16 || code == 29 || (code == 0 && (r.status >= 500 || r.status == 429))) res.kind = ScrobbleResult::Retry;
    else if (code == 0 && r.ok()) res.kind = ScrobbleResult::Retry;                                  // an answer we cannot read
    else res.kind = ScrobbleResult::Drop;
    return res;
}

HttpResponse AudioScrobblerService::call (juce::StringPairArray params) const
{
    params.set ("api_key", apiKey);
    params.set ("sk", session);
    params.set ("api_sig", signature (params, apiSecret));
    juce::StringPairArray headers;
    headers.set ("Content-Type", "application/x-www-form-urlencoded");
    return transport ("POST", juce::URL (endpoints.api), headers, formEncode (params));
}

ScrobbleResult AudioScrobblerService::nowPlaying (const ScrobbleTrack& t)
{
    juce::StringPairArray p;
    p.set ("method", "track.updateNowPlaying");
    p.set ("artist", t.artist);
    p.set ("track", t.title);
    if (t.album.isNotEmpty()) p.set ("album", t.album);
    if (t.albumArtist.isNotEmpty()) p.set ("albumArtist", t.albumArtist);
    if (t.duration > 0.0) p.set ("duration", juce::String (juce::roundToInt (t.duration)));
    if (t.trackNumber > 0) p.set ("trackNumber", juce::String (t.trackNumber));
    return resultOf (call (p));
}

ScrobbleResult AudioScrobblerService::scrobble (const std::vector<ScrobbleTrack>& batch)
{
    juce::StringPairArray p;
    p.set ("method", "track.scrobble");
    for (size_t i = 0; i < batch.size(); ++i)
    {
        const auto& t = batch[i];
        const auto n = "[" + juce::String ((int) i) + "]";
        p.set ("artist" + n, t.artist);
        p.set ("track" + n, t.title);
        p.set ("timestamp" + n, juce::String (t.timestamp));
        if (t.album.isNotEmpty()) p.set ("album" + n, t.album);
        if (t.albumArtist.isNotEmpty()) p.set ("albumArtist" + n, t.albumArtist);
        if (t.duration > 0.0) p.set ("duration" + n, juce::String (juce::roundToInt (t.duration)));
        if (t.trackNumber > 0) p.set ("trackNumber" + n, juce::String (t.trackNumber));
    }
    return resultOf (call (p));
}

juce::String AudioScrobblerService::getToken (const Endpoints& ep, const juce::String& key, const juce::String& secret, const HttpTransport& http)
{
    juce::StringPairArray p;
    p.set ("method", "auth.getToken");
    p.set ("api_key", key);
    p.set ("api_sig", signature (p, secret));
    const auto r = http ("GET", juce::URL (ep.api).withParameter ("method", p["method"]).withParameter ("api_key", key).withParameter ("api_sig", p["api_sig"]), {}, {});
    if (const auto xml = juce::parseXML (r.body); xml != nullptr && xml->getStringAttribute ("status") == "ok")
        if (const auto* tok = xml->getChildByName ("token")) return tok->getAllSubText().trim();
    return {};
}

juce::URL AudioScrobblerService::authorizeUrl (const Endpoints& ep, const juce::String& key, const juce::String& token)
{
    return juce::URL (ep.authPage).withParameter ("api_key", key).withParameter ("token", token);
}

AudioScrobblerService::Session AudioScrobblerService::getSession (const Endpoints& ep, const juce::String& key, const juce::String& secret,
                                                                  const juce::String& token, const HttpTransport& http)
{
    juce::StringPairArray p;
    p.set ("method", "auth.getSession");
    p.set ("api_key", key);
    p.set ("token", token);
    p.set ("api_sig", signature (p, secret));
    const auto r = http ("GET", juce::URL (ep.api).withParameter ("method", p["method"]).withParameter ("api_key", key)
                                                  .withParameter ("token", token).withParameter ("api_sig", p["api_sig"]), {}, {});
    Session s;
    s.reachable = r.status != 0;
    const auto xml = juce::parseXML (r.body);
    if (xml == nullptr) return s;
    if (xml->getStringAttribute ("status") == "ok")
        if (const auto* session = xml->getChildByName ("session"))
        {
            s.user = session->getChildElementAllSubText ("name", {}).trim();
            s.key = session->getChildElementAllSubText ("key", {}).trim();
            s.ok = s.key.isNotEmpty();
        }
    if (const auto* err = xml->getChildByName ("error")) s.pending = err->getIntAttribute ("code") == 14;   // not approved yet
    return s;
}

//==============================================================================
void Scrobbler::rebuild (const ScrobbleConfig& cfg)
{
    services.clear();
    if (cfg.listenbrainz.usable()) services.push_back (std::make_unique<ListenBrainzService> (cfg.listenbrainz.token, transport));
    if (cfg.lastfm.usable())
        services.push_back (std::make_unique<AudioScrobblerService> (AudioScrobblerService::lastfm(), cfg.lastfm.apiKey, cfg.lastfm.apiSecret, cfg.lastfm.token, transport));
    if (cfg.librefm.usable())
        services.push_back (std::make_unique<AudioScrobblerService> (AudioScrobblerService::librefm(), cfg.librefm.apiKey, cfg.librefm.apiSecret, cfg.librefm.token, transport));
    const juce::ScopedLock l (statusLock);
    if (! (cfg.listenbrainz == current.listenbrainz)) lost["listenbrainz"] = false;     // a new token: try again
    if (! (cfg.lastfm == current.lastfm)) lost["lastfm"] = false;
    if (! (cfg.librefm == current.librefm)) lost["librefm"] = false;
    current = cfg;
    built = true;
}

void Scrobbler::handle (ScrobbleService& s, const ScrobbleResult& r, const juce::String& what)
{
    if (r.kind == ScrobbleResult::AuthLost)
    {
        { const juce::ScopedLock l (statusLock); lost[s.id()] = true; }
        audioLog (s.name() + " : " + what + juce::String::fromUTF8 (" refusé (") + r.message + juce::String::fromUTF8 ("), reconnexion nécessaire"));
    }
}

void Scrobbler::flush (juce::int64 nowMs)
{
    bool changed = false;
    for (auto& s : services)
    {
        const auto id = s->id();
        { const juce::ScopedLock l (statusLock); counts[id] = queue.size (id); }
        if (authLost (id) || queue.size (id) == 0 || nowMs < nextTry[id]) continue;
        const auto batch = queue.peek (id, s->maxBatch());
        const auto r = s->scrobble (batch);
        switch (r.kind)
        {
            case ScrobbleResult::Ok:
            case ScrobbleResult::Drop:
                queue.remove (id, (int) batch.size());
                changed = true;
                nextTry[id] = 0;
                delay[id] = 0;
                audioLog (s->name() + " : " + juce::String ((int) batch.size()) + (r.kind == ScrobbleResult::Ok ? juce::String::fromUTF8 (" écoute(s) envoyée(s)")
                                                                                                                 : juce::String::fromUTF8 (" écoute(s) refusée(s) par le service (") + r.message + ")"));
                break;
            case ScrobbleResult::Retry:
                delay[id] = delay[id] == 0 ? retryMs : juce::jmin<juce::int64> (delay[id] * 2, 15 * 60 * 1000);
                nextTry[id] = nowMs + delay[id];
                break;
            case ScrobbleResult::AuthLost:
                handle (*s, r, juce::String::fromUTF8 ("envoi"));
                break;
        }
        const juce::ScopedLock l (statusLock);
        counts[id] = queue.size (id);
    }
    if (changed) queue.save();
}

void Scrobbler::tick (const ScrobbleConfig& cfg, const PresenceInfo& info, juce::int64 nowMs)
{
    if (! cfg.any()) { if (built) { services.clear(); built = false; current = {}; } return; }
    if (! built || ! (cfg == current)) rebuild (cfg);
    for (auto& e : tracker.update (info, nowMs))
    {
        for (auto& s : services)
        {
            const auto id = s->id();
            if (e.kind == ScrobbleTracker::Event::NowPlaying)
            {
                if (authLost (id)) continue;
                const auto r = s->nowPlaying (e.track);
                if (r.kind == ScrobbleResult::Ok) nextTry[id] = 0;              // the network is back: send what waits
                else handle (*s, r, "Now Playing");
            }
            else
            {
                queue.add (id, e.track, nowMs);
                nextTry[id] = 0;
                const juce::ScopedLock l (statusLock);
                counts[id] = queue.size (id);
            }
        }
        if (e.kind == ScrobbleTracker::Event::Scrobble) queue.save();      // kept on disk before any request
    }
    flush (nowMs);
}

int Scrobbler::pendingCount (const juce::String& service) const
{
    const juce::ScopedLock l (statusLock);
    const auto it = counts.find (service);
    return it == counts.end() ? 0 : it->second;
}

bool Scrobbler::authLost (const juce::String& service) const
{
    const juce::ScopedLock l (statusLock);
    const auto it = lost.find (service);
    return it != lost.end() && it->second;
}

} // namespace nx
