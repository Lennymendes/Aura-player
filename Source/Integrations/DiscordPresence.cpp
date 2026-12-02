// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "DiscordPresence.h"
#include "../Core/AudioLog.h"
#include "../Core/Text.h"
#include "../Library/Library.h"
#include "../Library/LibraryDoctor.h"
#include "../Library/TagReader.h"

namespace nx
{

DiscordConfig DiscordConfig::fromVar (const juce::var& v)
{
    DiscordConfig c;
    if (! v.isObject()) return c;
    c.enabled = (bool) v.getProperty ("enabled", false);
    c.details = v.getProperty ("details", c.details).toString();
    c.state = v.getProperty ("state", c.state).toString();
    if (const auto ts = v.getProperty ("timestamps", c.timestamps).toString(); ts == "remaining" || ts == "elapsed" || ts == "hidden") c.timestamps = ts;
    c.showAlbum = (bool) v.getProperty ("showAlbum", c.showAlbum);
    c.onlineCovers = (bool) v.getProperty ("onlineCovers", c.onlineCovers);
    return c;
}

juce::String presenceFormat (const TrackInfo& t)
{
    const auto badge = t.resolutionBadge();
    if (t.isDsd) return badge;
    if (t.lossy || badge.isEmpty()) return t.codec.isNotEmpty() ? t.codec : badge;
    return (t.codec.isNotEmpty() ? t.codec + " " : juce::String()) + badge;
}

juce::String expandPresenceTemplate (const juce::String& pattern, const PresenceInfo& info)
{
    auto s = pattern.replace ("{title}", info.title).replace ("{artist}", info.artist).replace ("{album}", info.album)
                    .replace ("{format}", info.format).replace ("{dac}", info.dac);
    s = s.trim();
    while (s.contains ("  ")) s = s.replace ("  ", " ");
    return s.substring (0, 128);
}

juce::var buildPresenceActivity (const DiscordConfig& cfg, const PresenceInfo& info, const juce::String& coverUrl, juce::int64 nowMs)
{
    if (! info.hasTrack) return {};
    auto* a = new juce::DynamicObject();
    a->setProperty ("type", 2);                                   // Listening
    // Discord rejects texts of one character: pad them
    auto text = [] (juce::String s) { return s.length() == 1 ? s + " " : s; };
    if (const auto d = expandPresenceTemplate (cfg.details, info); d.isNotEmpty()) a->setProperty ("details", text (d));
    if (const auto s = expandPresenceTemplate (cfg.state, info); s.isNotEmpty()) a->setProperty ("state", text (s));
    if (info.playing && cfg.timestamps != "hidden")
    {
        auto* ts = new juce::DynamicObject();
        const auto start = nowMs - (juce::int64) std::llround (juce::jmax (0.0, info.position) * 1000.0);
        ts->setProperty ("start", start);
        // remaining: start and end, so Discord also draws its music progress bar; elapsed: start only
        if (cfg.timestamps == "remaining" && info.duration > 0.0) ts->setProperty ("end", start + (juce::int64) std::llround (info.duration * 1000.0));
        a->setProperty ("timestamps", juce::var (ts));
    }
    auto* assets = new juce::DynamicObject();
    assets->setProperty ("large_image", coverUrl.isNotEmpty() ? coverUrl : juce::String ("aura"));
    assets->setProperty ("large_text", text (cfg.showAlbum && info.album.isNotEmpty() ? info.album.substring (0, 128) : juce::String ("Aura")));
    assets->setProperty ("small_image", info.playing ? "play" : "pause");
    assets->setProperty ("small_text", info.playing ? text (info.format.isNotEmpty() ? info.format : juce::String ("Aura")) : juce::String ("En pause"_t));
    a->setProperty ("assets", juce::var (assets));
    a->setProperty ("instance", false);
    return juce::var (a);
}

//==============================================================================
CoverFinder::CoverFinder (juce::File cacheFile) : file (std::move (cacheFile)) {}

juce::String CoverFinder::coverArtArchiveUrl (const juce::String& mbid)
{
    return "https://coverartarchive.org/release/" + mbid.trim() + "/front-500";
}

void CoverFinder::load()
{
    loaded = true;
    if (const auto v = juce::JSON::parse (file); auto* o = v.getDynamicObject())
        for (auto& p : o->getProperties())
            cache[p.name.toString()] = { p.value.getProperty ("url", {}).toString(), (juce::int64) p.value.getProperty ("t", 0) };
}

void CoverFinder::save() const
{
    if (file == juce::File()) return;
    auto* o = new juce::DynamicObject();
    for (auto& [k, e] : cache)
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("url", e.url);
        entry->setProperty ("t", e.when);
        o->setProperty (k, juce::var (entry));
    }
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (o), true));
}

