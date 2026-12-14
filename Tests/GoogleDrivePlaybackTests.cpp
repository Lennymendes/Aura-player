// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google Drive playback: the library row -> GoogleDriveProvider::openStream (RangeStream on the disk cache) -> engine
// -> virtual DAC gives the very samples of the same file played from the disk: FLAC 24/192 two tracks in a row
// (gapless, one DAC opening), DXD 352,8 kHz, DSF DSD64, and a seek; Signal Path names « Google Drive ».
#include "TestFramework.h"
#include "MockHttpServer.h"
#include "TestAudioFiles.h"
#include "../Source/Providers/GoogleDriveProvider.h"
#include "../Source/Library/Library.h"
#include "../Source/Engine/PlaybackEngine.h"
#include "../Source/Output/CaptureBackend.h"
#include "../Source/Core/AudioLog.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
    bool writeFlac24 (const juce::File& f, const std::vector<int32_t>& pcm24, double rate)
    {
        f.deleteFile();
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (new juce::FileOutputStream (f), rate, 2, 24, {}, 0));
        if (w == nullptr) return false;
        const auto frames = pcm24.size() / 2;
        std::vector<int> l (frames), r (frames);
        for (size_t i = 0; i < frames; ++i) { l[i] = pcm24[i * 2] << 8; r[i] = pcm24[i * 2 + 1] << 8; }   // full 32-bit range
        const int* ch[] = { l.data(), r.data(), nullptr };
        return w->write (ch, (int) frames);
    }

    struct Capture { std::vector<int32_t> pcm; std::vector<uint8_t> dsd; double rate = 0.0; int openings = 0; juce::String sourceName; };

    /** Plays the queue to its end on a virtual DAC, bit-perfect (no fades); a seek to seekTo after 3 blocks. */
    Capture play (const std::vector<nx::PlayableItem>& queue, nx::UnifiedMediaProvider& unified, double seekTo = -1.0)
    {
        auto c = std::make_unique<nx::CaptureBackend>();
        auto* cap = c.get();
        nx::PlaybackEngine engine (std::move (c));
        auto st = engine.getSettings();
        st.transitionFades = false;
        engine.setSettings (st);
        engine.streamResolver = [&unified] (const nx::PlayableItem& i) { return unified.openStream (i); };
        engine.setQueue (queue, 0, true);
        Capture out;
        const auto t0 = juce::Time::getMillisecondCounter();
        int blocks = 0;
        bool wasRunning = false;
        while (juce::Time::getMillisecondCounter() - t0 < 60000)
        {
            engine.serviceMessageThread();
            if (engine.getState() == nx::PlaybackEngine::State::Stopped && blocks > 0) break;
            const bool running = cap->isRunning();
            if (running && ! wasRunning) ++out.openings;
            wasRunning = running;
            if (! running) { juce::Thread::sleep (1); continue; }
            // time-based: a slow runner must not let the virtual DAC run dry (the comparison would see the silence)
            for (const auto until = juce::Time::getMillisecondCounter() + 20000;
                 juce::Time::getMillisecondCounter() < until && engine.isDecoderBusy() && engine.getBufferedBytes() < (1u << 18);)
                juce::Thread::sleep (1);
            cap->pump (1024);
            if (++blocks == 3 && seekTo >= 0.0) { engine.seek (seekTo); cap->capturedInt.clear(); cap->capturedDsd.clear(); }
            if (blocks == 1) out.sourceName = juce::JSON::toString (engine.getSignalPath().toVar());
        }
        out.pcm = cap->capturedInt;
        out.dsd = cap->capturedDsd;
        // the silence after the end depends on when the loop saw the engine stop: not part of the comparison
        while (! out.pcm.empty() && out.pcm.back() == 0) out.pcm.pop_back();
        // ... nor the silence before the first block arrived (a slow start on the network): only the music is compared
        size_t lead = 0;
        while (lead + 1 < out.pcm.size() && out.pcm[lead] == 0 && out.pcm[lead + 1] == 0) lead += 2;
        out.pcm.erase (out.pcm.begin(), out.pcm.begin() + (std::ptrdiff_t) lead);
        out.rate = cap->config.sampleRate;
        return out;
    }
}

