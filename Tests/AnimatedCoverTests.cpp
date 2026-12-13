// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Animated covers (Vue immersive): cover.webp (libwebp demux) and cover.gif (stb_image) next to the album, decoded frame by
// frame (WebP) or within a 64 Mo budget (GIF, counted from the file before decoding); the slow drift of still covers;
// off by default, still in Streamer mode.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Immersive.h"
#include "../Source/Output/CaptureBackend.h"

namespace
{
    const unsigned char kWebp[] = { 82, 73, 70, 70, 186, 0, 0, 0, 87, 69, 66, 80, 86, 80, 56, 88, 10, 0, 0, 0, 2, 0, 0, 0, 47, 0, 0, 47, 0, 0, 65, 78, 73, 77, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 65, 78, 77, 70, 42, 0, 0, 0, 0, 0, 0, 0, 0, 0, 47, 0, 0, 47, 0, 0, 100, 0, 0, 2, 86, 80, 56, 76, 17, 0, 0, 0, 47, 47, 192, 11, 0, 7, 80, 148, 114, 23, 165, 255, 129, 136, 232, 127, 0, 0, 65, 78, 77, 70, 42, 0, 0, 0, 0, 0, 0, 0, 0, 0, 47, 0, 0, 47, 0, 0, 200, 0, 0, 0, 86, 80, 56, 76, 17, 0, 0, 0, 47, 47, 192, 11, 0, 7, 80, 228, 162, 148, 167, 255, 129, 136, 232, 127, 0, 0, 65, 78, 77, 70, 42, 0, 0, 0, 0, 0, 0, 0, 0, 0, 47, 0, 0, 47, 0, 0, 44, 1, 0, 0, 86, 80, 56, 76, 17, 0, 0, 0, 47, 47, 192, 11, 0, 7, 80, 168, 162, 212, 188, 255, 129, 136, 232, 127, 0, 0 };
    const unsigned char kGif[] = { 71, 73, 70, 56, 57, 97, 48, 0, 48, 0, 129, 0, 0, 220, 40, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 33, 255, 11, 78, 69, 84, 83, 67, 65, 80, 69, 50, 46, 48, 3, 1, 0, 0, 0, 33, 249, 4, 0, 10, 0, 0, 0, 44, 0, 0, 0, 0, 48, 0, 48, 0, 0, 8, 79, 0, 1, 8, 28, 72, 176, 160, 193, 131, 8, 19, 42, 92, 200, 176, 161, 195, 135, 16, 35, 74, 156, 72, 177, 162, 197, 139, 24, 51, 106, 220, 200, 177, 163, 199, 143, 32, 67, 138, 28, 73, 178, 164, 201, 147, 40, 83, 170, 92, 201, 178, 165, 203, 151, 48, 99, 202, 156, 73, 179, 166, 205, 155, 56, 115, 234, 220, 201, 179, 167, 207, 159, 64, 131, 10, 29, 170, 49, 32, 0, 33, 249, 4, 1, 20, 0, 1, 0, 44, 0, 0, 0, 0, 48, 0, 48, 0, 129, 40, 200, 60, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 79, 0, 1, 8, 28, 72, 176, 160, 193, 131, 8, 19, 42, 92, 200, 176, 161, 195, 135, 16, 35, 74, 156, 72, 177, 162, 197, 139, 24, 51, 106, 220, 200, 177, 163, 199, 143, 32, 67, 138, 28, 73, 178, 164, 201, 147, 40, 83, 170, 92, 201, 178, 165, 203, 151, 48, 99, 202, 156, 73, 179, 166, 205, 155, 56, 115, 234, 220, 201, 179, 167, 207, 159, 64, 131, 10, 29, 170, 49, 32, 0, 33, 249, 4, 1, 30, 0, 1, 0, 44, 0, 0, 0, 0, 48, 0, 48, 0, 129, 40, 80, 230, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 79, 0, 1, 8, 28, 72, 176, 160, 193, 131, 8, 19, 42, 92, 200, 176, 161, 195, 135, 16, 35, 74, 156, 72, 177, 162, 197, 139, 24, 51, 106, 220, 200, 177, 163, 199, 143, 32, 67, 138, 28, 73, 178, 164, 201, 147, 40, 83, 170, 92, 201, 178, 165, 203, 151, 48, 99, 202, 156, 73, 179, 166, 205, 155, 56, 115, 234, 220, 201, 179, 167, 207, 159, 64, 131, 10, 29, 170, 49, 32, 0, 59 };

    /** A GIF header of 2048 x 2048 with 5 empty frames: 80 Mo once decoded, over the budget (never decoded). */
    juce::MemoryBlock hugeGif()
    {
        juce::MemoryOutputStream o;
        o.write ("GIF89a", 6);
        for (int v : { 0x00, 0x08, 0x00, 0x08, 0x80, 0, 0 }) o.writeByte ((char) v);
        for (int i = 0; i < 6; ++i) o.writeByte ((char) (i < 3 ? 0 : 255));                         // 2-colour table
        for (int f = 0; f < 5; ++f)
        {
            o.writeByte (0x2C);
            for (int v : { 0, 0, 0, 0, 0x00, 0x08, 0x00, 0x08, 0 }) o.writeByte ((char) v);
            o.writeByte (2);                                                                             // LZW code size
            o.writeByte (0);                                                                             // no data
        }
        o.writeByte (0x3B);
        return o.getMemoryBlock();
    }
}

