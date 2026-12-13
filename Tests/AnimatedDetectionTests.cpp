// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Animated covers found by content: any animated .webp / .gif of the album folder when no cover / folder one (WebP before
// GIF, then by name), a still or damaged file refused, a GIF over the memory budget skipped for the next one; the button
// of the Immersive View, the setting and the Stream Deck stay in step, Streamer mode keeps covers still.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "AnimatedFixtures.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Immersive.h"
#include "../Source/GUI/AnimatedCover.h"
#include "../Source/Output/CaptureBackend.h"

using namespace animfix;

NX_TEST_SECTION (161, "Pochettes animées : nom libre détecté (WebP avant GIF), cover / folder prioritaires, fixe ou abîmé refusé ; bouton de la Vue immersive, réglage et Stream Deck synchronisés, mode Streamer")
{
    auto root = t.tempDir.getChildFile ("animated161");
    root.createDirectory();
    auto album = [&] (const char* name, std::initializer_list<std::pair<const char*, juce::MemoryBlock>> files)
    {
        auto dir = root.getChildFile (name);
        dir.createDirectory();
        for (auto& f : files) dir.getChildFile (f.first).replaceWithData (f.second.getData(), f.second.getSize());
        auto wav = dir.getChildFile ("01 Piste.wav");
        nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2 * 4, 300), 2, 44100.0, 16, 16, false);
        return wav;
    };
    const juce::MemoryBlock webp (kWebp, sizeof (kWebp)), gif (kGif, sizeof (kGif)), still (kStillWebp, sizeof (kStillWebp)), broken (kWebp, 40);
    const auto names = [] (const std::vector<juce::File>& v) { juce::StringArray s; for (auto& f : v) s.add (f.getFileName()); return s.joinIntoString (","); };

    const auto free = album ("Libre", { { "zz-anim.gif", gif }, { "b-anim.webp", webp }, { "a-still.webp", still }, { "broken.webp", broken } });
    const auto withFolder = album ("Prioritaire", { { "zz-anim.gif", gif }, { "b-anim.webp", webp }, { "folder.gif", gif }, { "cover.webp", still } });
    const auto none = album ("Fixe", { { "a-still.webp", still }, { "broken.gif", juce::MemoryBlock (kGif, 60) } });
    const auto freeList = names (nx::AnimatedCover::candidatesFor (free));
    const auto folderList = names (nx::AnimatedCover::candidatesFor (withFolder));
    t.check (freeList == "b-anim.webp,zz-anim.gif" && folderList == "folder.gif,b-anim.webp,zz-anim.gif" && nx::AnimatedCover::candidatesFor (none).empty()
                 && ! nx::AnimatedCover::isAnimatedFile (free.getSiblingFile ("a-still.webp")) && nx::AnimatedCover::isAnimatedFile (free.getSiblingFile ("b-anim.webp")),
             "dossier d'album : "_t + freeList + " (fixe et abîmé refusés) ; avec folder.gif : " + folderList + " (cover.webp fixe ignoré)");

    // the view: a GIF over the budget first (cover.gif), the next one opens
    auto huge = [] {
        juce::MemoryOutputStream o;
        o.write ("GIF89a", 6);
        for (int v : { 0x00, 0x08, 0x00, 0x08, 0x80, 0, 0 }) o.writeByte ((char) v);
        for (int i = 0; i < 6; ++i) o.writeByte ((char) (i < 3 ? 0 : 255));
        for (int f = 0; f < 5; ++f) { o.writeByte (0x2C); for (int v : { 0, 0, 0, 0, 0x00, 0x08, 0x00, 0x08, 0 }) o.writeByte ((char) v); o.writeByte (2); o.writeByte (0); }
        o.writeByte (0x3B);
        return o.getMemoryBlock();
    }();
    const auto heavy = album ("Lourd", { { "cover.gif", huge }, { "x-anim.webp", webp } });

    nx::AppController::Options opts;
    opts.dataDir = root.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    nx::AppController app (std::move (opts));
    auto play = [&] (const juce::File& wav)
    {
        nx::TrackInfo tr;
        tr.source = "local";
        tr.uri = tr.externalId = wav.getFullPathName();
        tr.title = wav.getParentDirectory().getFileName();
        tr.duration = 4.0;
        app.playTracks ({ tr }, 0);
    };
    auto animatedSetting = [&app] { return (bool) app.settings().get ("immersive").getProperty ("animatedCovers", false); };
    auto views = [&app] { return app.buildStreamDeckState()["views"]; };
    nx::ImmersiveView view (app);
    view.setSize (1280, 720);

    play (free);
    view.refreshConfig();
    view.trackChanged();
    auto& button = view.getAnimatedCoverButton();
    const bool offButKnown = ! animatedSetting() && view.isAnimatedCoverAvailable() && button.dot && ! button.active && ! view.getAnimatedCover().isOpen()
                          && (bool) views()["animatedCoverAvailable"];
    button.onClick();                                                   // switched on from the Immersive View
    const bool onFromView = animatedSetting() && button.active && view.getAnimatedCover().isOpen() && (bool) views()["animatedCovers"];
    juce::StringPairArray p;
    const auto fromDeck = juce::JSON::parse (app.handleStreamDeckCommand ("toggleAnimatedCovers", p))["status"].toString();
    view.refreshConfig();                                               // what the settings listener does in the app
    const bool offFromDeck = fromDeck == "ok" && ! animatedSetting() && ! button.active && ! view.getAnimatedCover().isOpen();
    t.check (offButKnown && onFromView && offFromDeck,
             "Vue immersive : point « disponible » option coupée, bouton -> activé (réglage et Stream Deck à jour), Stream Deck -> coupé (bouton à jour)"_t);

    button.onClick();
    play (heavy);
    view.trackChanged();
    const bool skipped = view.getAnimatedCover().isOpen() && view.getAnimatedCover().frameCount() == 3;
    play (none);
    view.trackChanged();
    t.check (skipped && ! view.isAnimatedCoverAvailable() && ! view.getAnimatedCover().isOpen() && ! button.dot,
             "cover.gif trop lourd (80 Mo) écarté pour le WebP animé suivant ; album sans pochette animée : rien, pas de point"_t);

    // Streamer mode: still, the button greyed out and inert, the Stream Deck told so
    play (free);
    app.setStreamerMode (true);
    view.refreshConfig();
    view.trackChanged();
    const bool before = animatedSetting();
    button.onClick();
    const auto deck = juce::JSON::parse (app.handleStreamDeckCommand ("toggleAnimatedCovers", p))["status"].toString();
    t.check (before && animatedSetting() == before && ! button.isEnabled() && ! button.active && ! view.getAnimatedCover().isOpen()
                 && deck == "unavailable" && (bool) views()["animatedCoversBlocked"],
             "mode Streamer : pochette fixe, bouton grisé sans effet, commande Stream Deck refusée, instantané « bloqué »"_t);
    app.setStreamerMode (false);
    app.engine().stop();
}
