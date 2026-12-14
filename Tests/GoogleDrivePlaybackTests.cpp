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