juce::String CoverFinder::find (const juce::String& artist, const juce::String& album, const juce::String& mbid, juce::int64 nowMs)
{
    if (mbid.trim().length() >= 32) return coverArtArchiveUrl (mbid);     // the file says which release: no lookup at all
    if (album.trim().isEmpty()) return {};
    if (! loaded) load();
    const auto key = artist.trim().toLowerCase() + "|" + album.trim().toLowerCase();
    constexpr juce::int64 week = 7LL * 24 * 3600 * 1000;
    if (const auto it = cache.find (key); it != cache.end() && (it->second.url.isNotEmpty() || nowMs - it->second.when < week))
        return it->second.url;
    ++requests;
    const auto r = transport ("GET", doctor::itunesSearchUrl (artist, album), {}, {});
    if (r.status == 0 || r.status >= 500) return {};              // offline / server trouble: not remembered, tried on the next track
    cache[key] = { r.ok() ? doctor::itunesArtworkFromJson (r.body) : juce::String(), nowMs };
    while (cache.size() > 2000)
    {
        auto oldest = cache.begin();
        for (auto it = cache.begin(); it != cache.end(); ++it) if (it->second.when < oldest->second.when) oldest = it;
        cache.erase (oldest);
    }
    save();
    return cache[key].url;
}

//==============================================================================
void DiscordClient::disconnect()
{
    ipc.close();
    ready = false;
    sentSomething = false;
    lastKey.clear();
}

juce::String DiscordClient::statusText() const
{
    switch (status.load())
    {
        case 1:  return "Discord n'est pas lancé (nouvel essai toutes les 15 s)"_t;
        case 2:  return "Connexion à Discord…"_t;
        case 3:  return "Connecté à Discord"_t;
        case 4:  return "Identifiant d'application refusé par Discord (Client ID)"_t;
        default: return "Désactivé"_t;
    }
}

juce::String DiscordClient::coverFor (const DiscordConfig& cfg, const PresenceInfo& info, juce::int64 nowMs)
{
    if (! cfg.onlineCovers || ! info.hasTrack) return {};
    const auto key = info.artist + "|" + info.album + "|" + info.localFile;
    if (key == coverKey) return coverUrl;
    coverKey = key;
    juce::String mbid;
    if (const juce::File f (juce::File::isAbsolutePath (info.localFile) ? info.localFile : juce::String()); f.existsAsFile())
    {
        TagData tags;
        if (readTags (f, tags))
            for (auto& k : tags.fields.getAllKeys())
                if (const auto lk = k.toLowerCase(); lk == "musicbrainz_albumid" || lk == "musicbrainz album id") mbid = tags.fields[k];
    }
    coverUrl = covers.find (info.artist, info.album, mbid, nowMs);
    return coverUrl;
}

