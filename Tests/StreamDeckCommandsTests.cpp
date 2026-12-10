// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck, the commands: Free answers premium_required without any window and without touching the
// setting, Premium (test key) applies; the volume steps in dB land exactly on 1.0 (bit-perfect) and are refused while the
// wire is DoP (telemetry "DSD64 DoP"); conversion axis, DAC, sleep timer, ReplayGain, favourite, views without a window.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/SleepTimer.h"
#include "../Source/GUI/Immersive.h"
#include "../Source/DSP/E9ds.h"
#include "../Source/Output/CaptureBackend.h"

NX_TEST_SECTION (158, "Pont Stream Deck, commandes : premium_required sans fenêtre en Free, volume en dB accroché à 0 dB, refusé en DoP, conversion, DAC, minuterie, RG, favori")
{
    auto dir = t.tempDir.getChildFile ("streamdeck158");
    dir.createDirectory();
    auto wav = dir.getChildFile ("01 Piste.wav");
    nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2 * 20, 800), 2, 44100.0, 16, 16, false);
    auto dsf = dir.getChildFile ("02 DSD.dsf");
    nxtest::writeDsf (dsf, std::vector<uint8_t> ((size_t) 2822400 / 8 * 2 * 8, 0x69), 2, 2822400.0, true);

    nx::AppController::Options opts;
    opts.dataDir = dir.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.licensePublicKey = licensefixture::publicKey();
    auto backend = std::make_unique<nx::CaptureBackend>();
    auto* dac = backend.get();
    dac->setOtherDevices ({ "DAC USB" });
    opts.backend = std::move (backend);
    nx::AppController app (std::move (opts));
    auto& e = app.engine();
    auto pump = [&] (int ms)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (juce::Time::getMillisecondCounter() < end)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
            e.serviceMessageThread();
            if (dac->isRunning()) dac->pump (256);
        }
    };
    auto run = [&] (const juce::String& c, std::initializer_list<std::pair<const char*, juce::String>> kv = {})
    {
        juce::StringPairArray p;
        for (auto& x : kv) p.set (x.first, x.second);
        return juce::JSON::parse (app.handleStreamDeckCommand (c, p))["status"].toString();
    };
    app.setStreamDeckEnabled (true);

    nx::TrackInfo tr;
    tr.source = "local";
    tr.uri = tr.externalId = wav.getFullPathName();
    tr.title = "Piste";
    tr.duration = 20.0;
    tr.id = app.library().upsert (tr);
    app.playTracks ({ tr }, 0);
    for (int i = 0; i < 100 && e.getSignalPath().nodes.empty(); ++i) pump (20);

    // Free: refused with a clear status, no invitation window, nothing changed
    const int upsells = app.getUpsellCount();
    const auto before = e.getSettings();
    juce::StringArray refused;
    for (auto [c, k, v] : { std::tuple<const char*, const char*, const char*> { "setDspModule", "module", "e9ds" }, { "toggleDspModule", "module", "convolution" },
                            { "setConversionMode", "mode", "dxd" }, { "setConversionMode", "mode", "xzAutomatic" }, { "toggleExclusiveMode", "", "" },
                            { "cycleDspPreset", "", "" }, { "setImmersiveStyle", "style", "solarium" }, { "toggleStudioView", "", "" }, { "setHardwareProfile", "i", "1" } })
        if (run (c, { { k, v } }) == "premium_required") refused.add (c);
    const auto after = e.getSettings();
    const bool untouched = ! after.upsampleToDxd && after.pcmToDsd == before.pcmToDsd && after.exclusive == before.exclusive && ! app.e9ds().enabled.load();
    t.check (refused.size() == 9 && app.getUpsellCount() == upsells && untouched,
             "Free : 9 commandes Premium -> premium_required, aucune fenêtre d'invitation, réglages intacts ("_t + refused.joinIntoString (", ") + ")");

    const bool freeOk = run ("toggleDspModule", { { "module", "crossfeed" } }) == "ok" && app.studioTools().crossfeed.load()
                     && run ("setMonitorMode", { { "mode", "mid" } }) == "ok" && run ("cycleMonitorMode") == "ok"
                     && app.studioTools().monitor.load() == nx::StudioToolsState::Monitor::SideSolo
                     && run ("activateBitPerfect") == "ok" && app.dspPresets().activeId() == nx::DspPresets::bitPerfectId
                     && run ("cycleConversionMode") == "ok" && ! e.getSettings().upsampleToDxd
                     && run ("setDspModule", { { "module", "nope" } }) == "bad_request" && run ("inconnue") == "bad_request";
    t.check (freeOk, "Free : modules libres, écoute Mid / Side, Bit-Perfect, axe de conversion limité à Natif ; commande inconnue refusée"_t);

    // volume in dB: down, then back up lands exactly on 1.0 (bit-perfect fixed volume)
    bool exact = run ("setVolume", { { "v", "50" } }) == "ok" && std::abs (app.getUserVolume() - 0.5) < 1.0e-9;
    run ("setVolume", { { "v", "100" } });
    run ("adjustVolume", { { "db", "-0.5" } });
    const double down = app.getUserVolume();
    run ("adjustVolume", { { "db", "-1" } });
    run ("adjustVolume", { { "db", "1" } });
    run ("adjustVolume", { { "db", "0.5" } });
    exact = exact && down < 0.999 && std::abs (60.0 * std::log10 (down) + 0.5) < 1.0e-6 && app.getUserVolume() == 1.0 && e.isFixedVolume() && e.getVolume() == 1.0;
    run ("adjustVolume", { { "db", "1" } });
    exact = exact && app.getUserVolume() == 1.0;
    const bool mute = run ("toggleMute") == "ok" && app.getUserVolume() == 0.0 && run ("toggleMute") == "ok" && app.getUserVolume() == 1.0;
    t.check (exact && mute, "volume par pas de dB : -0,5 dB exact, retour accroché à 1,0 (0 dB, bit-perfect), jamais au-delà ; muet et retour"_t);

    // favourite, A-B, seek, sleep timer, ReplayGain, lyrics, views without a window
    const bool fav = run ("toggleFavorite") == "ok" && app.currentTrack()->favourite && run ("toggleFavorite") == "ok" && ! app.currentTrack()->favourite;
    pump (300);
    const bool seek = run ("seek", { { "t", "5" } }) == "ok" && run ("seek", { { "d", "-10" } }) == "ok";
    const bool sleep = run ("setSleepTimer", { { "value", "30" } }) == "ok" && std::abs (app.sleepTimer().secondsLeft() - 1800.0) < 5.0
                    && run ("adjustSleepTimer", { { "minutes", "5" } }) == "ok" && std::abs (app.sleepTimer().secondsLeft() - 2100.0) < 65.0
                    && run ("setSleepTimer", { { "value", "endOfTrack" } }) == "ok" && app.sleepTimer().getMode() == nx::SleepTimer::Mode::EndOfTrack
                    && run ("cycleSleepTimer") == "ok" && std::abs (app.sleepTimer().secondsLeft() - 900.0) < 5.0
                    && run ("cycleSleepTimer") == "ok" && std::abs (app.sleepTimer().secondsLeft() - 1800.0) < 5.0
                    && run ("setSleepTimer", { { "value", "off" } }) == "ok" && ! app.sleepTimer().isActive();
    const bool rg = run ("cycleReplayGainMode") == "ok" && (int) app.settings().get ("rgMode", 0) == 1
                 && run ("setReplayGainMode", { { "mode", "off" } }) == "ok" && (int) app.settings().get ("rgMode", 0) == 0
                 && run ("toggleReplayGainDsd") == "ok" && (bool) app.settings().get ("rgDsd", false) && run ("toggleReplayGainDsd") == "ok";
    juce::String viewsDiag;
    const auto styleBefore = nx::ImmersiveConfig::resolve (app).layout;
    // the bench's controller has a main component without a window: the views open there (a real Aura: in its window)
    const bool noWindow = run ("toggleLyrics") == "ok" && app.isLyricsVisible() && run ("toggleLyrics") == "ok" && ! app.isLyricsVisible()
                       && run ("toggleImmersive") == "ok" && app.isImmersiveOpen() && run ("toggleImmersive") == "ok" && ! app.isImmersiveOpen();
    const bool offset = run ("adjustLyricsOffset", { { "ms", "100" } }) == "ok" && app.getLyricsOffsetMs() == 100;
    const bool offsetZero = run ("resetLyricsOffset") == "ok" && app.getLyricsOffsetMs() == 0;
    const bool animated = run ("toggleAnimatedCovers") == "ok" && (bool) app.settings().get ("immersive").getProperty ("animatedCovers", false);
    const bool style = run ("cycleImmersiveStyle") == "ok" && nx::ImmersiveConfig::resolve (app).layout != styleBefore
                    && ! nx::ImmersiveConfig::isPremiumStyle (nx::ImmersiveConfig::resolve (app).layout);
    viewsDiag << (int) noWindow << (int) offset << (int) offsetZero << (int) animated << (int) style << " " << styleBefore << " -> "
              << nx::ImmersiveConfig::resolve (app).layout << " offset " << app.getLyricsOffsetMs();
    const bool views = noWindow && offset && offsetZero && animated && style;
    t.check (fav && seek && sleep && rg && views,
             "favori, saut, minuterie (30 min, +5, fin du morceau, cycle 15 / 30, arrêt), ReplayGain, décalage des paroles, styles libres, paroles et vue immersive"_t
                 + " " + juce::String ((int) fav) + juce::String ((int) seek) + juce::String ((int) sleep) + juce::String ((int) rg) + juce::String ((int) views)
                 + " · " + viewsDiag);

    // DAC
    const bool unknown = run ("setOutputDevice", { { "name", "DAC inexistant" } }) == "unavailable";
    const bool cycled = run ("cycleOutputDevice") == "ok";
    for (int i = 0; i < 50 && e.getDeviceName() != "DAC USB"; ++i) pump (20);
    const bool device = unknown && cycled && e.getDeviceName() == "DAC USB";
    run ("setOutputDevice", { { "name", dac->name } });
    for (int i = 0; i < 50 && e.getDeviceName() != dac->name; ++i) pump (20);
    t.check (device && e.getDeviceName() == dac->name, "sortie DAC : cycle vers « DAC USB », retour par son nom, DAC inconnu refusé"_t);

    // Premium (test key): everything applies; DSD in DoP locks the volume
    juce::String err;
    app.activateLicense (licensefixture::key ("Banc d'essai", "test@nxplayer.local"), err);
    const bool conv = run ("setConversionMode", { { "mode", "xzAutomatic" } }) == "ok" && e.getSettings().pcmToDsd == nx::EngineSettings::xzAutomatic
                   && run ("cycleConversionMode") == "ok" && e.getSettings().pcmToDsd == 64
                   && run ("setConversionMode", { { "mode", "dxd" } }) == "ok" && e.getSettings().upsampleToDxd && e.getSettings().pcmToDsd == 0
                   && run ("setConversionMode", { { "mode", "native" } }) == "ok" && ! e.getSettings().upsampleToDxd
                   && run ("setDspModule", { { "module", "e9ds" }, { "on", "true" } }) == "ok" && app.e9ds().enabled.load()
                   && run ("setDspModule", { { "module", "e9ds" }, { "on", "false" } }) == "ok" && ! app.e9ds().enabled.load()
                   && run ("setImmersiveStyle", { { "style", "solarium" } }) == "ok";
    t.check (conv, "Premium : XZ Automatic, cycle vers PCM -> DSD64, DXD, Natif ; E9DS ; style Solarium"_t);

    nx::TrackInfo d;
    d.source = "local";
    d.uri = d.externalId = dsf.getFullPathName();
    d.title = "DSD";
    d.duration = 8.0;
    app.playTracks ({ d }, 0);
    for (int i = 0; i < 150 && (e.getSignalPath().nodes.empty() || e.getCurrentPlan().wire != nx::WireFormat::DoP); ++i) pump (20);
    const auto tel = app.buildStreamDeckState()["telemetry"];
    const double v = app.getUserVolume();
    const bool lockedOut = run ("setVolume", { { "v", "20" } }) == "locked" && run ("adjustVolume", { { "db", "-1" } }) == "locked"
                        && run ("toggleMute") == "locked" && app.getUserVolume() == v;
    t.check (tel["formatBadge"].toString() == "DSD64 DoP" && tel["dsdTransport"].toString() == "DoP" && lockedOut
                 && (bool) app.buildStreamDeckState()["volume"]["volumeLocked"],
             "DSD64 en DoP : télémétrie « "_t + tel["formatBadge"].toString() + " », volume verrouillé : réglage, pas de dB et muet refusés (locked)");
    e.stop();
    app.setStreamDeckEnabled (false);
}
