// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Vue immersive: the background (colour field, blurred artwork) always follows the artwork shown: a cover that the cache
// loads later replaces the placeholder colours, a track change brings its own cover, a track without one resets it, and a
// view opened during playback starts from the current cover.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Immersive.h"
#include "../Source/Output/CaptureBackend.h"

namespace
{
    juce::MemoryBlock solidJpeg (juce::Colour c)
    {
        juce::Image img (juce::Image::RGB, 300, 300, true);
        {
            juce::Graphics g (img);                   // its own scope: Direct2D (Windows) fills the image when it ends
            g.fillAll (c);
        }
        juce::MemoryOutputStream out;
        juce::JPEGImageFormat().writeImageToStream (img, out);
        return out.getMemoryBlock();
    }
}

NX_TEST_SECTION (159, "Vue immersive : le fond suit la pochette (arrivée différée, changement de piste, piste sans pochette, ouverture en cours de lecture)")
{
    auto dir = t.tempDir.getChildFile ("immersive159");
    dir.createDirectory();
    nx::AppController::Options opts;
    opts.dataDir = dir.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    nx::AppController app (std::move (opts));

    auto track = [&] (const char* name, const juce::String& artKey)
    {
        auto wav = dir.getChildFile (juce::String (name) + ".wav");
        nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2 * 4, 300), 2, 44100.0, 16, 16, false);
        nx::TrackInfo tr;
        tr.source = "local";
        tr.uri = tr.externalId = wav.getFullPathName();
        tr.title = name;
        tr.album = juce::String ("Album ") + name;
        tr.duration = 4.0;
        tr.artworkKey = artKey;
        return tr;
    };
    const auto red = app.library().storeArtwork (solidJpeg (juce::Colour (0xffd01818)), "image/jpeg");
    const auto blue = app.library().storeArtwork (solidJpeg (juce::Colour (0xff1830d0)), "image/jpeg");
    const auto a = track ("A", red), b = track ("B", blue), c = track ("C", {});
    auto settle = [] (std::function<bool()> done)
    {
        const auto end = juce::Time::getMillisecondCounter() + 5000;
        while (! done() && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        return done();
    };
    auto dominant = [] (const nx::ImmersiveView& v) { return v.getPalette().empty() ? juce::Colour() : v.getPalette().front(); };

    nx::ImmersiveView view (app);
    view.setSize (1280, 720);
    app.playTracks ({ a }, 0);
    view.trackChanged();
    const bool placeholderFirst = view.getBackgroundSource().startsWith ("none:") || view.getBackgroundSource() == "art:" + red;
    const bool arrived = settle ([&] { return view.getBackgroundSource() == "art:" + red; });
    const auto ca = dominant (view);
    t.check (placeholderFirst && arrived && ca.getRed() > 150 && ca.getBlue() < 90,
             "pochette chargée après coup : le fond passe des couleurs d'attente à celles de la pochette ("_t + view.getBackgroundSource() + ")");

    app.playTracks ({ b }, 0);
    view.trackChanged();
    const bool toBlue = settle ([&] { return view.getBackgroundSource() == "art:" + blue; });
    const auto cb = dominant (view);
    t.check (toBlue && cb.getBlue() > 150 && cb.getRed() < 90, "piste suivante : le fond prend la pochette de la nouvelle piste"_t);

    app.playTracks ({ c }, 0);
    view.trackChanged();
    const auto cc = dominant (view);
    t.check (view.getBackgroundSource() == "none:Album C" && ! (cc.getBlue() > 150 && cc.getRed() < 90),
             "piste sans pochette : le fond repart des couleurs d'attente, rien de la piste précédente"_t);

    // a view opened during playback starts from the current cover
    app.playTracks ({ b }, 0);
    nx::ImmersiveView late (app);
    late.setSize (1280, 720);
    late.trackChanged();
    t.check (settle ([&] { return late.getBackgroundSource() == "art:" + blue; }), "vue ouverte en cours de lecture : le fond de la pochette en cours"_t);
    app.engine().stop();
}