NX_TEST_SECTION (165, "Google Drive, lecture : FLAC 24/192 enchaîné sans blanc, DXD, DSF, saut ; octets identiques au même fichier lu sur le disque, Signal Path « Google Drive »")
{
    const auto dir = t.tempDir.getChildFile ("gdrive165");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto f1 = dir.getChildFile ("01.flac"), f2 = dir.getChildFile ("02.flac"), dxd = dir.getChildFile ("dxd.wav"), dsf = dir.getChildFile ("dsd.dsf");
    const bool written = writeFlac24 (f1, nxtest::randomPcm (192000, 2, 24, 1651), 192000.0)
                         && writeFlac24 (f2, nxtest::randomPcm (96000, 2, 24, 1652), 192000.0)
                         && nxtest::writeWavInts (dxd, nxtest::randomPcm (352800 / 2, 2, 24, 1653), 2, 352800.0, 24, 24, false)
                         && nxtest::writeDsf (dsf, nxtest::dsdSine (2822400.0, 0.5, 2, 1000.0, 0.4), 2, 2822400.0, false);
    t.check (written, "fichiers de test écrits (FLAC 24/192, DXD, DSF)"_t);

    std::map<juce::String, juce::File> byId { { "f1", f1 }, { "f2", f2 }, { "dxd", dxd }, { "dsf", dsf } };
    std::atomic<int> media { 0 };
    nxtest::MockHttpServer drive ([&] (const nx::RemoteServer::Request& req)
    {
        const auto id = req.path.fromLastOccurrenceOf ("/", false, false);
        if (req.params["alt"] != "media" || byId.count (id) == 0 || ! req.headers["authorization"].startsWith ("Bearer ya29.")) return nxtest::FakeResponse::json (404, "{}");
        ++media;
        juce::MemoryBlock mb;
        byId[id].loadFileAsData (mb);
        return nxtest::rangeResponse (mb, req.headers["range"], true);
    });
    nx::GoogleEndpoints ep;
    ep.drive = drive.base() + "/drive/v3";
    ep.token = drive.base() + "/token";
    nx::CredentialStore creds (dir.getChildFile ("accounts.json"));
    creds.set ("gdrive", "client_id", "cid");
    creds.set ("gdrive", "client_secret", "GOCSPX-x");
    creds.set ("gdrive", "refresh_token", "1//r");
    creds.set ("gdrive", "access_token", "ya29.playback-access-token");
    creds.set ("gdrive", "expires_at", juce::String (juce::Time::currentTimeMillis() + 3600000));
    nx::Library lib;
    juce::String err;
    lib.openInMemory (dir.getChildFile ("lib"), err);
    nx::UnifiedMediaProvider unified (lib, creds);
    unified.addProvider (std::make_unique<nx::GoogleDriveProvider> (creds, dir.getChildFile ("cache"), ep));

    auto local = [&] (const juce::File& f) { nx::TrackInfo tr; tr.source = "local"; tr.externalId = tr.uri = f.getFullPathName(); tr.title = f.getFileName(); return unified.toPlayable (tr); };
    auto remote = [&] (const juce::String& id)
    {
        nx::DriveItem d;
        d.id = id;
        d.size = byId[id].getSize();
        d.modified = 1700000000000;
        nx::TrackInfo tr;
        tr.source = "gdrive";
        tr.externalId = id;
        tr.uri = nx::GoogleDriveProvider::trackUri (d);
        tr.title = id;
        return unified.toPlayable (tr);
    };

    // 1. FLAC 24/192, two tracks: gapless into one DAC opening, identical to the disk
    const auto a = play ({ local (f1), local (f2) }, unified);
    const auto b = play ({ remote ("f1"), remote ("f2") }, unified);
    t.check (! a.pcm.empty() && a.pcm == b.pcm && b.rate == 192000.0 && b.openings == 1 && media.load() > 0,
             "FLAC 24/192, deux pistes enchaînées : une seule ouverture du DAC, échantillons identiques au disque ("_t
                 + juce::String ((int) (b.pcm.size() / 2)) + " trames)");
    t.check (b.sourceName.contains ("Google Drive"), "Signal Path : source « Google Drive »"_t);

    // 2. DXD and DSD
    const auto c = play ({ local (dxd) }, unified), d = play ({ remote ("dxd") }, unified);
    size_t firstDiff = 0;
    while (firstDiff < std::min (c.pcm.size(), d.pcm.size()) && c.pcm[firstDiff] == d.pcm[firstDiff]) ++firstDiff;
    t.check (! c.pcm.empty() && c.pcm == d.pcm && d.rate == 352800.0, "DXD 352,8 kHz / 24 bits : identique au disque"_t
             + (c.pcm == d.pcm ? juce::String() : " (" + juce::String ((int) c.pcm.size()) + " / " + juce::String ((int) d.pcm.size())
                                                  + " échantillons, écart à " + juce::String ((int) firstDiff) + ", " + juce::String (d.rate) + " Hz)"));
    const auto e = play ({ local (dsf) }, unified), f = play ({ remote ("dsf") }, unified);
    t.check ((! e.dsd.empty() || ! e.pcm.empty()) && e.dsd == f.dsd && e.pcm == f.pcm, "DSF DSD64 : identique au disque"_t);

    // 3. a seek in the middle: from there on, the same samples
    const auto g = play ({ local (f1) }, unified, 0.5), h = play ({ remote ("f1") }, unified, 0.5);
    // compared over the last 0,4 s (what the engine still had buffered when the seek came may differ)
    const size_t tail = (size_t) (0.4 * 192000) * 2;
    const bool seekSame = g.pcm.size() > tail && h.pcm.size() > tail && std::equal (g.pcm.end() - (std::ptrdiff_t) tail, g.pcm.end(), h.pcm.end() - (std::ptrdiff_t) tail);
    t.check (seekSame, "saut à 0,5 s : la suite identique au disque"_t);
}

