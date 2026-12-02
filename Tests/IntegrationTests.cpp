// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Integrations, Discord Rich Presence: the activity built from what plays, the local IPC against a fake Discord
// (Unix socket / named pipe), seeks, pause, stop, pings, reconnection, a silent Discord, and the artwork lookup with a
// fake HTTP transport. No Discord and no Internet needed.
#include "TestFramework.h"
#include "../Source/Integrations/Integrations.h"
#include "../Source/Library/Library.h"
#include "../Source/Providers/MediaProvider.h"
#include "../Source/Core/Diagnostics.h"

using namespace nxtest;
using namespace nx;

NX_TEST_SECTION (131, "Intégrations : Discord Rich Presence (IPC local, activité Listening, pochettes)")
{
    auto ck = [&] (bool ok, const juce::String& name, const juce::String& extra = {}) { t.check (ok, name + (extra.isNotEmpty() ? " " + extra.substring (0, 400) : juce::String())); };
    auto ckc = [&] (bool ok, const char* name, const juce::String& extra = {}) { ck (ok, "Discord : " + juce::String::fromUTF8 (name), extra); };
    auto waitFor = [] (auto f, int ms) { for (int i = 0; i < ms / 10; ++i) { if (f()) return true; juce::Thread::sleep (10); } return (bool) f(); };

    // format of the {format} variable
    {
        TrackInfo flac; flac.codec = "FLAC"; flac.bitsPerSample = 24; flac.sampleRate = 192000.0; flac.channels = 2;
        TrackInfo dsd; dsd.codec = "DSF"; dsd.isDsd = true; dsd.sampleRate = 11289600.0; dsd.bitsPerSample = 1; dsd.channels = 2;
        TrackInfo mp3; mp3.codec = "MP3"; mp3.lossy = true; mp3.sampleRate = 44100.0; mp3.bitsPerSample = 16;
        ck (presenceFormat (flac) == "FLAC 24/192" && presenceFormat (dsd) == "DSD256" && presenceFormat (mp3) == "MP3",
            "Discord : variable {format} (FLAC 24/192, DSD256, MP3)"_t, presenceFormat (flac) + " | " + presenceFormat (dsd) + " | " + presenceFormat (mp3));
        PresenceInfo i; i.title = "T"; i.artist = "A"; i.album = "Al"; i.format = "DSD256"; i.dac = "KA17";
        ck (expandPresenceTemplate (juce::String::fromUTF8 ("{title} · {artist}  ({format} sur {dac})"), i) == juce::String::fromUTF8 ("T · A (DSD256 sur KA17)")
                && expandPresenceTemplate (juce::String::repeatedString ("x", 300), i).length() == 128,
            "Discord : variables des modèles remplacées, 128 caractères au plus"_t);
        DiscordConfig c; c.timestamps = "elapsed";
        PresenceInfo p; p.hasTrack = true; p.playing = true; p.title = "T"; p.duration = 100; p.position = 5;
        const auto a = buildPresenceActivity (c, p, {}, 50000);
        c.timestamps = "hidden";
        const auto h = buildPresenceActivity (c, p, "https://x/y.jpg", 50000);
        ck (! a["timestamps"].hasProperty ("end") && (juce::int64) a["timestamps"]["start"] == 45000 && a["details"].toString() == "T "
                && ! h.hasProperty ("timestamps") && h["assets"]["large_image"].toString() == "https://x/y.jpg" && buildPresenceActivity (c, PresenceInfo(), {}, 0).isVoid(),
            "Discord : temps écoulé = début seul, masqué = aucun horodatage, pochette en ligne, rien quand rien ne joue"_t);
    }

   #if JUCE_WINDOWS
    const std::string path = "\\\\?\\pipe\\aura-test-dipc-" + std::to_string (DiscordIpc::processId());
   #else
    const std::string path = "/tmp/aura-dipc-" + std::to_string (DiscordIpc::processId());
   #endif
    auto tmp = t.tempDir.getChildFile ("discord-covers.json");
    DiscordConfig cfg; cfg.enabled = true; cfg.clientId = "123456";
    PresenceInfo info; info.hasTrack = true; info.playing = true; info.title = "So What"; info.artist = "Miles Davis"; info.album = "Kind of Blue"; info.format = "FLAC 24/192"; info.dac = "KA17"; info.duration = 200; info.position = 10;
    // activity unit
    {
        auto a = buildPresenceActivity (cfg, info, {}, 1000000);
        auto ts = a.getProperty ("timestamps", {});
        ckc ((int) a.getProperty ("type", 0) == 2 && a.getProperty ("details", {}).toString() == "So What" && (juce::int64) ts.getProperty ("start", 0) == 990000 && (juce::int64) ts.getProperty ("end", 0) == 1190000, "activité : temps restant = début et fin", juce::JSON::toString (a, true));
    }
    LocalIpcServer server (path);
    Integrations in (t.tempDir);
    in.discord.paths = { path };
    in.discord.reconnectMs = 100; in.discord.minSendMs = 0; in.tickMs = 20;
    in.start();
    in.update (cfg, info);
    juce::Thread::sleep (300);
    ckc (server.connections() == 0 && ! in.discord.isConnected(), "Discord pas lancé : aucune connexion");
    server.start();
    auto activities = [&] { std::vector<juce::var> v; for (auto& f : server.frames()) if (f.first == 1) v.push_back (juce::JSON::parse (juce::String (f.second))); return v; };
    ckc (waitFor ([&] { return ! activities().empty(); }, 2000), "Discord lancé après Aura : connexion et activité");
    auto fr = server.frames();
    ckc (! fr.empty() && fr[0].first == 0 && juce::JSON::parse (juce::String (fr[0].second)).getProperty ("client_id", {}).toString() == "123456", "poignée de main avec le Client ID", fr.empty() ? "" : juce::String (fr[0].second));
    auto last = activities().back();
    ckc (last.getProperty ("cmd", {}).toString() == "SET_ACTIVITY" && (int) last["args"]["activity"]["type"] == 2, "SET_ACTIVITY de type 2 (Listening)", juce::JSON::toString (last, true));
    // seek
    server.clearFrames();
    info.position = 100; in.update (cfg, info);
    ckc (waitFor ([&] { return ! activities().empty(); }, 1000), "seek : activité renvoyée");
    if (! activities().empty()) { auto s = (juce::int64) activities().back()["args"]["activity"]["timestamps"]["start"]; ckc (std::abs (juce::Time::currentTimeMillis() - 100000 - s) < 1500, "seek : début recalé sur la nouvelle position"); }
    // no resend without change
    server.clearFrames(); juce::Thread::sleep (300);
    ckc (activities().empty(), "aucun renvoi sans changement");
    // pause
    info.playing = false; in.update (cfg, info);
    ckc (waitFor ([&] { return ! activities().empty(); }, 1000), "pause : activité renvoyée");
    if (! activities().empty()) { auto a = activities().back()["args"]["activity"]; ckc (! a.hasProperty ("timestamps") && a["assets"]["small_image"].toString() == "pause", "pause : horodatage retiré, icône pause", juce::JSON::toString (a, true)); }
    // stop
    server.clearFrames(); info.hasTrack = false; in.update (cfg, info);
    ckc (waitFor ([&] { return ! activities().empty(); }, 1000), "arrêt : activité renvoyée");
    if (! activities().empty()) ckc (activities().back()["args"]["activity"].isVoid(), "arrêt : activité effacée (null)", juce::String (server.frames().back().second));
    // ping
    server.clearFrames(); server.sendToClient (3, "{\"x\":7}");
    ckc (waitFor ([&] { for (auto& f : server.frames()) if (f.first == 4 && f.second == "{\"x\":7}") return true; return false; }, 1000), "ping de Discord : pong");
    // disable
    cfg.enabled = false; in.update (cfg, info);
    ckc (waitFor ([&] { return ! in.discord.isConnected(); }, 1000), "désactivé : connexion fermée");
    // drop and reconnect
    cfg.enabled = true; info.hasTrack = true; info.playing = true; in.update (cfg, info);
    ckc (waitFor ([&] { return in.discord.isReady(); }, 1000), "réactivé : reconnecté");
    const int c0 = server.connections(); server.dropClient();
    ckc (waitFor ([&] { return server.connections() > c0 && in.discord.isReady(); }, 2000), "Discord quitte puis revient : reconnexion");
    auto t0 = juce::Time::getMillisecondCounterHiRes(); bool stopped = in.shutdown (2000);
    const double stopMs = juce::Time::getMillisecondCounterHiRes() - t0;
    ckc (stopped && stopMs < 1000.0, "arrêt du fil d'intégrations immédiat", juce::String (stopMs, 1) + " ms");
    server.stop();
    // unresponsive server
    {
        LocalIpcServer mute (path, false); mute.start();
        Integrations i2 (t.tempDir);
        i2.discord.paths = { path }; i2.discord.reconnectMs = 100; i2.discord.minSendMs = 0; i2.tickMs = 20;
        i2.start();
        double worst = 0;
        for (int k = 0; k < 50; ++k) { info.position = k; auto a = juce::Time::getMillisecondCounterHiRes(); i2.update (cfg, info); worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - a); juce::Thread::sleep (10); }
        auto b = juce::Time::getMillisecondCounterHiRes(); bool ok = i2.shutdown (2000);
        ckc (worst < 20 && ok && mute.connections() >= 1, "Discord muet : interface jamais bloquée, arrêt borné", juce::String (worst) + " ms, stop " + juce::String (juce::Time::getMillisecondCounterHiRes() - b));
    }
    // covers
    {
        CoverFinder cf (tmp);
        int calls = 0;
        cf.transport = [&] (const juce::String&, const juce::URL& u, const juce::StringPairArray&, const juce::String&) { ++calls; HttpResponse r; r.status = 200; r.body = R"({"results":[{"artworkUrl100":"https://is1.mzstatic.com/a/100x100bb.jpg"}]})"; juce::ignoreUnused (u); return r; };
        auto u1 = cf.find ("Miles Davis", "Kind of Blue", {}, 1000);
        auto u2 = cf.find ("miles davis", "Kind Of Blue", {}, 2000);
        auto u3 = cf.find ("X", "Y", "3a6b2a24-1d8c-4b27-9a5d-4f0e0a1e2b3c", 3000);
        ckc (u1 == "https://is1.mzstatic.com/a/1200x1200bb.jpg" && u2 == u1 && calls == 1 && u3.startsWith ("https://coverartarchive.org/release/3a6b"), "pochettes : iTunes, cache, Cover Art Archive par identifiant MusicBrainz", u1 + " " + juce::String (calls));
        CoverFinder cf2 (tmp); cf2.transport = cf.transport;
        cf2.find ("Miles Davis", "Kind of Blue", {}, 4000);
        ckc (calls == 1, "pochettes : cache sur disque");
        cf2.transport = [&] (const juce::String&, const juce::URL&, const juce::StringPairArray&, const juce::String&) { ++calls; return HttpResponse(); };
        ckc (cf2.find ("A", "B", {}, 5000).isEmpty() && calls == 2 && cf2.find ("A", "B", {}, 5000).isEmpty() && calls == 3, "pochettes : hors ligne, pas mémorisé");
    }
}

