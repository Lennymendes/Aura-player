// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// v1.0.0 editions: in Aura Free the Premium stages (FIR, E9DS / Smart Ear Comfort, Stage Air) run switched off with their
// saved settings untouched, the named presets and the profiles per DAC invite to Premium while the built-in Bit-Perfect
// stays one click away, NAS / Studio View / DXD upsampling / PCM -> DSD invite too; a test key turns everything back on
// exactly as it was, and removing it switches it off again without losing anything.
#include "TestFramework.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/DspPresets.h"
#include "../Source/Output/CaptureBackend.h"
#include "../Source/DSP/E9ds.h"
#include "../Source/DSP/StageAir.h"
#include "../Source/DSP/ConvolutionFir.h"
#include "../Source/Engine/PlaybackPlan.h"

NX_TEST_SECTION (150, "Éditions Free / Premium v1.0.0 : étages Premium contournés sans perte, Bit-Perfect libre, invitations, clé de test")
{
    // a profile saved by Premium: E9DS, Stage Air, a FIR filter, Smart Ear Comfort and DXD upsampling all on
    auto dir = t.tempDir.getChildFile ("edition150");
    dir.createDirectory();
    {
        auto* root = new juce::DynamicObject();
        auto obj = [] (std::initializer_list<std::pair<const char*, juce::var>> kv)
        {
            auto* o = new juce::DynamicObject();
            for (auto& p : kv) o->setProperty (p.first, p.second);
            return juce::var (o);
        };
        root->setProperty ("onboardingDone", true);
        root->setProperty ("e9ds", obj ({ { "enabled", true }, { "focus", 7000.0 }, { "amount", 5.0 }, { "mode", 0 } }));
        root->setProperty ("stageAir", obj ({ { "enabled", true }, { "preset", 2 }, { "intensity", 0.8 } }));
        root->setProperty ("convolution", obj ({ { "enabled", true }, { "filter", "room-a" }, { "trimDb", -1.0 } }));
        dir.getChildFile ("settings.json").replaceWithText (juce::JSON::toString (juce::var (root)));
    }
    nx::AppController::Options opts;
    opts.dataDir = dir;
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    opts.backend = std::make_unique<nx::CaptureBackend>();
    opts.licensePublicKey = licensefixture::publicKey();
    nx::AppController app (std::move (opts));
    auto saved = [&app] (const char* key) { return (bool) app.settings().get (key).getProperty ("enabled", false); };

    // 1. Free: the Premium stages are off, their saved settings untouched
    const bool freeOff = ! app.isPremium() && app.engine().getSettings().freeEdition && ! app.e9ds().enabled.load()
                         && ! app.stageAir().enabled.load() && ! app.convolution().isEnabled()
                         && saved ("e9ds") && saved ("stageAir") && saved ("convolution")
                         && std::abs (app.e9ds().focusHz.load() - 7000.0) < 1e-9;
    t.check (freeOff, "Free : FIR, E9DS et Stage Air contournés, leurs réglages enregistrés intacts"_t);

    // 2. Free: switching a Premium stage on invites, changes nothing; Bit-Perfect works, a named preset invites
    const int before = app.getUpsellCount();
    app.setE9ds (true, 7000.0, 5.0, 0);
    const bool e9Invite = app.getUpsellCount() == before + 1 && app.getLastUpsell() == nx::UpsellReason::DspPremium && ! app.e9ds().enabled.load();
    app.setSmartComfort (true);
    const bool smartInvite = ! app.engine().getSettings().smartComfort && app.getLastUpsell() == nx::UpsellReason::DspPremium;
    const int beforePreset = app.getUpsellCount();
    app.dspPresets().load (nx::DspPresets::safeEarId);
    const bool presetInvite = app.getUpsellCount() == beforePreset + 1 && app.dspPresets().saveAs ("Mine").isEmpty()
                              && saved ("e9ds") && saved ("stageAir") && saved ("convolution");
    t.check (e9Invite && smartInvite && presetInvite,
             "Free : un étage Premium invite sans rien changer, un préréglage nommé invite "_t
             + juce::String ((int) e9Invite) + juce::String ((int) smartInvite) + juce::String ((int) presetInvite));

    // 3. Free: Studio View, NAS, DXD upsampling and PCM -> DSD are Premium; the plan ignores what Free cannot play
    app.showStudioView();
    const bool studioInvite = app.getLastUpsell() == nx::UpsellReason::StudioView;
    app.navigate ({ nx::PageId::Source, "upnp", {} });
    const bool nasInvite = app.getLastUpsell() == nx::UpsellReason::Nas;
    nx::EngineSettings s;
    s.freeEdition = true;
    s.upsampleToDxd = true;
    s.pcmToDsd = 128;
    nx::StreamFormat f;
    f.sampleRate = 96000.0; f.bitsPerSample = 24; f.codec = "FLAC";
    nx::DeviceCapabilities caps;
    caps.sampleRates = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0 };
    caps.nativeDsdRates = { 2822400.0, 5644800.0, 11289600.0 };
    const auto freePlan = nx::makePlan (f, caps, s);
    s.freeEdition = false;
    const auto premiumPlan = nx::makePlan (f, caps, s);
    t.check (studioInvite && nasInvite && freePlan.deviceRate <= 192000.0 && freePlan.wire == nx::WireFormat::Pcm
                 && (premiumPlan.deviceRate > 192000.0 || premiumPlan.wire != nx::WireFormat::Pcm),
             "Free : Studio View et NAS invitent ; ni DXD ni PCM -> DSD dans le plan (Premium : oui)"_t);

    // 4. a test key: everything back exactly as saved; removed again: off, still saved
    juce::String err;
    const bool on = app.activateLicense (licensefixture::key ("Banc d'essai", "test@nxplayer.local"), err);
    const bool restored = on && app.isPremium() && app.e9ds().enabled.load() && app.stageAir().enabled.load()
                          && app.convolution().isEnabled() && app.convolution().filterId() == "room-a"
                          && app.stageAir().preset.load() == 2 && ! app.engine().getSettings().freeEdition;
    const int beforePremium = app.getUpsellCount();
    app.setE9ds (true, 7000.0, 5.0, 0);
    app.showStudioView();
    const bool saveFree = app.dspPresets().saveAs ("Mine").isNotEmpty();   // (loading Safe Ear would switch every stage off)
    const bool noInvite = saveFree && app.getUpsellCount() == beforePremium;
    app.deactivateLicense();
    const bool offAgain = ! app.isPremium() && ! app.e9ds().enabled.load() && ! app.convolution().isEnabled() && saved ("e9ds") && saved ("convolution");
    t.check (restored && noInvite && offAgain,
             "clé de test : tout revient tel qu'enregistré ; retirée : de nouveau contourné, rien de perdu "_t
             + juce::String ((int) restored) + juce::String ((int) noInvite) + juce::String ((int) offAgain) + " " + err);

    // 5. Free: the built-in Bit-Perfect works without an invitation (everything off, by the user's choice)
    const int beforeBp = app.getUpsellCount();
    app.dspPresets().load (nx::DspPresets::bitPerfectId);
    t.check (app.getUpsellCount() == beforeBp && app.dspPresets().activeId() == nx::DspPresets::bitPerfectId && ! app.e9ds().enabled.load()
                 && ! app.stageAir().enabled.load() && ! app.convolution().isEnabled() && ! app.engine().getSettings().smartComfort,
             "Free : le préréglage intégré Bit-Perfect reste libre (tout coupé, sans invitation)"_t);
}