// The real failure on a Mac (Google Drive, December 14th): sound gone after ~34 s, track changes ignored, Aura frozen when
// quitting. The whole chain on a fake Drive: a track that fails half-way (HTTP 500 after its first block), the move to
// the next one, a track whose network hangs, a change of track while it hangs, then closing everything at once.
NX_TEST_SECTION (167, "Google Drive, incidents : erreur réseau en cours de piste, piste suivante, réseau bloqué, changement de piste immédiat, fermeture sans blocage")
{
    const auto dir = t.tempDir.getChildFile ("gdrive167");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto f1 = dir.getChildFile ("t1.wav"), f2 = dir.getChildFile ("t2.wav"), f3 = dir.getChildFile ("t3.wav");
    nxtest::writeWavInts (f1, nxtest::randomPcm (96000 * 4, 2, 24, 1671), 2, 96000.0, 24, 24, false);   // 2,3 Mo : 3 blocs
    nxtest::writeWavInts (f2, nxtest::randomPcm (96000, 2, 24, 1672), 2, 96000.0, 24, 24, false);
    nxtest::writeWavInts (f3, nxtest::randomPcm (96000 * 3, 2, 24, 1673), 2, 96000.0, 24, 24, false);
    std::map<juce::String, juce::File> byId { { "t1", f1 }, { "t2", f2 }, { "t3", f3 }, { "t4", f2 } };
    const auto mark = "--- banc 167 " + juce::String (juce::Time::currentTimeMillis());
    nx::driveLog (mark);
    std::atomic<bool> hang { true }, askedT4 { false };
    nxtest::MockHttpServer drive ([&] (const nx::RemoteServer::Request& req)
    {
        const auto id = req.path.fromLastOccurrenceOf ("/", false, false);
        if (byId.count (id) == 0) return nxtest::FakeResponse::json (404, "{}");
        if (id == "t4") askedT4 = true;
        const auto from = req.headers["range"].fromFirstOccurrenceOf ("=", false, false).getLargeIntValue();
        if (id == "t1" && from >= nx::CachedFile::blockSize) return nxtest::FakeResponse::json (500, "{}");   // fails half-way:
        if (id == "t3")
            for (int i = 0; i < 80 && hang.load(); ++i) juce::Thread::sleep (100);                            // hangs (8 s at most)
        juce::MemoryBlock mb;
        byId[id].loadFileAsData (mb);
        auto r = nxtest::rangeResponse (mb, req.headers["range"], true);
        if (id == "t1") r.cutAfter = (int) (nx::CachedFile::blockSize - from);             // the connection drops after block 0
        return r;
    });
    nx::GoogleEndpoints ep;
    ep.drive = drive.base() + "/drive/v3";
    ep.token = drive.base() + "/token";
    nx::CredentialStore creds (dir.getChildFile ("accounts.json"));
    creds.set ("gdrive", "client_id", "cid");
    creds.set ("gdrive", "client_secret", "GOCSPX-x");
    creds.set ("gdrive", "refresh_token", "1//r");
    creds.set ("gdrive", "access_token", "ya29.incident-access-token");
    creds.set ("gdrive", "expires_at", juce::String (juce::Time::currentTimeMillis() + 3600000));
    nx::Library lib;
    juce::String err;
    lib.openInMemory (dir.getChildFile ("lib"), err);
    auto unified = std::make_unique<nx::UnifiedMediaProvider> (lib, creds);
    auto gdOwned = std::make_unique<nx::GoogleDriveProvider> (creds, dir.getChildFile ("cache"), ep);
    gdOwned->retryMs = { 5, 10 };
    unified->addProvider (std::move (gdOwned));
    auto remote = [&] (const juce::String& id)
    {
        nx::DriveItem d;
        d.id = id;
        d.size = byId[id].getSize();
        d.modified = 1700000000000;
        nx::TrackInfo tr;
        tr.source = "gdrive";
        tr.externalId = id;
        tr.uri = nx::GoogleDriveProvider::trackUri (d);
        tr.title = id;
        return unified->toPlayable (tr);
    };

    auto c = std::make_unique<nx::CaptureBackend>();
    auto* cap = c.get();
    auto engine = std::make_unique<nx::PlaybackEngine> (std::move (c));
    auto* u = unified.get();
    engine->streamResolver = [u] (const nx::PlayableItem& i) { return u->openStream (i); };
    engine->setQueue ({ remote ("t1"), remote ("t2"), remote ("t3"), remote ("t4") }, 0, true);
    auto runUntil = [&] (std::function<bool()> done, int ms)
    {
        const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (juce::Time::getMillisecondCounter() < until)
        {
            engine->serviceMessageThread();
            if (done()) return true;
            if (cap->isRunning()) cap->pump (512);
            juce::Thread::sleep (2);
        }
        return false;
    };
    // 1. t1 fails after its first block: playback goes on with t2 instead of stopping there
    const bool movedOn = runUntil ([&] { return engine->getCurrentIndex() >= 1; }, 15000);
    // 2. t3: its network hangs; asking for another track while it waits is obeyed at once
    engine->playIndex (2);
    runUntil ([] { return false; }, 400);
    const auto t0 = juce::Time::getMillisecondCounter();
    engine->playIndex (3);
    // obeyed = the decoder left the hanging read and is already fetching t4 (never asked for before)
    const bool changed = runUntil ([&] { return askedT4.load(); }, 3000);
    const auto changeMs = juce::Time::getMillisecondCounter() - t0;
    // 3. back to the hanging one, then close everything while it waits
    engine->playIndex (2);
    runUntil ([] { return false; }, 400);
    const auto t1 = juce::Time::getMillisecondCounter();
    engine.reset();
    unified.reset();
    const auto closeMs = juce::Time::getMillisecondCounter() - t1;
    hang = false;
    t.check (movedOn, "erreur réseau au milieu de la piste : la lecture passe à la suivante"_t);
    t.check (changed && changeMs < 2000, "réseau bloqué : le changement de piste répond tout de suite ("_t + juce::String ((int) changeMs) + " ms)");
    t.check (closeMs < 2000, "fermeture pendant l'attente du réseau : ni blocage ni longue attente ("_t + juce::String ((int) closeMs) + " ms)");
    // gdrive.log tells the whole story, accents intact
    const auto story = nx::driveLogFile().loadFileAsString().fromLastOccurrenceOf (mark, false, false);
    const juce::StringArray expected { "ouverture \"t1\"", juce::String::fromUTF8 ("requête octets"), "HTTP 206 en", "HTTP 500",
                                       juce::String::fromUTF8 ("lecture interrompue"), juce::String::fromUTF8 ("fermeture à l'octet") };
    juce::String missing;
    for (auto& e : expected) if (! story.contains (e)) missing << " « " << e << " »";
    t.check (missing.isEmpty() && ! story.contains (juce::String::fromUTF8 ("Ã")), "gdrive.log : ouverture, requêtes et codes HTTP, erreur, interruption, fermeture"_t + missing);
}
