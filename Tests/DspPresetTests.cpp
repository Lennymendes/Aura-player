// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// AURA DSP chain presets, through the real application on a virtual DAC: a whole chain switched while playing 384 kHz
// (EQ casque + EQ paramétrique + crossfeed + E9DS + Stage Air -> FIR + Mid solo + polarité -> Bit-Perfect) with no
// allocation, no click, no NaN and a preamp that never rises before the FIR has faded; Bit-Perfect bit-identical,
// community DSP plug-ins included; a preset whose FIR filter was deleted; the state kept across a restart; PCM -> DSD.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "LicenseFixture.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/DspPresets.h"
#include "../Source/Output/CaptureBackend.h"
#include "../Source/DSP/FilterDesign.h"
#include "../Source/DSP/E9ds.h"
#include "../Source/DSP/StageAir.h"
#include "../Source/DSP/ConvolutionFir.h"

extern thread_local bool nxtest_countAllocations;
extern std::atomic<long> nxtest_allocationCount;

namespace
{
    using nxtest::sinePcm;
    using nxtest::writeWav;
}

namespace
{
    struct PresetRig
    {
        nx::CaptureBackend* dac = nullptr;
        std::unique_ptr<nx::AppController> app;

        PresetRig (const juce::File& dataDir, std::function<void (nx::CaptureBackend&)> configure = {})
        {
            nx::AppController::Options opts;
            opts.dataDir = dataDir;
            opts.dataDir.createDirectory();
            opts.resourcesDir = nx::AppController::defaultResourcesDir();
            opts.createWindow = false;
            auto cap = std::make_unique<nx::CaptureBackend>();
            if (configure) configure (*cap);
            dac = cap.get();
            opts.backend = std::move (cap);
            opts.licensePublicKey = licensefixture::publicKey();
            app = std::make_unique<nx::AppController> (std::move (opts));
            juce::String e;
            app->activateLicense (licensefixture::key ("Banc d'essai", "test@nxplayer.local"), e);   // 384 kHz, PCM -> DSD
        }

        /** Plays `seconds` of the stream: the message loop runs (FIR curve, preamp release), the DAC is pulled in blocks
            of 512 frames, rendering with the allocation counter on. perBlock sees each rendered block. */
        void play (double seconds, std::function<void()> perBlock = {})
        {
            const double rate = dac->config.sampleRate > 0 ? dac->config.sampleRate : 384000.0;
            const bool dsd = dac->config.wire == nx::WireFormat::NativeDsd;
            const int frames = dsd ? 2048 : 512;                     // DSD: bytes per channel
            const double perPump = dsd ? frames * 8.0 / rate : frames / rate;
            const auto t0 = juce::Time::getMillisecondCounter();
            for (double done = 0.0; done < seconds && juce::Time::getMillisecondCounter() - t0 < 60000;)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
                app->engine().serviceMessageThread();
                if (! dac->isRunning()) { juce::Thread::sleep (1); continue; }
                // the decoder keeps ahead of what is pulled (PCM -> DSD with a FIR runs well under real time on CI)
                const size_t need = (size_t) frames * (size_t) juce::jmax (1, dac->config.numChannels) * (dsd ? 4u : 16u);
                for (int w = 0; w < 2000 && app->engine().isDecoderBusy() && app->engine().getBufferedBytes() < need; ++w) juce::Thread::sleep (1);
                dac->renderFlag = &nxtest_countAllocations;
                dac->pump (frames);
                dac->renderFlag = nullptr;
                done += perPump;
                if (perBlock) perBlock();
            }
        }
    };

    std::vector<double> peakIr (double f, double gainDb, double fs, int len)
    {
        const nx::hpeq::Band band { nx::hpeq::BandType::Peak, f, gainDb, 1.0 };
        nx::hpeq::Coeffs c[4];
        nx::hpeq::sections (&band, 1, fs, c, 4);
        std::vector<double> h ((size_t) len);
        double z1 = 0.0, z2 = 0.0;
        for (int i = 0; i < len; ++i)
        {
            const double x = i == 0 ? 1.0 : 0.0, y = c[0].b0 * x + z1;
            z1 = c[0].b1 * x - c[0].a1 * y + z2;
            z2 = c[0].b2 * x - c[0].a2 * y;
            h[(size_t) i] = y;
        }
        return h;
    }

    juce::var obj (std::initializer_list<std::pair<const char*, juce::var>> props)
    {
        auto* o = new juce::DynamicObject();
        for (auto& [k, v] : props) o->setProperty (k, v);
        return juce::var (o);
    }

    void put (juce::var& state, const char* stage, const char* key, const juce::var& v)
    {
        if (auto* o = state.getProperty (stage, {}).getDynamicObject()) o->setProperty (key, v);
    }
}