void DiscordClient::send (const juce::var& activity, juce::int64 nowMs)
{
    auto* args = new juce::DynamicObject();
    args->setProperty ("pid", DiscordIpc::processId());
    args->setProperty ("activity", activity);
    auto* msg = new juce::DynamicObject();
    msg->setProperty ("cmd", "SET_ACTIVITY");
    msg->setProperty ("args", juce::var (args));
    msg->setProperty ("nonce", "aura-" + juce::String (++nonce));
    if (ipc.send (DiscordIpc::Frame, juce::JSON::toString (juce::var (msg), true).toStdString())) { lastSend = nowMs; sentSomething = true; }
    else disconnect();
}

void DiscordClient::tick (const DiscordConfig& cfg, const PresenceInfo& info, juce::int64 nowMs)
{
    if (! cfg.enabled || cfg.clientId.isEmpty()) { if (ipc.isConnected()) disconnect(); status = 0; return; }
    if (ipc.isConnected() && cfg.clientId != connectedId) disconnect();
    if (rejected == cfg.clientId && nowMs - lastAttempt < 300000) { status = 4; return; }   // a refused Client ID: not every 15 s

    if (! ipc.isConnected())
    {
        status = 1;
        if (nowMs - lastAttempt < reconnectMs) return;
        lastAttempt = nowMs;
        if (! ipc.connect (paths)) return;
        connectedId = cfg.clientId;
        ready = false;
        handshakeAt = nowMs;
        status = 2;
        auto* hs = new juce::DynamicObject();
        hs->setProperty ("v", 1);
        hs->setProperty ("client_id", cfg.clientId);
        if (! ipc.send (DiscordIpc::Handshake, juce::JSON::toString (juce::var (hs), true).toStdString())) { disconnect(); return; }
        if (! everConnected) audioLog (juce::String::fromUTF8 ("Discord : connecté au client local"));
        everConnected = true;
    }

    for (int i = 0; i < 16; ++i)
    {
        int op = 0;
        std::string json;
        const int r = ipc.read (op, json, 0);
        if (r < 0) { disconnect(); status = 1; return; }
        if (r == 0) break;
        const auto msg = juce::JSON::parse (juce::String::fromUTF8 (json.c_str(), (int) json.size()));
        if (op == DiscordIpc::Ping) ipc.send (DiscordIpc::Pong, json);
        else if (op == DiscordIpc::Close)
        {
            // before READY: Discord refused this Client ID (code 4000)
            if (! ready) { rejected = cfg.clientId; audioLog (juce::String::fromUTF8 ("Discord : identifiant d'application refusé (") + msg.getProperty ("message", {}).toString() + ")"); }
            disconnect();
            status = ready ? 1 : 4;
            return;
        }
        else if (op == DiscordIpc::Frame && msg.getProperty ("evt", {}).toString() == "READY") { ready = true; status = 3; }
    }

    if (! ready)
    {
        if (nowMs - handshakeAt > 10000) { disconnect(); status = 1; }      // no answer: try again later
        return;
    }

    const auto activity = buildPresenceActivity (cfg, info, coverFor (cfg, info, nowMs), nowMs);
    juce::int64 start = 0, end = 0;
    juce::String key = "none";
    if (activity.isObject())
    {
        const auto ts = activity.getProperty ("timestamps", {});
        start = (juce::int64) ts.getProperty ("start", 0);
        end = (juce::int64) ts.getProperty ("end", 0);
        auto copy = activity.clone();
        copy.getDynamicObject()->removeProperty ("timestamps");
        key = juce::JSON::toString (copy, true) + (ts.isObject() ? "|t" + juce::String (ts.hasProperty ("end") ? "e" : "s") : juce::String());
    }
    // a new text / state, or a seek (the timestamps move by more than 2 s)
    const bool changed = key != lastKey || std::abs (start - lastStart) > 2000 || std::abs (end - lastEnd) > 2000;
    if ((changed || ! sentSomething) && nowMs - lastSend >= minSendMs)
    {
        send (activity, nowMs);
        lastKey = key;
        lastStart = start;
        lastEnd = end;
    }
}

} // namespace nx
