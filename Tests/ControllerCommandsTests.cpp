// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Commands without a window (Aura Remote, Stream Deck): A-B loop in one button (off -> A -> A-B -> off), mute and back,
// the volume at 100 % bit-perfect again, the ReplayGain applied to the current track, the views read as closed.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/GUI/AppController.h"
#include "../Source/Output/CaptureBackend.h"

NX_TEST_SECTION (155, "Commandes sans fenêtre : boucle A-B en un bouton, muet et retour, 100 % bit-perfect, gain ReplayGain appliqué")
{
    auto dir = t.tempDir.getChildFile ("controller155");
    dir.createDirectory();
    auto wav = dir.getChildFile ("01 Piste.wav");
    nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2 * 6, 1000), 2, 44100.0, 16, 16, false);

    nx::AppController::Options opts;
    opts.dataDir = dir.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    auto backend = std::make_unique<nx::CaptureBackend>();
    auto* dac = backend.get();
    opts.backend = std::move (backend);
    nx::AppController app (std::move (opts));
    auto& e = app.engine();

    nx::TrackInfo tr;
    tr.source = "local";
    tr.uri = tr.externalId = wav.getFullPathName();
    tr.title = "Piste";
    tr.duration = 6.0;
    app.playTracks ({ tr }, 0);
    // plays up to `seconds` (the capture DAC is pulled by hand)
    auto playTo = [&] (double seconds)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        while (e.getPositionSeconds() < seconds && juce::Time::getMillisecondCounter() - t0 < 20000)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            e.serviceMessageThread();
            if (dac->isRunning()) dac->pump (512);
            else juce::Thread::sleep (1);
        }
    };

    // the loop in one button
    playTo (0.5);
    app.stepLoop();
    const bool aSet = app.getPendingLoopA() >= 0.4 && ! e.isLoopActive();
    playTo (1.5);
    app.stepLoop();
    const bool abSet = e.isLoopActive() && app.getPendingLoopA() < 0.0 && e.getLoopB() - e.getLoopA() > 0.8;
    app.stepLoop();
    const bool off = ! e.isLoopActive() && app.getPendingLoopA() < 0.0;
    t.check (aSet && abSet && off, "boucle A-B sans fenêtre : A, puis A-B, puis arrêt (un seul bouton)"_t);

    // mute and back; 100 % is the bit-perfect fixed volume again
    app.applyUserVolume (0.5);
    const bool half = ! e.isFixedVolume() && std::abs (juce::Decibels::gainToDecibels (e.getVolume()) - 60.0 * std::log10 (0.5)) < 0.01;
    const bool muted = app.toggleMute() && app.getUserVolume() == 0.0 && e.getVolume() < 1.0e-5;
    const bool back = app.toggleMute() && app.getUserVolume() == 0.5;
    app.setUserVolume (1.0);
    t.check (half && muted && back && e.isFixedVolume() && e.getVolume() == 1.0 && ! app.isVolumeLocked(),
             "muet puis retour au même niveau, 100 % = volume fixe bit-perfect (sans fenêtre)"_t);

    // ReplayGain applied to the current track: NaN when off, the tag's gain once on
    const bool rgOff = std::isnan (e.getCurrentReplayGainDb());
    e.setTrackReplayGain (0, -6.5, -1.0);
    t.check (rgOff && std::abs (e.getCurrentReplayGainDb() + 6.5) < 1.0e-9, "gain ReplayGain de la piste en cours lisible (désactivé : aucun)"_t);

    t.check (! app.isLyricsVisible() && ! app.isStudioViewOpen() && ! app.isImmersiveOpen(), "sans fenêtre : paroles, Studio View et Vue immersive fermées"_t);
    e.stop();
}