NX_TEST_SECTION (139, "Préréglages AURA DSP : chaîne entière basculée sans clic en 384 kHz et PCM → DSD, Bit-Perfect complet, filtre FIR supprimé, persistance")
{
    const double fs = 384000.0;
    auto dir = t.tempDir.getChildFile ("presets139");
    dir.createDirectory();
    // 1 kHz at 384 kHz: 384 samples a period exactly, so a bit-perfect stretch matches the source at some phase
    const auto pcm = sinePcm ((int) fs * 6, 2, 24, fs, 1000.0, 0.25);
    const auto music = dir.getChildFile ("sine384.wav");
    writeWav (music, &pcm, nullptr, 2, fs, 24, 24, false);
    // a +4 dB peak at 1 kHz as a 384 kHz FIR (the preamp has to make room for it)
    const auto ir = peakIr (1000.0, 4.0, fs, 20000);
    std::vector<double> irStereo;
    for (double v : ir) { irStereo.push_back (v); irStereo.push_back (v); }
    const auto firWav = dir.getChildFile ("peak1k.wav");
    writeWav (firWav, nullptr, &irStereo, 2, fs, 64, 64, true);

    juce::var fullChain, firChain, beforeRestart;
    {
        PresetRig rig (dir.getChildFile ("data"));
        auto& app = *rig.app;
        nx::FirLibrary::Entry entry;
        juce::String err;
        const bool imported = app.firLibrary().import (firWav, entry, err);
        juce::String pluginId;
        for (auto& d : app.plugins().getDspPlugins()) if (d.error.isEmpty()) { pluginId = d.id; break; }
        if (pluginId.isNotEmpty()) app.plugins().setDspPluginEnabled (pluginId, true);    // Bit-Perfect must switch it off

        app.openFiles ({ music.getFullPathName() });
        nxtest_allocationCount = 0;
        double prev = 0.0, maxStep = 0.0, maxAmp = 0.0;
        bool clean = true;
        size_t from = 0;
        auto watch = [&]
        {
            const auto& c = rig.dac->capturedInt;
            for (size_t i = from; i + 1 < c.size(); i += 2)
            {
                clean = clean && c[i] != INT32_MIN && c[i] != INT32_MAX;          // a NaN or a clip shows as the rails
                const double v = c[i] / 2147483648.0;
                maxStep = std::max (maxStep, std::abs (v - prev));
                maxAmp = std::max (maxAmp, std::abs (v));
                prev = v;
            }
            from = c.size() - c.size() % 2;
        };
        rig.play (0.3, watch);
        const bool playing384 = rig.dac->isRunning() && rig.dac->config.sampleRate == fs;

        // 1. the whole chain at once: headphone profile (an OPRA copy), parametric EQ, crossfeed, E9DS, Stage Air, headroom
        fullChain = app.captureDspState();
        put (fullChain, "headphoneEq", "preset", "");
        put (fullChain, "headphoneEq", "bypass", false);
        put (fullChain, "headphoneEq", "opra", obj ({ { "id", "test:cans::eq" }, { "name", "Cans" }, { "maker", "Test" }, { "preamp", -3.0 },
                                                       { "bands", juce::Array<juce::var> { obj ({ { "type", "peak" }, { "freq", 3000.0 }, { "gain", 5.0 }, { "q", 1.0 } }) } } }));
        auto bands = nx::hpeq::flatParametric();
        bands[3] = { nx::hpeq::BandType::Peak, 1000.0, 6.0, 1.0 };
        put (fullChain, "parametricEq", "enabled", true);
        put (fullChain, "parametricEq", "bands", nx::AppController::bandsToVar (bands.data(), bands.count));
        put (fullChain, "listening", "crossfeed", true);
        put (fullChain, "e9ds", "enabled", true);
        put (fullChain, "stageAir", "enabled", true);
        put (fullChain, "engine", "autoTruePeak", true);
        put (fullChain, "engine", "smartComfort", true);
        const auto m1 = app.applyDspState (fullChain);
        rig.play (0.4, watch);
        auto& st = app.studioTools();
        const bool full = m1.isEmpty() && st.eqActive() && st.peqActive() && st.crossfeed.load() && app.e9ds().enabled.load() && app.stageAir().enabled.load()
                          && app.engine().getSettings().autoTruePeak && app.engine().getSettings().smartComfort;
        const double preampFull = st.eqPreampDb.load();

        // 2. -> the FIR alone, Mid solo and polarity: the preamp may not rise until the FIR has faded in
        firChain = nx::DspPresets::allStagesOff (fullChain);
        put (firChain, "convolution", "enabled", true);
        put (firChain, "convolution", "filter", entry.id);
        put (firChain, "listening", "monitor", 2);
        put (firChain, "listening", "invertPhase", true);
        const auto m2 = app.applyDspState (firChain);
        double highest = st.eqPreampDb.load();
        bool heldUntilSettled = true;
        rig.play (1.5, [&]
        {
            watch();
            if (! app.convolution().settled()) heldUntilSettled = heldUntilSettled && st.eqPreampDb.load() <= preampFull + 1e-9;
            highest = std::max (highest, st.eqPreampDb.load());
        });
        const bool firOn = imported && m2.isEmpty() && app.convolution().status().active && st.firActive() && ! st.eqActive() && ! st.peqActive()
                           && st.monitor.load() == nx::StudioToolsState::Monitor::MidSolo && st.invertPhase.load() && ! app.stageAir().enabled.load();
        const double preampFir = st.eqPreampDb.load();

        // 3. Bit-Perfect: every stage off, the FIR, Stage Air and the DSP plug-in too; then the stream is the file's
        const auto m3 = app.applyBitPerfect();
        rig.play (0.6, watch);
        bool pluginsOff = true;
        for (auto& d : app.plugins().getDspPlugins()) pluginsOff = pluginsOff && ! d.enabled;
        const bool allOff = ! st.anyActive() && ! app.e9ds().enabled.load() && ! app.stageAir().enabled.load() && ! app.convolution().isEnabled()
                            && ! app.engine().getSettings().autoTruePeak && ! app.engine().getSettings().smartComfort && pluginsOff
                            && (pluginId.isEmpty() || m3.contains (app.plugins().getDspPlugins().front().name));
        const auto& c = rig.dac->capturedInt;
        const size_t tail = 2 * 384 * 100;                                     // the last 0,1 s
        bool bitPerfect = c.size() > tail + 2;
        if (bitPerfect)
        {
            const size_t start = c.size() - tail - c.size() % 2;
            int phase = -1;
            for (int k = 0; k < 384 && phase < 0; ++k)
                if (c[start] == pcm[(size_t) k * 2] && c[start + 1] == pcm[(size_t) k * 2 + 1] && c[start + 2] == pcm[(size_t) (k + 1) * 2]) phase = k;
            bitPerfect = phase >= 0;
            for (size_t i = 0; bitPerfect && i < tail; i += 2)
            {
                const size_t s = ((size_t) phase + i / 2) % 384;
                bitPerfect = c[start + i] == pcm[s * 2] && c[start + i + 1] == pcm[s * 2 + 1];
            }
        }
        // a 1 kHz sine of amplitude A moves at most 2 pi f A / fs per sample; a click goes far past that
        const double sineStep = 2.0 * juce::MathConstants<double>::pi * 1000.0 * maxAmp / fs;
        t.check (playing384 && full && firOn && allOff && bitPerfect && clean && nxtest_allocationCount.load() == 0 && maxStep < sineStep * 1.5
                     && heldUntilSettled && highest <= std::max (preampFull, preampFir) + 1e-9,
                 "en lecture 384 kHz : EQ casque + EQ paramétrique + crossfeed + E9DS + Stage Air, puis FIR + Mid solo + polarité, puis Bit-Perfect (Stage Air, FIR et plug-in DSP coupés) : "_t
                     + "0 allocation (" + juce::String (nxtest_allocationCount.load()) + "), aucun NaN, pas de clic (pas max "_t + juce::String (maxStep, 6)
                     + " pour " + juce::String (sineStep, 6) + "), préampli tenu pendant le fondu FIR ("_t + juce::String (preampFull, 2) + " → "
                     + juce::String (preampFir, 2) + " dB), puis identique au fichier bit à bit ["_t + juce::String ((int) playing384) + juce::String ((int) full)
                     + juce::String ((int) firOn) + juce::String ((int) allOff) + juce::String ((int) bitPerfect) + juce::String ((int) clean)
                     + juce::String ((int) heldUntilSettled) + "] " + m3.replaceCharacter ('\n', ' '));

        // 4. a preset whose FIR filter was deleted since: the rest applies, the FIR stays off and out of the preamp
        auto ghost = firChain;
        put (ghost, "convolution", "filter", "filtre-supprime");
        const auto m4 = app.applyDspState (ghost);
        app.engine().pause();
        rig.play (0.05);
        t.check (m4.isNotEmpty() && ! app.convolution().isEnabled() && ! st.firActive() && st.monitor.load() == nx::StudioToolsState::Monitor::MidSolo
                     && st.invertPhase.load() && st.eqPreampDb.load() == 0.0,
                 "préréglage dont le filtre FIR a été supprimé : le reste est appliqué, la FIR reste coupée sans préampli fantôme, message : "_t + m4);

        // 5. listening (Mono / Mid / Side, crossfeed, polarity) is saved like the rest: the same chain after a restart
        app.applyDspState (fullChain);
        put (fullChain, "listening", "monitor", 3);
        app.applyDspState (fullChain);
        beforeRestart = app.captureDspState();
    }
    {
        PresetRig again (dir.getChildFile ("data"));
        const auto after = again.app->captureDspState();
        t.check (juce::JSON::toString (after, true) == juce::JSON::toString (beforeRestart, true)
                     && again.app->studioTools().monitor.load() == nx::StudioToolsState::Monitor::SideSolo && again.app->studioTools().crossfeed.load(),
                 "redémarrage : la chaîne entière revient à l'identique, écoute Solo Side et crossfeed compris"_t);
    }

    // 6. PCM -> DSD (the processing on the decoder, ahead of the DAC): the same switches, one plan, no reopening
    {
        PresetRig rig (dir.getChildFile ("dataDsd"), [] (nx::CaptureBackend& c) { c.capabilities.nativeDsdRates = { 2822400.0 }; c.record = false; });
        auto& app = *rig.app;
        auto s = app.engine().getSettings();
        s.pcmToDsd = 64;
        app.engine().setSettings (s);
        nx::FirLibrary::Entry entry;
        juce::String err;
        app.firLibrary().import (firWav, entry, err);
        app.openFiles ({ music.getFullPathName() });
        rig.play (0.2);
        const bool dsd = rig.dac->isRunning() && rig.dac->config.wire == nx::WireFormat::NativeDsd && app.engine().getCurrentPlan().remodulates();
        const int opens = rig.dac->opens;
        auto chain = fullChain;
        put (chain, "convolution", "enabled", false);
        app.applyDspState (chain);
        rig.play (0.3);
        auto fir = firChain;
        put (fir, "convolution", "filter", entry.id);
        app.applyDspState (fir);
        rig.play (0.5);
        app.applyBitPerfect();
        rig.play (0.3);
        t.check (dsd && rig.dac->isRunning() && rig.dac->opens == opens && app.engine().getCurrentPlan().remodulates() && app.engine().getLastError().isEmpty(),
                 "PCM → DSD64 : chaîne entière, FIR, puis Bit-Perfect en lecture, sans rouvrir le DAC ni erreur ["_t + juce::String ((int) dsd)
                     + juce::String (rig.dac->opens - opens) + "] " + app.engine().getLastError());
    }
}

