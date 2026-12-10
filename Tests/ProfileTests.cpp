// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// The local profile: display name, the 8 built-in avatars, an imported photo (cropped square, 256 px, kept in
// <data>/Avatar), a file that is not an image refused, the profile step of the assistant and Réglages › Profil.
#include "TestFramework.h"
#include <juce_cryptography/juce_cryptography.h>
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Profile.h"
#include "../Source/GUI/Onboarding.h"
#include "../Source/GUI/Pages.h"
#include "../Source/Output/CaptureBackend.h"

NX_TEST_SECTION (152, "Profil : nom, 8 avatars intégrés, photo importée (256 px), refus d'un faux fichier, étape de l'assistant, Réglages › Profil")
{
    nx::AppController::Options opts;
    opts.dataDir = t.tempDir.getChildFile ("profile152");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    opts.licensePublicKey = licensefixture::publicKey();
    nx::AppController app (std::move (opts));
    namespace pf = nx::profile;

    const bool emptyAtFirst = ! pf::isSet (app) && pf::name (app).isEmpty() && pf::avatar (app).isEmpty();
    pf::setName (app, juce::String::fromUTF8 ("  Léa  "));
    pf::setBuiltin (app, 5);
    const bool named = pf::name (app) == juce::String::fromUTF8 ("Léa") && pf::avatar (app) == "builtin:5" && pf::isSet (app);
    t.check (emptyAtFirst && named, "profil vide au départ ; nom (espaces retirés) et avatar intégré enregistrés"_t);

    // the 8 built-in avatars: each one drawn, all different
    juce::StringArray prints;
    for (int i = 0; i < pf::numBuiltins; ++i)
    {
        juce::Image img (juce::Image::ARGB, 64, 64, true);
        {
            juce::Graphics g (img);                   // its own scope: Direct2D (Windows) fills the image when it ends
            pf::drawBuiltin (g, i, { 0.0f, 0.0f, 64.0f, 64.0f }, juce::Colour (0xff7c5cff), juce::Colour (0xff00d4ff));
        }
        juce::MemoryOutputStream png;
        juce::PNGImageFormat().writeImageToStream (img, png);
        prints.addIfNotAlreadyThere (juce::MD5 (png.getMemoryBlock()).toHexString());
    }
    t.check (prints.size() == pf::numBuiltins, "8 avatars intégrés dessinés, tous différents (onde, vinyle, spectre, prisme…)"_t);

    // an imported photo: a 600 x 300 JPEG becomes a 256 x 256 PNG in Avatar/, the original untouched
    auto photo = t.tempDir.getChildFile ("profile152-photo.jpg");
    {
        juce::Image img (juce::Image::RGB, 600, 300, true);
        {
            juce::Graphics g (img);
            g.fillAll (juce::Colours::orange);
            g.setColour (juce::Colours::navy);
            g.fillEllipse (200.0f, 50.0f, 200.0f, 200.0f);
        }
        juce::FileOutputStream out (photo);
        juce::JPEGImageFormat().writeImageToStream (img, out);
    }
    const auto photoSize = photo.getSize();
    juce::String error;
    const bool imported = pf::importAvatar (app, photo, error);
    const auto saved = juce::ImageFileFormat::loadFrom (pf::avatarFile (app));
    const bool square = imported && pf::avatar (app) == "file" && saved.getWidth() == 256 && saved.getHeight() == 256
                        && pf::avatarFile (app).getParentDirectory().getFileName() == "Avatar" && photo.getSize() == photoSize
                        && saved.getPixelAt (128, 128).getBlue() > 80;           // the centre of the circle kept
    auto fake = t.tempDir.getChildFile ("profile152-fake.png");
    fake.replaceWithText ("not an image");
    juce::String fakeError;
    const bool refused = ! pf::importAvatar (app, fake, fakeError) && fakeError.isNotEmpty() && pf::avatar (app) == "file";
    t.check (square && refused, "photo importée : carrée 256 px dans Avatar/, original intact ; un faux .png refusé avec un message"_t);

    // the assistant's profile step and Réglages › Profil
    nx::OnboardingWizard wizard (app);
    wizard.setSize (1280, 800);
    wizard.setStep (4);
    auto& ed = wizard.profileEditor;
    const auto tile = ed.tileBounds (2);
    ed.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), tile.getCentre().toFloat(), {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                  &ed, &ed, juce::Time::getCurrentTime(), tile.getCentre().toFloat(), juce::Time::getCurrentTime(), 1, false));
    const bool stepOk = nx::OnboardingWizard::numSteps == 5 && wizard.getStep() == 4 && ed.isVisible() && pf::avatar (app) == "builtin:2";
    nx::SettingsPage page (app);
    page.setSize (1000, 800);
    page.setTab ("profil");
    const bool inSettings = page.rowLabels().contains ("# " + "Profil"_t);
    const auto snapshot = ed.createComponentSnapshot (ed.getLocalBounds());
    pf::clear (app);
    pf::setName (app, {});
    t.check (stepOk && inSettings && snapshot.isValid() && ! pf::isSet (app) && ! pf::avatarFile (app).exists(),
             "assistant : étape 5 « Votre profil » (avatar choisi d'un clic), Réglages › Profil, profil retiré proprement"_t);
}