NX_TEST_SECTION (154, "Pochettes animées : WebP image par image, GIF sous 64 Mo, mouvement lent, désactivées par défaut et en mode Streamer")
{
    auto dir = t.tempDir.getChildFile ("animated154");
    dir.createDirectory();
    auto webpFile = dir.getChildFile ("a.webp"), gifFile = dir.getChildFile ("a.gif"), hugeFile = dir.getChildFile ("huge.gif");
    webpFile.replaceWithData (kWebp, sizeof (kWebp));
    gifFile.replaceWithData (kGif, sizeof (kGif));
    const auto huge = hugeGif();
    hugeFile.replaceWithData (huge.getData(), huge.getSize());

    // the frames follow the timing of the file (100, 200, 300 ms: red, green, blue) and loop
    auto colourAt = [] (nx::AnimatedCover& c, double s) { const auto img = c.frameAt (s); return img.isValid() ? img.getPixelAt (img.getWidth() / 2, img.getHeight() / 2) : juce::Colour(); };
    auto isRed = [] (juce::Colour c) { return c.getRed() > 180 && c.getGreen() < 90; };
    auto isGreen = [] (juce::Colour c) { return c.getGreen() > 160 && c.getRed() < 90; };
    auto isBlue = [] (juce::Colour c) { return c.getBlue() > 180 && c.getRed() < 90; };
    for (auto* f : { &webpFile, &gifFile })
    {
        nx::AnimatedCover c;
        const bool opened = c.open (*f, 512);
        const bool timing = opened && c.frameCount() == 3 && isRed (colourAt (c, 0.05)) && isGreen (colourAt (c, 0.15)) && isBlue (colourAt (c, 0.45))
                            && isRed (colourAt (c, 0.65)) && isGreen (colourAt (c, 0.75))                    // looped (600 ms)
                            && isBlue (colourAt (c, 0.35));                                                 // and backwards in time
        t.check (timing && c.residentBytes() < 64 * 1024, f->getFileExtension() + " animé : 3 images au bon rythme, en boucle ("_t
                 + juce::String ((int) c.residentBytes()) + " octets décompressés, " + c.lastError() + ")");
    }

    {
        nx::AnimatedCover c;
        const bool refused = ! c.open (hugeFile, 1024) && c.lastError() == "over budget" && ! c.isOpen() && c.residentBytes() == 0;
        nx::AnimatedCover still;
        auto still16 = dir.getChildFile ("still.gif");
        {
            juce::Image img (juce::Image::RGB, 16, 16, true);
            juce::FileOutputStream out (still16);
            juce::PNGImageFormat().writeImageToStream (img, out);                                           // a still image, whatever its name
        }
        t.check (refused && ! still.open (still16, 512),
                 "GIF de 2048 x 2048 x 5 images (80 Mo) refusé avant tout décodage, image fixe refusée : la pochette fixe reste"_t);
    }

    // the slow drift: small, bounded, never identity for long
    const juce::Rectangle<float> area (0, 0, 400, 400);
    bool bounded = true;
    for (double s = 0; s < 60; s += 0.5)
    {
        const auto m = nx::AnimatedCover::drift (area, s);
        const auto p = juce::Point<float> (200, 200).transformedBy (m);
        bounded = bounded && std::abs (p.x - 200) < 10 && std::abs (p.y - 200) < 10 && m.getScaleFactor() >= 1.029f && m.getScaleFactor() <= 1.0701f;
    }
    t.check (bounded && ! nx::AnimatedCover::drift (area, 3.0).isIdentity(), "mouvement lent des pochettes fixes : zoom 1,03 à 1,07, quelques pixels"_t);

    // in the view: off by default, on with the option, still in Streamer mode
    nx::AppController::Options opts;
    opts.dataDir = dir.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    nx::AppController app (std::move (opts));
    auto album = dir.getChildFile ("Album");
    album.createDirectory();
    webpFile.copyFileTo (album.getChildFile ("cover.webp"));
    auto wav = album.getChildFile ("01 Piste.wav");
    nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2, 0), 2, 44100.0, 16, 16, false);
    nx::TrackInfo tr;
    tr.source = "local";
    tr.uri = tr.externalId = wav.getFullPathName();
    tr.title = "Piste";
    app.playTracks ({ tr }, 0);
    nx::ImmersiveView view (app);
    view.setSize (1280, 720);
    view.refreshConfig();
    view.trackChanged();
    const bool offByDefault = ! view.getConfig().animatedCovers && ! view.getAnimatedCover().isOpen();
    auto setAnimated = [&app] (bool v)
    {
        auto o = app.settings().get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        o.getDynamicObject()->setProperty ("animatedCovers", v);
        app.settings().set ("immersive", o);
    };
    setAnimated (true);
    view.refreshConfig();
    const bool on = view.getAnimatedCover().isOpen() && view.getAnimatedCover().frameCount() == 3;
    app.setStreamerMode (true);
    view.refreshConfig();
    view.trackChanged();
    const bool streamerStill = ! view.getAnimatedCover().isOpen() && ! view.isArtworkMoving();
    app.setStreamerMode (false);
    app.engine().stop();
    t.check (offByDefault && on && streamerStill, "vue immersive : désactivées par défaut, cover.webp lu avec l'option, fixe en mode Streamer"_t);
}