NX_TEST_SECTION (140, "Préréglages AURA DSP : bibliothèque (enregistrer, modifié *, renommer, dupliquer, supprimer, import / export .json), ancien profil et redémarrage")
{
    auto data = t.tempDir.getChildFile ("presets140");
    data.createDirectory();
    // a profile from before the chain presets: its live settings and its parametric EQ presets must come through as they are
    data.getChildFile ("settings.json").replaceWithText (R"({ "parametricEq": { "enabled": true, "bands": [ { "type": "peak", "freq": 100.0, "gain": 3.0, "q": 0.7 } ] },
        "e9ds": { "enabled": true, "focus": 9000.0, "amount": 4.0, "mode": 1 },
        "peqPresets": { "Ancien": [ { "type": "peak", "freq": 2000.0, "gain": -2.0, "q": 1.0 } ] } })");
    juce::String soireeId;
    juce::var soireeState;
    {
        PresetRig rig (data);
        auto& app = *rig.app;
        auto& p = app.dspPresets();
        const bool legacy = app.studioTools().peqActive() && app.e9ds().enabled.load() && app.e9ds().mode.load() == 1
                            && app.getParametricPresetNames().contains ("Ancien") && p.activeId().isEmpty() && ! p.isModified();

        // save as: the current chain becomes a preset, active, not modified
        soireeId = p.saveAs (juce::String::fromUTF8 ("Soirée"));
        const bool saved = p.exists (soireeId) && p.activeId() == soireeId && ! p.isModified() && p.nameOf (soireeId) == "Soirée";
        soireeState = p.stateOf (soireeId);
        // a setting changed: modified, the preset itself untouched until "Enregistrer"
        app.setStageAir (true, 1, 0.5);
        const bool modified = p.isModified() && ! (bool) p.stateOf (soireeId).getProperty ("stageAir", {}).getProperty ("enabled", false);
        const bool savedAgain = p.save() && ! p.isModified() && (bool) p.stateOf (soireeId).getProperty ("stageAir", {}).getProperty ("enabled", false);
        soireeState = p.stateOf (soireeId);
        // a built-in preset is never overwritten nor deleted; loading it is active, unmodified
        p.load (nx::DspPresets::safeEarId);
        const bool builtIn = ! p.save() && ! p.remove (nx::DspPresets::safeEarId) && p.activeId() == nx::DspPresets::safeEarId && ! p.isModified()
                             && app.engine().getSettings().smartComfort && ! app.stageAir().enabled.load() && ! app.studioTools().peqActive();
        // names stay unique; rename, duplicate, delete
        const auto twin = p.saveAs (juce::String::fromUTF8 ("soirée"));
        const bool unique = p.nameOf (twin) == "soirée (2)";
        const bool renamed = p.rename (twin, "Nuit") && p.nameOf (twin) == "Nuit" && ! p.rename (nx::DspPresets::bitPerfectId, "X");
        const auto copy = p.duplicate (nx::DspPresets::bitPerfectId);
        const bool duplicated = copy.isNotEmpty() && ! (bool) p.stateOf (copy).getProperty ("convolution", {}).getProperty ("enabled", true)
                                && p.nameOf (copy) == p.nameOf (nx::DspPresets::bitPerfectId) + " " + "(copie)"_t;
        const bool removed = p.remove (twin) && ! p.exists (twin) && p.activeId().isEmpty();
        t.check (legacy && saved && modified && savedAgain && builtIn && unique && renamed && duplicated && removed,
                 "ancien profil repris tel quel (EQ paramétrique, E9DS, presets « peqPresets »), enregistrer sous, modifié (*) sans écraser, enregistrer, intégrés protégés, noms uniques, renommer, dupliquer, supprimer ["_t
                     + juce::String ((int) legacy) + juce::String ((int) saved) + juce::String ((int) modified) + juce::String ((int) savedAgain) + juce::String ((int) builtIn)
                     + juce::String ((int) unique) + juce::String ((int) renamed) + juce::String ((int) duplicated) + juce::String ((int) removed) + "]");

        // export / import: the same chain back; a foreign or tampered file is refused or bounded
        const auto file = t.tempDir.getChildFile ("soiree.json");
        const bool exported = p.exportTo (soireeId, file);
        juce::String err;
        const auto imported = p.importFrom (file, err);
        const bool same = imported.isNotEmpty() && juce::JSON::toString (p.stateOf (imported), true) == juce::JSON::toString (nx::DspPresets::sanitize (soireeState), true)
                          && p.nameOf (imported) == "Soirée (2)";
        auto bad = t.tempDir.getChildFile ("bad.json");
        bad.replaceWithText (R"({ "hello": 1 })");
        juce::String badErr;
        const bool refused = p.importFrom (bad, badErr).isEmpty() && badErr.isNotEmpty();
        auto evil = t.tempDir.getChildFile ("evil.json");
        evil.replaceWithText (R"({ "format": "aura-dsp-preset", "version": 1, "name": "Boost", "state": { "evil": 1,
            "parametricEq": { "enabled": true, "bands": [ { "type": "peak", "freq": 1000.0, "gain": 99.0, "q": 1.0, "script": "x" } ] } } })");
        juce::String evilErr;
        const auto e = p.importFrom (evil, evilErr);
        const auto eb = p.stateOf (e).getProperty ("parametricEq", {}).getProperty ("bands", {})[0];
        const bool bounded = e.isNotEmpty() && ! p.stateOf (e).hasProperty ("evil") && (double) eb.getProperty ("gain", 0.0) == 30.0 && ! eb.hasProperty ("script");
        p.load (soireeId);
        t.check (exported && same && refused && bounded && p.activeId() == soireeId && ! p.isModified(),
                 "export puis import .json : la même chaîne ; fichier étranger refusé ("_t + badErr + "), clés inconnues retirées et valeurs bornées"_t);
    }
    {
        // restart: presets, the active one, no "*" (the chain restored is the one loaded), the old EQ presets kept
        PresetRig again (data);
        auto& p = again.app->dspPresets();
        t.check (p.exists (soireeId) && p.activeId() == soireeId && ! p.isModified() && again.app->stageAir().enabled.load()
                     && again.app->getParametricPresetNames().contains ("Ancien"),
                 "redémarrage : préréglages et préréglage actif conservés, aucun « * » parasite, presets de l'EQ paramétrique intacts"_t);
    }
}

