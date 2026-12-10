// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// LRCLIB against a local HTTP server: exact match with the duration, the search fallback (same artist, +/-2 s only),
// 404 / server error / offline / timeout, the cache (found kept, "not found" kept 7 days, errors not kept), Aura's
// User-Agent, no audio file ever written, and where an .lrc cannot be written (virtual and remote tracks).
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "FakeHttp.h"
#include "../Source/Library/LyricsOnline.h"

NX_TEST_SECTION (148, "Paroles en ligne LRCLIB : serveur local, repli recherche, 404 / hors ligne / délai, cache, aucune écriture audio")
{
    using nx::lrclib::Status;
    auto json = [] (const juce::var& v) { return juce::JSON::toString (v, true); };
    auto lyricsObj = [] (const char* artist, double duration, const char* synced, bool instrumental = false)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("artistName", artist);
        o->setProperty ("duration", duration);
        o->setProperty ("instrumental", instrumental);
        o->setProperty ("syncedLyrics", synced != nullptr ? juce::var (juce::String (synced)) : juce::var());
        o->setProperty ("plainLyrics", synced != nullptr ? juce::var ("plain") : juce::var());
        return juce::var (o);
    };

    nxtest::FakeHttpServer server ([&] (const juce::String& path, const juce::StringPairArray& q) -> nxtest::FakeHttpServer::Response
    {
        const auto title = q["track_name"];
        if (path == "/api/get")
        {
            if (title == "Night Drive" && q["artist_name"] == "Zeyn" && q["album_name"] == "Neon Roads" && q["duration"] == "215")
                return { 200, json (lyricsObj ("Zeyn", 215, "[00:01.00]<00:01.00>Les <00:01.40>phares\n[00:03.00]Fin")) };
            if (title == "Interlude") return { 200, json (lyricsObj ("Zeyn", 90, nullptr, true)) };
            if (title == "Broken") return { 500, "{}" };
            if (title == "Slow") return { 200, "{}", 10000 };   // far past the client's timeout (WinINet takes ~4 s for 1 s)
            return { 404, "{\"code\":404}" };
        }
        if (path == "/api/search")
        {
            juce::Array<juce::var> list;
            if (title == "Only Search")
            {
                list.add (lyricsObj ("Someone Else", 180, "[00:01.00]Wrong artist"));     // a namesake: refused
                list.add (lyricsObj ("Zeyn", 300, "[00:01.00]Wrong length"));             // 2 min longer: refused
                list.add (lyricsObj ("Zeyn", 181.5, "[00:01.00]Right one"));              // 1,5 s off: taken
            }
            return { 200, json (list) };
        }
        return { 404, "{}" };
    });

    nx::Library lib;
    juce::String err;
    lib.openInMemory (t.tempDir.getChildFile ("lrclib148art"), err);
    const auto base = server.base();

    // 1. exact match (title, artist, album, duration), Enhanced LRC kept, Aura's User-Agent
    {
        const auto r = nx::lrclib::fetch ({ "Night Drive", "Zeyn", "Neon Roads", 214.6 }, lib, base, 3000);
        const auto reqs = server.requests();
        const bool ua = ! reqs.empty() && reqs[0].userAgent.startsWith ("Aura Player/") && reqs[0].userAgent.endsWith ("(NextDSP)");
        t.check (r.status == Status::Found && r.lyrics.synced && r.lyrics.lines.size() == 2 && r.lyrics.lines[0].words.size() == 2
                     && r.lyrics.source == "LRCLIB" && ua && reqs.size() == 1,
                 "correspondance exacte /api/get (durée arrondie 215 s), mots horodatés gardés, User-Agent « "_t
                     + (reqs.empty() ? juce::String() : reqs[0].userAgent) + " »");
        const int before = server.count();
        const auto again = nx::lrclib::fetch ({ "Night Drive", "Zeyn", "Neon Roads", 215.2 }, lib, base, 3000);
        t.check (again.status == Status::Found && again.fromCache && server.count() == before,
                 "deuxième demande : servie par le cache, aucune requête réseau"_t);
    }

    // 2. no exact match: the search, filtered on the artist and the duration
    {
        const auto r = nx::lrclib::fetch ({ "Only Search", "Zeyn", "Live", 180.0 }, lib, base, 3000);
        t.check (r.status == Status::Found && r.lyrics.lines.size() == 1 && r.lyrics.lines[0].text == "Right one",
                 "repli /api/search : homonyme et durée différente écartés, bon artiste à ±2 s retenu"_t);
    }

    // 3. instrumental, not found (kept 7 days, no new request), server error (not kept)
    {
        const auto inst = nx::lrclib::fetch ({ "Interlude", "Zeyn", "Neon Roads", 90 }, lib, base, 3000);
        const auto none = nx::lrclib::fetch ({ "Nowhere", "Zeyn", "", 100 }, lib, base, 3000);
        const int afterNone = server.count();
        const auto noneAgain = nx::lrclib::fetch ({ "Nowhere", "Zeyn", "", 100 }, lib, base, 3000);
        const bool negativeCached = noneAgain.status == Status::NotFound && noneAgain.fromCache && server.count() == afterNone;
        // a "not found" older than 7 days is asked again
        auto old = lib.getLyricsCache (nx::lrclib::cacheKey ({ "Nowhere", "Zeyn", "", 100 }));
        old->fetchedMs -= nx::lrclib::notFoundRetryMs + 1000;
        lib.putLyricsCache (nx::lrclib::cacheKey ({ "Nowhere", "Zeyn", "", 100 }), *old);
        const bool expired = ! nx::lrclib::cached ({ "Nowhere", "Zeyn", "", 100 }, lib).has_value();
        const auto broken = nx::lrclib::fetch ({ "Broken", "Zeyn", "", 100 }, lib, base, 3000);
        const int afterBroken = server.count();
        nx::lrclib::fetch ({ "Broken", "Zeyn", "", 100 }, lib, base, 3000);
        t.check (inst.status == Status::Instrumental && none.status == Status::NotFound && negativeCached && expired
                     && broken.status == Status::Offline && server.count() > afterBroken,
                 "instrumental, 404 mis en cache 7 jours (sans nouvelle requête), erreur serveur jamais mise en cache"_t);
    }

    // 4. a server that hangs (timeout) and no server at all (offline): quick, nothing kept
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto slow = nx::lrclib::fetch ({ "Slow", "Zeyn", "", 100 }, lib, base, 1000);
        const double slowS = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        const auto offline = nx::lrclib::fetch ({ "Night Drive", "Zeyn", "Other", 215 }, lib, "http://127.0.0.1:9/api", 1000);
        const double offS = (juce::Time::getMillisecondCounterHiRes() - t1) / 1000.0;
        t.check (slow.status == Status::Offline && slowS < 7.0 && offline.status == Status::Offline && offS < 5.0
                     && ! nx::lrclib::cached ({ "Slow", "Zeyn", "", 100 }, lib).has_value(),
                 "serveur muet : délai dépassé ("_t + juce::String (slowS, 1) + " s), hors ligne (" + juce::String (offS, 1)
                     + " s), rien mis en cache");
    }

    // 5. the audio files are never written; where an .lrc cannot go
    {
        auto dir = t.tempDir.getChildFile ("lrclib148");
        dir.createDirectory();
        const auto pcm = nxtest::sinePcm (4410, 2, 16, 44100.0, 440.0, 0.3);
        auto f = dir.getChildFile ("01 Night Drive.wav");
        nxtest::writeWav (f, &pcm, nullptr, 2, 44100, 16, 16, false);
        juce::MemoryBlock before;
        f.loadFileAsData (before);
        const auto mtime = f.getLastModificationTime();
        nx::TrackInfo track;
        track.source = "local";
        track.externalId = f.getFullPathName();
        track.title = "Night Drive"; track.artist = "Zeyn"; track.album = "Neon Roads"; track.duration = 215.0;
        const auto r = nx::lrclib::fetch (nx::lrclib::queryFor (track), lib, base, 3000);
        juce::MemoryBlock after;
        f.loadFileAsData (after);
        const bool untouched = r.status == Status::Found && before == after && f.getLastModificationTime() == mtime
                               && dir.getNumberOfChildFiles (juce::File::findFiles) == 1;

        auto cueTrack = track;   cueTrack.externalId = dir.getChildFile ("image.cue").getFullPathName() + "#track=2";
        auto sacdTrack = track;  sacdTrack.externalId = dir.getChildFile ("disc.iso").getFullPathName() + "#area=0&track=1";
        auto nas = track;        nas.source = "upnp"; nas.externalId = "http://192.168.1.10/media/1.flac";
        const bool canWrite = nx::lyricsFileBlockedReason (track).isEmpty();
        dir.getChildFile ("01 Night Drive.lrc").replaceWithText ("[00:01.00]Mine");
        const bool keepsMine = nx::lyricsFileBlockedReason (track).isNotEmpty();
        t.check (untouched && canWrite && keepsMine && nx::lyricsFileBlockedReason (cueTrack).contains ("CUE")
                     && nx::lyricsFileBlockedReason (sacdTrack).contains ("SACD") && nx::lyricsFileBlockedReason (nas).contains ("NAS"),
                 "fichier audio intact (octets, date, aucun fichier ajouté) ; .lrc impossible pour une piste CUE / SACD ou distante, "
                 "jamais par-dessus un .lrc existant"_t);
    }
}
