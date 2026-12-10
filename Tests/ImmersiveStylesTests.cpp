// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Immersive view v1.0.0: the 5 styles (Classique, Sonoma, Minimaliste; Solarium and Spectrum Deck in Premium) and the
// portrait variant, the 6 backgrounds (still gradient of the artwork, the user's picture...), the preview cards of
// Réglages › Immersive & Paroles, all rendered off screen.
#include "TestFramework.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Immersive.h"
#include "../Source/Output/CaptureBackend.h"
#include <set>

NX_TEST_SECTION (153, "Vue immersive : 5 styles (Solarium, Spectrum Deck en Premium), portrait, 6 arrière-plans, cartes d'aperçu")
{
    nx::AppController::Options opts;
    opts.dataDir = t.tempDir.getChildFile ("immersive153");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    opts.licensePublicKey = licensefixture::publicKey();
    nx::AppController app (std::move (opts));
    auto setImm = [&app] (const char* key, const juce::String& v)
    {
        auto o = app.settings().get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        o.getDynamicObject()->setProperty (key, v);
        app.settings().set ("immersive", o);
    };

    // Free: a Premium style is kept in the settings but Classique shows; the card invites
    setImm ("layout", "solarium");
    const bool freeFallback = nx::ImmersiveConfig::resolve (app).layout == "split" && app.settings().get ("immersive").getProperty ("layout", {}) == "solarium";
    nx::ImmersivePicker styles (app, nx::ImmersivePicker::Kind::Style);
    styles.setSize (900, nx::ImmersivePicker::idealHeight (nx::ImmersivePicker::Kind::Style));
    const int before = app.getUpsellCount();
    styles.choose (4);                                                     // Spectrum Deck
    const bool invited = app.getUpsellCount() == before + 1 && app.getLastUpsell() == nx::UpsellReason::ImmersiveStyle;
    styles.choose (1);                                                     // Sonoma: free
    t.check (freeFallback && invited && nx::ImmersiveConfig::resolve (app).layout == "centered",
             "Free : Solarium gardé mais Classique affiché, Spectrum Deck invite à Premium, Sonoma choisi"_t);

    juce::String err;
    app.activateLicense (licensefixture::key ("Banc d'essai", "test@nxplayer.local"), err);
    nx::ImmersiveView view (app);
    view.setSize (1280, 720);
    struct Shot { juce::String id; juce::Rectangle<int> art; int variety = 0; };
    std::vector<Shot> shots;
    auto variety = [] (const juce::Image& img)
    {
        std::set<juce::uint32> seen;
        for (int y = 0; y < img.getHeight(); y += 9)
            for (int x = 0; x < img.getWidth(); x += 9) seen.insert (img.getPixelAt (x, y).getARGB() & 0xf0f0f0f0);
        return (int) seen.size();
    };
    for (auto& id : nx::ImmersiveConfig::styleIds())
    {
        setImm ("layout", id);
        view.refreshConfig();
        const auto img = view.createComponentSnapshot (view.getLocalBounds());
        shots.push_back ({ id, view.getArtworkBounds(), variety (img) });
    }
    bool allDrawn = true, distinct = true;
    juce::String diag;
    for (size_t i = 0; i < shots.size(); ++i)
    {
        allDrawn = allDrawn && shots[i].variety > 8 && ! shots[i].art.isEmpty();
        diag << shots[i].id << ":" << shots[i].art.toString() << " ";
        for (size_t j = i + 1; j < shots.size(); ++j) distinct = distinct && shots[i].art != shots[j].art;
    }
    t.check (allDrawn && distinct, "5 styles rendus à 1280 x 720, chacun avec sa place pour la pochette : "_t + diag);

    // portrait: Classique stacks the artwork over the lyrics
    setImm ("layout", "split");
    view.setSize (720, 1280);
    view.refreshConfig();
    const auto art = view.getArtworkBounds();
    t.check (art.getBottom() < 1280 / 2 + 80 && art.getCentreX() > 300 && art.getCentreX() < 420,
             "variante portrait (720 x 1280) : la pochette centrée au-dessus des paroles "_t + art.toString());

    // the backgrounds: each one renders, the still gradient and the user's picture included
    view.setSize (1280, 720);
    auto picture = t.tempDir.getChildFile ("immersive153-bg.jpg");
    {
        juce::Image img (juce::Image::RGB, 800, 500, true);
        {
            juce::Graphics g (img);                   // its own scope: Direct2D (Windows) fills the image when it ends
            g.setGradientFill (juce::ColourGradient (juce::Colours::teal, 0, 0, juce::Colours::crimson, 800, 500, false));
            g.fillAll();
        }
        juce::FileOutputStream out (picture);
        juce::JPEGImageFormat().writeImageToStream (img, out);
    }
    const bool imported = nx::ImmersiveConfig::importBackground (app, picture, err) && nx::ImmersiveConfig::backgroundFile (app).existsAsFile();
    juce::StringArray bgIds;
    for (auto& id : nx::ImmersiveConfig::backgroundIds())
    {
        setImm ("background", id);
        view.refreshConfig();
        const auto img = view.createComponentSnapshot (view.getLocalBounds());
        const auto centre = img.getPixelAt (40, 360);
        if (view.getConfig().background == id && (id == "black" ? centre.getBrightness() < 0.02f : variety (img) > 4)) bgIds.add (id);
    }
    t.check (imported && bgIds.size() == 6, "6 arrière-plans rendus (dont dégradé pochette et image personnalisée copiée dans Backgrounds/) : "_t + bgIds.joinIntoString (", "));

    // the preview cards themselves
    nx::ImmersivePicker backgrounds (app, nx::ImmersivePicker::Kind::Background);
    backgrounds.setSize (1000, 150);
    styles.setSize (1000, 150);
    const auto a = styles.createComponentSnapshot (styles.getLocalBounds()), b = backgrounds.createComponentSnapshot (backgrounds.getLocalBounds());
    backgrounds.choose (1);
    t.check (variety (a) > 12 && variety (b) > 12 && nx::ImmersiveConfig::resolve (app).background == "gradient"
                 && ! styles.cardBounds (4).intersects (styles.cardBounds (3)),
             "cartes d'aperçu des styles et des arrière-plans dessinées, un clic choisit"_t);
}