NX_TEST_SECTION (141, "Préréglages AURA DSP par sortie : liaison, changement de port USB (2- / (2)), identifiant système, option coupée, sortie non liée, DAC rebranché")
{
    const bool names = nx::DspPresets::normaliseDeviceName ("Haut-parleurs (2- FiiO KA17)") == "haut-parleurs (fiio ka17)"
                       && nx::DspPresets::normaliseDeviceName ("2- FiiO KA17") == "fiio ka17" && nx::DspPresets::normaliseDeviceName ("FiiO KA17 (2)") == "fiio ka17"
                       && nx::DspPresets::normaliseDeviceName ("Speakers (Realtek(R) Audio)") == "speakers (realtek(r) audio)";
    const auto data = t.tempDir.getChildFile ("presets141");
    juce::String salonId, casqueId;
    {
        PresetRig rig (data, [] (nx::CaptureBackend& c) { c.name = "Casque USB"; });
        rig.dac->setOtherDevices ({ "Haut-parleurs (FiiO KA17)", "Enceintes", "Autre DAC" }, { { "Enceintes", "{uid-enceintes}" } });
        auto& app = *rig.app;
        auto& p = app.dspPresets();
        app.setStageAir (true, 1, 0.8);
        salonId = p.saveAs ("Salon");
        app.setStageAir (false, 1, 0.8);
        app.setListening (nx::StudioToolsState::Monitor::Stereo, true, false);
        casqueId = p.saveAs ("Casque");
        p.link ("Haut-parleurs (FiiO KA17)", {}, salonId);
        p.link ("Casque USB", {}, casqueId);
        p.link ("Enceintes", app.engine().getDeviceStableId ("Enceintes"), salonId);

        app.selectDevice ("Haut-parleurs (FiiO KA17)");
        const bool toSalon = p.activeId() == salonId && app.stageAir().enabled.load() && ! app.studioTools().crossfeed.load();
        app.selectDevice ("Casque USB");
        const bool toCasque = p.activeId() == casqueId && ! app.stageAir().enabled.load() && app.studioTools().crossfeed.load();
        // the DAC on another USB port: Windows numbers it, the link still holds
        rig.dac->setOtherDevices ({ "Haut-parleurs (2- FiiO KA17)", "Enceintes Salon" }, { { "Enceintes Salon", "{uid-enceintes}" } });
        app.selectDevice ("Haut-parleurs (2- FiiO KA17)");
        const bool movedPort = p.activeId() == salonId;
        app.selectDevice ("Casque USB");
        // renamed, same system id: the id decides
        app.selectDevice ("Enceintes Salon");
        const bool byId = p.activeId() == salonId;
        // unsaved changes: the linked preset loads anyway, the message says what was dropped
        app.setListening (nx::StudioToolsState::Monitor::Mono, false, false);
        const bool dirty = p.isModified();
        const auto note = p.deviceChanged ("Casque USB", {});
        const bool dropped = dirty && p.activeId() == casqueId && note.contains ("Salon") && ! p.isModified();
        // an output with no link keeps the chain; the option off: nothing loads by itself
        rig.dac->setOtherDevices ({ "Autre DAC", "Haut-parleurs (FiiO KA17)" });
        app.selectDevice ("Autre DAC");
        const bool kept = p.activeId() == casqueId && app.studioTools().crossfeed.load();
        p.setAutoByDevice (false);
        app.selectDevice ("Haut-parleurs (FiiO KA17)");
        const bool optionOff = p.activeId() == casqueId && ! app.stageAir().enabled.load();
        p.setAutoByDevice (true);
        // a deleted preset takes its links with it
        const auto temp = p.saveAs ("Temp");
        p.link ("Autre DAC", {}, temp);
        p.remove (temp);
        const bool linkGone = p.linkedPreset ("Autre DAC", {}).isEmpty();
        // the Signal Path names the preset and its DAC
        app.selectDevice ("Casque USB");
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1300);
        const auto label = app.engine().withChainLabel ({});
        const bool signalPath = label.contains ("Casque") && label.contains ("Casque USB");
        t.check (names && toSalon && toCasque && movedPort && byId && dropped && kept && optionOff && linkGone && signalPath,
                 "liaison par sortie : chargement au choix de la sortie, même DAC sur un autre port (« 2- », « (2) »), identifiant système prioritaire, modifications abandonnées dites, sortie non liée = chaîne gardée, option coupée respectée ["_t
                     + juce::String ((int) names) + juce::String ((int) toSalon) + juce::String ((int) toCasque) + juce::String ((int) movedPort) + juce::String ((int) byId)
                     + juce::String ((int) dropped) + juce::String ((int) kept) + juce::String ((int) optionOff) + juce::String ((int) linkGone) + juce::String ((int) signalPath)
                     + "] " + label + " · " + note.replaceCharacter ('\n', ' '));
    }
    {
        // the chosen DAC is absent at launch: watched (listed by the device thread, never the interface) until it is back,
        // then chosen again with its linked preset
        auto settings = juce::JSON::parse (data.getChildFile ("settings.json"));
        settings.getDynamicObject()->setProperty ("device", "DAC USB");
        juce::Array<juce::var> links;
        auto* l = new juce::DynamicObject();
        l->setProperty ("device", "DAC USB");
        l->setProperty ("stableId", "");
        l->setProperty ("preset", salonId);
        links.add (juce::var (l));
        settings.getDynamicObject()->setProperty ("dspDeviceLinks", links);
        data.getChildFile ("settings.json").replaceWithText (juce::JSON::toString (settings));
        PresetRig rig (data, [] (nx::CaptureBackend& c) { c.name = "Casque USB"; c.deviceThread = true; });
        auto& app = *rig.app;
        auto pump = [&] (int ms) { const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
                                   while (juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil (20); };
        pump (500);
        const bool absent = app.engine().getDeviceName() == "Casque USB";
        rig.dac->setOtherDevices ({ "DAC USB" });
        for (int i = 0; i < 40 && app.engine().getDeviceName() != "DAC USB"; ++i) pump (200);
        pump (300);
        t.check (absent && app.engine().getDeviceName() == "DAC USB" && app.dspPresets().activeId() == salonId && app.stageAir().enabled.load(),
                 "DAC choisi absent au lancement puis rebranché : retrouvé par le fil du DAC, choisi de nouveau, son préréglage lié chargé"_t);
    }
}