//==============================================================================
NX_TEST_SECTION (132, "Intégrations : scrobbling (règles 50 % / 4 min, ListenBrainz, file hors ligne, jetons masqués)")
{
    auto ck = [&] (bool ok, const char* name, const juce::String& extra = {}) { t.check (ok, juce::String::fromUTF8 (name) + (extra.isNotEmpty() ? " " + extra.substring (0, 400) : juce::String())); };
    auto playing = [] (const juce::String& title, double duration)
    {
        PresenceInfo p;
        p.hasTrack = p.playing = true;
        p.title = title; p.artist = "Artiste"; p.album = "Album"; p.duration = duration;
        return p;
    };
    // runs the tracker for `seconds` in 0.5 s steps, the position following; returns the events
    auto run = [] (ScrobbleTracker& tr, PresenceInfo& p, juce::int64& now, double seconds, bool advance = true)
    {
        std::vector<ScrobbleTracker::Event> all;
        for (double s = 0; s < seconds - 1e-9; s += 0.5)
        {
            now += 500;
            if (advance && p.playing) p.position += 0.5;
            for (auto& e : tr.update (p, now)) all.push_back (e);
        }
        return all;
    };
    auto count = [] (const std::vector<ScrobbleTracker::Event>& ev, ScrobbleTracker::Event::Kind k) { int n = 0; for (auto& e : ev) if (e.kind == k) ++n; return n; };
    using K = ScrobbleTracker::Event;

    // 1. the rules
    {
        ScrobbleTracker tr;
        juce::int64 now = 1700000000000;
        auto p = playing ("A", 200.0);
        auto first = tr.update (p, now);
        const auto before = run (tr, p, now, 99.0);
        const auto at = run (tr, p, now, 1.0);
        const auto after = run (tr, p, now, 100.0);
        ck (count (first, K::NowPlaying) == 1 && count (before, K::Scrobble) == 0 && count (at, K::Scrobble) == 1 && count (after, K::Scrobble) == 0
                && ! at.empty() && at.back().track.timestamp == 1700000000,
            "scrobbling : Now Playing au début, scrobble à 50 % (100 s sur 200), une seule fois, horodaté au début de l'écoute");

        ScrobbleTracker tp;
        now = 0;
        auto q = playing ("B", 200.0);
        tp.update (q, now);
        auto e1 = run (tp, q, now, 60.0);
        q.playing = false;
        auto e2 = run (tp, q, now, 300.0);
        q.playing = true;
        auto e3 = run (tp, q, now, 39.0);
        auto e4 = run (tp, q, now, 1.5);           // + the 0.5 s step of the resume (the clock counts between two playing snapshots)
        ck (count (e1, K::Scrobble) + count (e2, K::Scrobble) + count (e3, K::Scrobble) == 0 && count (e4, K::Scrobble) == 1,
            "scrobbling : 5 min de pause ne comptent pas (scrobble à 100 s réellement écoutées)");

        ScrobbleTracker ts;
        now = 0;
        auto s = playing ("C", 200.0);
        ts.update (s, now);
        run (ts, s, now, 10.0);
        s.position = 150.0;                                   // seek forward
        auto es = run (ts, s, now, 5.0);
        s.position = 2.0;                                     // seek back to the start: still the same playback
        auto eb = run (ts, s, now, 5.0);
        ck (count (es, K::Scrobble) == 0 && count (eb, K::NowPlaying) == 0 && std::abs (ts.listenedSeconds() - 20.0) < 0.01,
            "scrobbling : les sauts (seek) n'ajoutent rien, revenir au début n'est pas une nouvelle écoute", juce::String (ts.listenedSeconds()));

        ScrobbleTracker tl;
        now = 0;
        auto l = playing ("D", 600.0);
        tl.update (l, now);
        auto el1 = run (tl, l, now, 239.5);
        auto el2 = run (tl, l, now, 0.5);
        ScrobbleTracker tsh;
        auto sh = playing ("E", 25.0);
        tsh.update (sh, now);
        auto esh = run (tsh, sh, now, 25.0);
        ck (count (el1, K::Scrobble) == 0 && count (el2, K::Scrobble) == 1 && count (esh, K::Scrobble) == 0,
            "scrobbling : 4 min suffisent pour un long morceau, un morceau de moins de 30 s n'est jamais scrobblé");

        ScrobbleTracker tre;
        now = 0;
        auto r = playing ("F", 40.0);
        tre.update (r, now);
        auto er1 = run (tre, r, now, 39.5);
        r.position = 0.0;                                     // repeat one: the track starts again
        auto er2 = run (tre, r, now, 20.5);
        auto ser = playing ("F", 40.0);
        ser.serial = 7;                                       // a track change from the engine (same track queued twice)
        auto er3 = tre.update (ser, now + 500);
        ck (count (er1, K::Scrobble) == 1 && count (er2, K::NowPlaying) == 1 && count (er2, K::Scrobble) == 1 && count (er3, K::NowPlaying) == 1,
            "scrobbling : répétition d'un morceau ou même morceau relancé = nouvelle écoute");
    }

    // 2. ListenBrainz: the requests (fake transport, no Internet)
    {
        ScrobbleTrack tk;
        tk.title = "So What"; tk.artist = "Miles Davis"; tk.album = "Kind of Blue"; tk.duration = 562.0; tk.trackNumber = 1; tk.timestamp = 1700000000;
        const auto single = juce::JSON::parse (ListenBrainzService::payload ("single", { tk }));
        const auto now = juce::JSON::parse (ListenBrainzService::payload ("playing_now", { tk }));
        const auto l = single["payload"][0];
        ck (single["listen_type"].toString() == "single" && (juce::int64) l["listened_at"] == 1700000000 && l["track_metadata"]["artist_name"].toString() == "Miles Davis"
                && l["track_metadata"]["release_name"].toString() == "Kind of Blue" && (juce::int64) l["track_metadata"]["additional_info"]["duration_ms"] == 562000
                && ! now["payload"][0].hasProperty ("listened_at") && now["listen_type"].toString() == "playing_now",
            "ListenBrainz : format submit-listens (single, playing_now sans horodatage)");

        int calls = 0;
        juce::String auth;
        auto http = [&] (int status, juce::String body) -> HttpTransport
        {
            return [&calls, &auth, status, body] (const juce::String&, const juce::URL& u, const juce::StringPairArray& h, const juce::String&)
            {
                ++calls;
                auth = h["Authorization"];
                HttpResponse r;
                r.status = status;
                r.body = u.toString (false).endsWith ("/validate-token") ? body : juce::String ("{}");
                return r;
            };
        };
        const auto ok = ListenBrainzService::validate ("tok-1234567890", http (200, R"({"valid": true, "user_name": "lenny"})"));
        const auto bad = ListenBrainzService::validate ("tok-1234567890", http (401, R"({"valid": false})"));
        const auto off = ListenBrainzService::validate ("tok-1234567890", http (0, {}));
        ck (ok.valid && ok.user == "lenny" && auth == "Token tok-1234567890" && ! bad.valid && bad.reachable && ! off.valid && ! off.reachable && calls == 3,
            "ListenBrainz : validation du jeton (valide, refusé, injoignable)");
    }

    // 3. offline queue, retries, restart, refused token, cap, zero request when off
    {
        const auto token = juce::String ("lb-SECRET-TOKEN-0123456789");
        secrets::registerSecret (token);
        const auto queueFile = t.tempDir.getChildFile ("scrobbles-pending.json");
        queueFile.deleteFile();
        struct Net { int status = 0; std::vector<juce::String> bodies; std::vector<juce::String> auths; };
        auto net = std::make_shared<Net>();
        auto transport = [net] (const juce::String&, const juce::URL&, const juce::StringPairArray& h, const juce::String& body)
        {
            net->bodies.push_back (body);
            net->auths.push_back (h["Authorization"]);
            HttpResponse r;
            r.status = net->status;
            return r;
        };
        ScrobbleConfig cfg;
        cfg.listenbrainz = { true, token, "lenny" };
        juce::int64 now = 1700000000000;
        auto feed = [&] (Scrobbler& s, PresenceInfo& p, double seconds)
        {
            for (double x = 0; x < seconds - 1e-9; x += 0.5) { now += 500; p.position += p.playing ? 0.5 : 0.0; s.tick (cfg, p, now); }
        };
        {
            Scrobbler sc (queueFile);
            sc.transport = transport;
            sc.retryMs = 1000;
            for (int k = 0; k < 3; ++k)          // three tracks listened offline
            {
                auto p = playing ("Hors ligne " + juce::String (k), 60.0);
                p.serial = k;
                feed (sc, p, 31.0);
            }
            const auto onDisk = queueFile.loadFileAsString();
            const int tried = (int) net->bodies.size();
            ck (sc.pendingCount ("listenbrainz") == 3 && queueFile.existsAsFile() && ! onDisk.contains (token) && onDisk.contains ("Hors ligne 2") && tried >= 4,
                "file hors ligne : 3 écoutes gardées sur disque (sans le jeton), réessais espacés", juce::String (sc.pendingCount ("listenbrainz")) + " / " + juce::String (tried));
        }
        // Aura restarts, the network is back: one "import" request with the 3 listens, then the file is gone
        net->status = 200;
        net->bodies.clear();
        {
            Scrobbler sc (queueFile);
            sc.transport = transport;
            PresenceInfo idle;
            sc.tick (cfg, idle, now += 500);
            const auto sent = net->bodies.empty() ? juce::var() : juce::JSON::parse (net->bodies.back());
            ck (sent["listen_type"].toString() == "import" && sent["payload"].size() == 3 && sc.pendingCount ("listenbrainz") == 0 && ! queueFile.existsAsFile()
                    && ! net->auths.empty() && net->auths.back() == "Token " + token,
                "file hors ligne : au redémarrage avec le réseau, les 3 écoutes partent en un envoi et la file est vidée");

            // a refused token: kept, nothing more sent until the token changes
            net->status = 401;
            auto p = playing ("Refus", 60.0);
            p.serial = 10;
            feed (sc, p, 31.0);
            const auto after401 = net->bodies.size();
            feed (sc, p, 10.0);
            const bool stopped = net->bodies.size() == after401 && sc.authLost ("listenbrainz") && sc.pendingCount ("listenbrainz") == 1;
            net->status = 200;
            cfg.listenbrainz.token = "lb-NEW-TOKEN-0123456789";
            secrets::registerSecret (cfg.listenbrainz.token);
            feed (sc, p, 1.0);
            ck (stopped && ! sc.authLost ("listenbrainz") && sc.pendingCount ("listenbrainz") == 0,
                "jeton refusé (401) : écoute gardée, plus de requête ; nouveau jeton : envoyée");

            // a listen the server refuses (400): dropped, not retried forever
            net->status = 400;
            auto d = playing ("Refusée", 60.0);
            d.serial = 11;
            feed (sc, d, 31.0);
            ck (sc.pendingCount ("listenbrainz") == 0, "écoute refusée par le service (400) : retirée de la file");
        }
        // cap and age
        {
            const auto f2 = t.tempDir.getChildFile ("cap.json");
            ScrobbleQueue q (f2);
            ScrobbleTrack tk;
            tk.title = "x";
            for (int i = 0; i < 1005; ++i) { tk.timestamp = 1700000000 + i; q.add ("listenbrainz", tk, 1700000000000LL + 2000000); }
            tk.timestamp = 1700000000 - 15 * 24 * 3600;
            q.add ("lastfm", tk, 1700000000000LL);
            tk.timestamp = 1700000000;
            q.add ("lastfm", tk, 1700000000000LL);
            ck (q.size ("listenbrainz") == 1000 && q.peek ("listenbrainz", 1)[0].timestamp == 1700000005 && q.size ("lastfm") == 1,
                "file hors ligne : 1000 écoutes au plus par service (les plus anciennes partent), plus de 14 jours retirées pour Last.fm / Libre.fm");
        }
        // switched off: not one request
        {
            net->bodies.clear();
            Scrobbler sc (t.tempDir.getChildFile ("off.json"));
            sc.transport = transport;
            ScrobbleConfig off;
            off.listenbrainz = { false, token, "lenny" };
            auto p = playing ("Off", 60.0);
            for (int i = 0; i < 200; ++i) { p.position += 0.5; sc.tick (off, p, now += 500); }
            ScrobbleConfig noToken;
            noToken.listenbrainz.enabled = true;
            for (int i = 0; i < 200; ++i) { p.position += 0.5; sc.tick (noToken, p, now += 500); }
            ck (net->bodies.empty(), "scrobbling désactivé ou sans jeton : aucune requête");
        }
    }

    // 4. tokens masked: audio.log, the diagnostic summary and the exported zip
    {
        const auto token = juce::String ("lb-LEAK-CHECK-TOKEN-987654321");
        CredentialStore store (t.tempDir.getChildFile ("accounts-test.json"));
        store.set ("listenbrainz", "token", token);               // registered as a secret on the way
        audioLog ("test : jeton " + token + " dans une ligne de journal");
        const auto log = audioLogFile().loadFileAsString();
        const auto zip = diagnostics::exportZip ("résumé avec " + token, t.tempDir.getChildFile ("zip"));
        bool zipClean = zip.existsAsFile();
        juce::ZipFile z (zip);
        for (int i = 0; zipClean && i < z.getNumEntries(); ++i)
            if (std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (i)); in != nullptr) zipClean = ! in->readEntireStreamAsString().contains (token);
        ck (! log.contains (token) && log.contains (secrets::mask (token)) && zipClean && z.getNumEntries() >= 2 && secrets::redact ("x " + token).endsWith ("4321"),
            "jetons masqués dans audio.log, le résumé et le zip de diagnostic (••••4321)");
    }
}

