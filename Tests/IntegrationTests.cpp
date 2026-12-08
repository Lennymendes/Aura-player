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
NX_TEST_SECTION (132, "Intégrations : jetons masqués (audio.log, résumé et zip de diagnostic)")
{
    // every token Aura holds (streaming services, Discord artwork...) is masked in audio.log, the summary and the zip
    const auto token = juce::String ("svc-LEAK-CHECK-TOKEN-987654321");
    CredentialStore store (t.tempDir.getChildFile ("accounts-test.json"));
    store.set ("tidal", "refresh_token", token);               // registered as a secret on the way
    audioLog ("test : jeton " + token + " dans une ligne de journal");
    const auto log = audioLogFile().loadFileAsString();
    const auto zip = diagnostics::exportZip ("résumé avec " + token, t.tempDir.getChildFile ("zip"));
    bool zipClean = zip.existsAsFile();
    juce::ZipFile z (zip);
    for (int i = 0; zipClean && i < z.getNumEntries(); ++i)
        if (std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (i)); in != nullptr) zipClean = ! in->readEntireStreamAsString().contains (token);
    t.check (! log.contains (token) && log.contains (secrets::mask (token)) && zipClean && z.getNumEntries() >= 2 && secrets::redact ("x " + token).endsWith ("4321"),
             juce::String::fromUTF8 ("jetons masqués dans audio.log, le résumé et le zip de diagnostic (••••4321)"));
}
