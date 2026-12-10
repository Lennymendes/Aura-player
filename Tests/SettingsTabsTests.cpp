// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Settings in 6 tabs (v1.0.0): every row of the settings in exactly one tab, every section listed in the map, the tab ids
// of earlier versions redirected, and online lyrics on for a new profile only.
#include "TestFramework.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/Pages.h"
#include "../Source/Output/CaptureBackend.h"

namespace
{
    std::unique_ptr<nx::AppController> makeApp (const juce::File& dir)
    {
        nx::AppController::Options opts;
        opts.dataDir = dir;
        opts.dataDir.createDirectory();
        opts.resourcesDir = nx::AppController::defaultResourcesDir();
        opts.createWindow = false;
        opts.backend = std::make_unique<nx::CaptureBackend>();
        opts.licensePublicKey = licensefixture::publicKey();
        return std::make_unique<nx::AppController> (std::move (opts));
    }
}

NX_TEST_SECTION (151, "Réglages en 6 onglets : chaque réglage une fois et une seule, anciens onglets redirigés, LRCLIB pour un nouveau profil")
{
    auto dir = t.tempDir.getChildFile ("settings151");
    const bool fresh = ! dir.getChildFile ("settings.json").exists();
    auto app = makeApp (dir);
    nx::SettingsPage page (*app);
    page.setSize (1000, 800);

    page.setTab ("*");
    juce::StringArray all, unmapped;
    for (auto& l : page.rowLabels())
    {
        if (l.startsWith ("# ")) { if (nx::SettingsPage::tabOfSection (l.substring (2)).isEmpty()) unmapped.add (l); }
        else all.add (l);
    }
    juce::StringArray seen, perTab;
    bool emptyTab = false;
    for (auto& id : nx::SettingsPage::tabIds())
    {
        page.setTab (id);
        int n = 0;
        for (auto& l : page.rowLabels()) if (! l.startsWith ("# ")) { seen.add (l); ++n; }
        emptyTab = emptyTab || n == 0;
        perTab.add (id + " " + juce::String (n));
    }
    auto sorted = [] (juce::StringArray a) { a.sort (false); return a; };
    t.check (nx::SettingsPage::tabIds().size() == 6 && ! emptyTab && unmapped.isEmpty() && sorted (all) == sorted (seen),
             "6 onglets, chaque ligne de réglage dans un onglet et un seul ("_t + juce::String (all.size()) + " lignes : "
                 + perTab.joinIntoString (", ") + ")" + (unmapped.isEmpty() ? juce::String() : " · sections hors carte : " + unmapped.joinIntoString (", ")));

    // where a few settings went
    auto tabOf = [&page] (const juce::String& label)
    {
        for (auto& id : nx::SettingsPage::tabIds())
        {
            page.setTab (id);
            for (auto& l : page.rowLabels()) if (l.startsWith (label)) return id;
        }
        return juce::String();
    };
    const bool placed = tabOf ("Langue / Language") == "profil" && tabOf ("Pilote"_t) == "audio" && tabOf ("Memory Play"_t) == "lecture"
                        && tabOf ("Mode ReplayGain"_t) == "lecture" && tabOf ("Auto-Headroom True Peak"_t) == "lecture"
                        && tabOf ("Disposition de la vue immersive"_t) == "immersive" && tabOf ("Rechercher automatiquement en ligne"_t) == "immersive"
                        && tabOf ("Ajouter un dossier"_t) == "bibliotheque" && tabOf ("Discord Rich Presence"_t) == "apropos"
                        && tabOf ("Mode Streamer / Gaming"_t) == "apropos" && tabOf ("Fréquence de sortie"_t) == "audio";
    t.check (placed, "réglages à leur place : langue (Profil), pilote (Audio), Memory Play / ReplayGain / Auto-Headroom (Lecture), "
                     "vue immersive / LRCLIB (Immersive), dossiers (Bibliothèque), Discord / Streamer (Intégrations)"_t);

    const bool redirected = nx::SettingsPage::canonicalTab ("interface") == "profil" && nx::SettingsPage::canonicalTab ("remote") == "bibliotheque"
                            && nx::SettingsPage::canonicalTab ("outils") == "lecture" && nx::SettingsPage::canonicalTab ("integrations") == "apropos"
                            && nx::SettingsPage::canonicalTab ("audio") == "audio" && nx::SettingsPage::canonicalTab ("apropos") == "apropos";
    page.setTab ("interface");
    t.check (redirected && page.getTab() == "profil", "anciens identifiants d'onglet redirigés (interface, remote, outils, integrations)"_t);

    // online lyrics: on for a new profile, an existing profile without the key keeps it off
    auto old = t.tempDir.getChildFile ("settings151-old");
    old.createDirectory();
    old.getChildFile ("settings.json").replaceWithText ("{\"onboardingDone\": true, \"language\": \"fr\"}");
    auto previous = makeApp (old);
    t.check (fresh && (bool) app->settings().get ("lyricsOnlineAuto", false) && ! (bool) previous->settings().get ("lyricsOnlineAuto", false),
             "LRCLIB activé par défaut pour un nouveau profil, inchangé pour un profil existant"_t);
}
