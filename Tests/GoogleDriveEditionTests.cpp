// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google Drive is Premium: in Aura Free the page, a Drive track and the sync invite (like the NAS) and nothing is sent to
// Google; with a test key the page opens without an invitation. The provider is there, named « Google Drive » for the
// Signal Path and the sidebar.
#include "TestFramework.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/Providers/GoogleDriveProvider.h"
#include "../Source/Output/CaptureBackend.h"

NX_TEST_SECTION (166, "Google Drive, éditions : Premium (invitation en Free comme le NAS, aucune synchronisation), page ouverte avec une clé")
{
    auto dir = t.tempDir.getChildFile ("gdrive166");
    dir.deleteRecursively();
    dir.createDirectory();
    dir.getChildFile ("settings.json").replaceWithText (R"({"onboardingDone":true})");
    nx::AppController::Options opts;
    opts.dataDir = dir;
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    opts.licensePublicKey = licensefixture::publicKey();
    nx::AppController app (std::move (opts));

    auto* drive = app.googleDrive();
    t.check (drive != nullptr && drive->getDisplayName() == "Google Drive" && drive->getCache().getMaxBytes() == (4ll << 30),
             "fournisseur Google Drive présent, cache de 4 Go par défaut"_t);
    if (drive == nullptr) return;
    // signed in with one folder chosen (as after a sign-in): Free must still send nothing
    auto& creds = app.providers().getCredentials();
    creds.set ("gdrive", "client_id", "cid");
    creds.set ("gdrive", "client_secret", "GOCSPX-x");
    creds.set ("gdrive", "refresh_token", "1//r");
    drive->setFolders ({ { "folder", "Musique" } });

    const int before = app.getUpsellCount();
    app.navigate ({ nx::PageId::Source, "gdrive", {} });
    const bool pageInvite = app.getUpsellCount() == before + 1 && app.getLastUpsell() == nx::UpsellReason::GoogleDrive;
    nx::TrackInfo tr;
    tr.source = "gdrive";
    tr.externalId = "abc";
    tr.uri = "gdrive:abc/1000/1";
    tr.title = "Drive";
    tr.sampleRate = 44100.0;
    tr.bitsPerSample = 16;
    app.playTracks ({ tr }, 0);
    const bool playInvite = app.getLastUpsell() == nx::UpsellReason::GoogleDrive && app.engine().getQueue().empty();
    app.syncGoogleDrive();
    t.check (pageInvite && playInvite && ! app.isGoogleDriveSyncing(),
             "Free : page et piste Drive invitent à Premium, aucune synchronisation lancée"_t);

    drive->setFolders ({});                         // nothing to sync once Premium (the test never reaches Google)
    juce::String err;
    const bool on = app.activateLicense (licensefixture::key ("Banc d'essai", "test@nxplayer.local"), err);
    const int beforePremium = app.getUpsellCount();
    app.navigate ({ nx::PageId::Source, "gdrive", {} });
    t.check (on && app.getUpsellCount() == beforePremium, "Premium : la page Google Drive s'ouvre sans invitation"_t);
    app.deactivateLicense();
}