//==============================================================================
NX_TEST_SECTION (133, "Intégrations : Last.fm et Libre.fm (signature, connexion par le navigateur, envois par lots)")
{
    auto ck = [&] (bool ok, const char* name, const juce::String& extra = {}) { t.check (ok, juce::String::fromUTF8 (name) + (extra.isNotEmpty() ? " " + extra.substring (0, 400) : juce::String())); };
    using AS = AudioScrobblerService;

    // the documented signature: md5 ("api_key" xxxxxxxxxx "method" auth.getSession "token" yyyyyy + secret)
    {
        juce::StringPairArray p;
        p.set ("token", "yyyyyy");
        p.set ("method", "auth.getSession");
        p.set ("api_key", "xxxxxxxxxx");
        p.set ("format", "json");
        ck (AS::signature (p, "ilovecher") == "b87d61da3cda91a8b6746c4aef55d6f8", "Last.fm : signature api_sig (paramètres triés, format exclu, secret à la fin)");
    }
    // answers -> results
    {
        auto r = [] (int status, const char* body) { HttpResponse h; h.status = status; h.body = body; return AS::resultOf (h).kind; };
        ck (r (200, R"(<lfm status="ok"><scrobbles accepted="1"/></lfm>)") == ScrobbleResult::Ok
                && r (403, R"(<lfm status="failed"><error code="9">Invalid session key</error></lfm>)") == ScrobbleResult::AuthLost
                && r (200, R"(<lfm status="failed"><error code="11">Service Offline</error></lfm>)") == ScrobbleResult::Retry
                && r (200, R"(<lfm status="failed"><error code="29">Rate limit</error></lfm>)") == ScrobbleResult::Retry
                && r (400, R"(<lfm status="failed"><error code="6">Invalid parameters</error></lfm>)") == ScrobbleResult::Drop
                && r (0, "") == ScrobbleResult::Retry && r (503, "") == ScrobbleResult::Retry,
            "Last.fm : réponses (ok ; session invalide = reconnexion ; 11 / 29 / hors ligne / 503 = réessai ; 6 = abandon)");
    }
    // the requests: signed POST, endpoints, batches of 50 at most
    {
        struct Seen { juce::String url, body; };
        auto seen = std::make_shared<std::vector<Seen>>();
        HttpTransport http = [seen] (const juce::String&, const juce::URL& u, const juce::StringPairArray&, const juce::String& body)
        {
            seen->push_back ({ u.toString (false), body });
            HttpResponse r;
            r.status = 200;
            r.body = R"(<lfm status="ok"><scrobbles/></lfm>)";
            return r;
        };
        auto form = [] (const juce::String& body)
        {
            juce::StringPairArray p;
            for (auto& kv : juce::StringArray::fromTokens (body, "&", {}))
                p.set (juce::URL::removeEscapeChars (kv.upToFirstOccurrenceOf ("=", false, false)), juce::URL::removeEscapeChars (kv.fromFirstOccurrenceOf ("=", false, false).replace ("+", " ")));
            return p;
        };
        AS lastfm (AS::lastfm(), "KEY0123456789", "SECRET0123456789", "SESSION0123456789", http);
        ScrobbleTrack tk;
        tk.title = "Blue in Green"; tk.artist = "Miles Davis"; tk.album = "Kind of Blue"; tk.duration = 337.4; tk.timestamp = 1700000000; tk.trackNumber = 3;
        const auto ok = lastfm.scrobble ({ tk }).kind == ScrobbleResult::Ok;
        auto p = form (seen->back().body);
        const auto sig = p["api_sig"];
        p.remove ("api_sig");
        ck (ok && seen->back().url == "https://ws.audioscrobbler.com/2.0/" && p["method"] == "track.scrobble" && p["artist[0]"] == "Miles Davis"
                && p["track[0]"] == "Blue in Green" && p["timestamp[0]"] == "1700000000" && p["duration[0]"] == "337" && p["sk"] == "SESSION0123456789"
                && sig == AS::signature (p, "SECRET0123456789"),
            "Last.fm : track.scrobble signé (artist[0], track[0], timestamp[0], sk, api_sig)", seen->back().body);
        lastfm.nowPlaying (tk);
        AS libre (AS::librefm(), "KEY", "SECRET", "SK", http);
        libre.nowPlaying (tk);
        ck (form (seen->at (1).body)["method"] == "track.updateNowPlaying" && seen->back().url == "https://libre.fm/2.0/",
            "Last.fm / Libre.fm : En cours d'écoute (track.updateNowPlaying), chacun vers son adresse");

        // 120 listens waiting: sent 50 + 50 + 20
        const auto f = t.tempDir.getChildFile ("lastfm-queue.json");
        {
            ScrobbleQueue q (f);
            for (int i = 0; i < 120; ++i) { tk.timestamp = 1700000000 + i; q.add ("lastfm", tk, 1700000000000LL + 200000); }
            q.save();
        }
        seen->clear();
        Scrobbler sc (f);
        sc.transport = http;
        ScrobbleConfig cfg;
        cfg.lastfm = { true, "SESSION0123456789", "user", "KEY0123456789", "SECRET0123456789" };
        PresenceInfo idle;
        for (int i = 0; i < 5; ++i) sc.tick (cfg, idle, 1700000000000LL + 300000 + i * 500);
        std::vector<int> sizes;
        for (auto& s : *seen) { int n = 0; while (form (s.body).containsKey ("artist[" + juce::String (n) + "]")) ++n; sizes.push_back (n); }
        ck (sizes == std::vector<int> { 50, 50, 20 } && sc.pendingCount ("lastfm") == 0, "Last.fm : file d'attente envoyée par lots de 50 au plus (50 + 50 + 20)");
    }
    // sign-in: token, approval page, session (pending until the user approves)
    {
        auto calls = std::make_shared<int> (0);
        HttpTransport http = [calls] (const juce::String&, const juce::URL& u, const juce::StringPairArray&, const juce::String&)
        {
            HttpResponse r;
            r.status = 200;
            const auto method = u.getParameterValues()[u.getParameterNames().indexOf ("method")];
            if (method == "auth.getToken") r.body = R"(<lfm status="ok"><token>TOKEN42</token></lfm>)";
            else if (++*calls < 3) r.body = R"(<lfm status="failed"><error code="14">Unauthorized Token</error></lfm>)";
            else r.body = R"(<lfm status="ok"><session><name>aura-user</name><key>SK-0123456789abcdef</key><subscriber>0</subscriber></session></lfm>)";
            return r;
        };
        const auto tok = AS::getToken (AS::lastfm(), "K", "S", http);
        const auto url = AS::authorizeUrl (AS::lastfm(), "K", tok).toString (true);
        const auto s1 = AS::getSession (AS::lastfm(), "K", "S", tok, http);
        AS::getSession (AS::lastfm(), "K", "S", tok, http);
        const auto s3 = AS::getSession (AS::lastfm(), "K", "S", tok, http);
        ck (tok == "TOKEN42" && url.startsWith ("https://www.last.fm/api/auth/") && url.contains ("token=TOKEN42") && url.contains ("api_key=K")
                && ! s1.ok && s1.pending && s3.ok && s3.user == "aura-user" && s3.key == "SK-0123456789abcdef",
            "Last.fm : connexion par le navigateur (jeton, page d'autorisation, session en attente puis accordée)", url);
    }
}
