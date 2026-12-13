// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Home greets with the profile name (« Bonjour, Léa » / Good morning, Léa), exactly as before without one, and follows a
// change of name at once; the slow motion of a non-square still cover (16:9) never shows an empty edge in the frame.
#include "TestFramework.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/MainComponent.h"
#include "../Source/GUI/Profile.h"
#include "../Source/GUI/AnimatedCover.h"
#include "../Source/Output/CaptureBackend.h"

NX_TEST_SECTION (160, "Accueil : salutation avec le nom du profil (FR / EN, vide, changement) ; mouvement lent d'une pochette 16:9 sans bord vide")
{
    namespace pf = nx::profile;
    const auto lea = juce::String::fromUTF8 ("Léa");
    t.check (pf::greeting (9, lea, false) == juce::String::fromUTF8 ("Bonjour, Léa") && pf::greeting (20, lea, false) == juce::String::fromUTF8 ("Bonsoir, Léa")
                 && pf::greeting (5, lea, false).startsWith ("Bonsoir") && pf::greeting (9, {}, false) == "Bonjour" && pf::greeting (19, "  ", false) == "Bonsoir"
                 && pf::greeting (9, lea, true) == juce::String::fromUTF8 ("Good morning, Léa") && pf::greeting (14, lea, true).startsWith ("Good afternoon")
                 && pf::greeting (23, {}, true) == "Good evening" && pf::greeting (3, {}, true) == "Good evening",
             "salutations : Bonjour / Bonsoir, Good morning / afternoon / evening ; sans nom, ni virgule ni espace"_t);

    nx::AppController::Options opts;
    opts.dataDir = t.tempDir.getChildFile ("greeting160");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    nx::AppController app (std::move (opts));
    auto* main = app.getMainComponent();
    app.navigate ({ nx::PageId::Home });
    const auto plain = main->getListing().title;
    pf::setName (app, lea);
    app.profileChanged();                             // what the profile editor / the assistant call
    const auto named = main->getListing().title;
    pf::setName (app, juce::String::repeatedString ("Maximilien", 8));
    app.profileChanged();
    const auto longName = main->getListing().title;
    pf::setName (app, {});
    app.profileChanged();
    t.check ((plain == "Bonjour" || plain == "Bonsoir") && named == plain + juce::String::fromUTF8 (", Léa") && longName.length() == plain.length() + 2 + 40
                 && main->getListing().title == plain,
             "Accueil : « "_t + named + " » aussitôt le nom changé, 40 caractères au plus (le titre finit par « … » s'il déborde), sans nom : « " + plain + " »");

    // slow motion of a 16:9 cover: every point of the rounded frame stays covered by the picture
    nx::ArtworkView view (app, 300);
    view.shadow = false;
    view.cornerRadius = 18.0f;
    view.setSize (300, 300);
    juce::Image wide (juce::Image::RGB, 640, 360, true);
    {
        juce::Graphics g (wide);                      // its own scope: Direct2D (Windows) fills the image when it ends
        g.fillAll (juce::Colours::red);
    }
    view.overrideImage = wide;
    const float in = 3.0f, k = 18.0f * 0.3f + in;     // just inside the edges, and inside the rounded corners
    const std::vector<juce::Point<float>> probes { { 150, in }, { 150, 300 - in }, { in, 150 }, { 300 - in, 150 },
                                                   { k, k }, { 300 - k, k }, { k, 300 - k }, { 300 - k, 300 - k } };
    int gaps = 0;
    for (double s = 0.0; s < 120.0; s += 1.7)
    {
        view.motion = nx::AnimatedCover::drift (view.getLocalBounds().toFloat(), s);
        const auto img = view.createComponentSnapshot (view.getLocalBounds());
        for (auto p : probes)
        {
            const auto c = img.getPixelAt ((int) p.x, (int) p.y);
            if (c.getAlpha() < 250 || c.getRed() < 200 || c.getGreen() > 60) ++gaps;
        }
    }
    t.check (gaps == 0, "pochette 16:9 en mouvement lent : recadrage centré, aucun bord vide sur 2 min ("_t + juce::String (gaps) + " point(s) vide(s))");
}
