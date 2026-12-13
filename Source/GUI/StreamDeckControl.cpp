// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck, côté application: the snapshot the plugin shows (one JSON property per section), the commands
// it sends and the 10 Hz comparison that pushes a section as soon as it changes (only while a plugin listens).
#include "StreamDeckControl.h"
#include "AppController.h"
#include "../Core/Text.h"
#include "Immersive.h"
#include "AnimatedCover.h"
#include "DspPresets.h"
#include "SleepTimer.h"
#include "../Engine/DeviceProfiles.h"
#include "../DSP/E9ds.h"
#include "../DSP/StageAir.h"
#include "../DSP/ConvolutionFir.h"

namespace nx
{

bool AppController::setStreamDeckEnabled (bool on)
{
    appSettings.set ("streamDeckBridge", on);
    if (! on) { streamDeckBridge->stop(); return true; }
    juce::String err;
    streamDeckSent.clear();
    streamDeckBridge->setState (juce::JSON::toString (buildStreamDeckState(), true));
    if (! streamDeckBridge->start ((int) appSettings.get ("streamDeckPort", 0), streamDeckPairingFile(), err))
    {
        showMessage (err);
        return false;
    }
    if (streamDeckBridge->getPort() != (int) appSettings.get ("streamDeckPort", 0)) appSettings.set ("streamDeckPort", streamDeckBridge->getPort());
    return true;
}

juce::var AppController::buildStreamDeckState()
{
    using namespace streamdeck;
    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    auto section = [root] (const char* name)
    {
        auto* o = new juce::DynamicObject();
        root->setProperty (name, juce::var (o));
        return o;
    };
    auto list = [] (const juce::StringArray& items)
    {
        juce::Array<juce::var> a;
        for (auto& i : items) a.add (i);
        return juce::var (a);
    };
    const bool premium = isPremium();
    const auto settings = eng->getSettings();
    const auto* track = currentTrack();
    const auto plan = eng->getCurrentPlan();
    const auto path = eng->getSignalPath();
    const auto status = eng->getOutputStatus();
    const bool sounding = ! path.nodes.empty();

    auto* bridge = section ("bridge");
    bridge->setProperty ("version", 1);
    bridge->setProperty ("app", "Aura " NX_VERSION);

    section ("license")->setProperty ("edition", premium ? "premium" : "free");

    // Transport & piste
    auto* tr = section ("transport");
    const auto st = eng->getState();
    tr->setProperty ("state", st == PlaybackEngine::State::Playing ? "playing" : st == PlaybackEngine::State::Paused ? "paused" : "stopped");
    tr->setProperty ("title", track != nullptr ? track->title : juce::String());
    tr->setProperty ("artist", track != nullptr ? track->displayArtist() : juce::String());
    tr->setProperty ("album", track != nullptr ? track->album : juce::String());
    tr->setProperty ("shuffle", eng->isShuffle());
    const auto repeat = eng->getRepeat();
    tr->setProperty ("repeat", repeat == PlaybackEngine::Repeat::All ? "all" : repeat == PlaybackEngine::Repeat::One ? "one" : "off");
    tr->setProperty ("isFavorite", track != nullptr && track->favourite);
    tr->setProperty ("canFavorite", track != nullptr && ! externalPlaying && track->id > 0);
    tr->setProperty ("abLoop", eng->isLoopActive() ? "active" : loopPendingA >= 0.0 ? "a_set" : "off");
    tr->setProperty ("loopA", eng->isLoopActive() ? juce::var (eng->getLoopA()) : loopPendingA >= 0.0 ? juce::var (loopPendingA) : juce::var());
    tr->setProperty ("loopB", eng->isLoopActive() ? juce::var (eng->getLoopB()) : juce::var());
    {
        const auto key = track != nullptr ? remoteArtKey (track->artworkKey) : juce::String();
        tr->setProperty ("coverHash", key.isEmpty() ? juce::String() : juce::String::toHexString (key.hashCode64()));
        std::lock_guard<std::mutex> l (streamDeckCoverLock);
        streamDeckCoverKey = key;
    }

    auto* pos = section ("position");
    pos->setProperty ("position", eng->getPositionSeconds());
    pos->setProperty ("duration", eng->getDurationSeconds());
    pos->setProperty ("playing", st == PlaybackEngine::State::Playing);

    // Télémétrie audio: what reaches the DAC
    auto* tel = section ("telemetry");
    const auto& src = plan.source;
    const auto wire = describeWire (plan, status.deviceBits);
    const bool dop = sounding && plan.wire == WireFormat::DoP;
    tel->setProperty ("active", sounding);
    tel->setProperty ("codec", sounding ? src.codec : juce::String());
    tel->setProperty ("sourceSampleRateHz", sounding ? src.sampleRate : 0.0);
    tel->setProperty ("outputSampleRateHz", sounding ? wire.outputRate : 0.0);
    tel->setProperty ("bitDepth", sounding ? wire.bits : 0);
    tel->setProperty ("channels", sounding ? plan.channels : 0);
    tel->setProperty ("streamKind", sounding ? wire.kind : juce::String());
    tel->setProperty ("dsdRate", sounding ? wire.dsdRate : juce::String());
    tel->setProperty ("dsdTransport", sounding ? wire.transport : juce::String ("none"));
    tel->setProperty ("formatBadge", sounding ? wire.badge : juce::String());
    tel->setProperty ("sourceBadge", sounding ? (src.isDsd() ? "DSD" + juce::String (src.dsdMultiple()) : juce::String (src.bitsPerSample) + " / " + khz (src.sampleRate) + " kHz") : juce::String());
    tel->setProperty ("bitPerfect", sounding && path.overall == PathQuality::BitPerfect);
    tel->setProperty ("quality", sounding ? toString (path.overall) : juce::String());
    tel->setProperty ("pathLabel", sounding ? pipelineLabel (plan, toString (path.overall)) : juce::String());
    tel->setProperty ("profileTag", plan.profileTag);
    const bool dspOn = studio->anyActive() || e9dsState->enabled.load() || stageAirState->enabled.load() || convolutionState->isEnabled()
                    || (settings.smartComfort && premium);
    tel->setProperty ("dspActive", dspOn);
    tel->setProperty ("preampDb", dspOn ? juce::var (studio->eqPreampDb.load()) : juce::var (0.0));
    const auto analysis = currentAnalysis();
    tel->setProperty ("truePeakDb", analysis != nullptr && analysis->truePeakDb > -199.0 ? juce::var (analysis->truePeakDb) : juce::var());
    tel->setProperty ("dr", analysis != nullptr && analysis->dr > 0 ? juce::var (analysis->dr) : juce::var());
    tel->setProperty ("truePeakAttenuationDb", eng->getTruePeakAttenuationDb());
    tel->setProperty ("dacName", eng->getDeviceName());
    tel->setProperty ("exclusiveMode", status.open && status.exclusive);
    tel->setProperty ("memoryPlay", settings.memoryPlay);
    tel->setProperty ("inMemory", plan.inMemory);

    // Conversion & suréchantillonnage
    auto* conv = section ("conversion");
    conv->setProperty ("mode", conversionMode (settings));
    conv->setProperty ("modes", list (conversionModes()));
    {
        auto* labels = new juce::DynamicObject();
        for (auto& m : conversionModes()) labels->setProperty (m, conversionLabel (m));
        conv->setProperty ("labels", juce::var (labels));
    }
    conv->setProperty ("available", list (premium ? conversionModes() : juce::StringArray { "native" }));
    conv->setProperty ("dsdHandling", dsdHandling (settings.dsdMode));

    // AURA DSP
    auto* dsp = section ("dsp");
    auto* modules = new juce::DynamicObject();
    auto module = [&] (const char* id, bool on, bool pro, bool available = true)
    {
        auto* m = new juce::DynamicObject();
        m->setProperty ("on", on && (premium || ! pro));
        m->setProperty ("pro", pro);
        m->setProperty ("locked", pro && ! premium);
        m->setProperty ("available", available);
        modules->setProperty (id, juce::var (m));
    };
    module ("headphoneEq", studio->eqActive(), false, studio->hasHeadphone());
    module ("parametricEq", studio->peqActive(), false);
    module ("convolution", convolutionState->isEnabled(), true);
    module ("e9ds", e9dsState->enabled.load(), true);
    module ("smartComfort", settings.smartComfort, true);
    module ("stageAir", stageAirState->enabled.load(), true);
    module ("crossfeed", studio->crossfeed.load(), false);
    module ("autoTruePeak", settings.autoTruePeak, false);
    module ("invertPhase", studio->invertPhase.load(), false);
    module ("dspAutoByDevice", chainPresets->autoByDevice(), true);
    dsp->setProperty ("modules", juce::var (modules));
    dsp->setProperty ("monitorMode", monitorMode (studio->monitor.load()));
    dsp->setProperty ("monitorModes", list ({ "stereo", "mono", "mid", "side" }));
    const auto active = chainPresets->activeId();
    dsp->setProperty ("preset", active);
    dsp->setProperty ("presetName", active.isNotEmpty() ? chainPresets->nameOf (active) : juce::String());
    dsp->setProperty ("dirty", active.isNotEmpty() && chainPresets->isModified());
    {
        juce::Array<juce::var> presets;
        for (auto& item : chainPresets->list())
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", item.id);
            o->setProperty ("name", item.name);
            o->setProperty ("pro", item.id != DspPresets::bitPerfectId);   // named presets: Premium; Bit-Perfect stays free
            presets.add (juce::var (o));
        }
        dsp->setProperty ("presets", presets);
    }

    // ReplayGain
    auto* rg = section ("replayGain");
    const juce::StringArray rgModes { "off", "album", "track", "auto" };
    rg->setProperty ("mode", rgModes[juce::jlimit (0, 3, (int) appSettings.get ("rgMode", 0))]);
    rg->setProperty ("modes", list (rgModes));
    rg->setProperty ("applyToDsd", (bool) appSettings.get ("rgDsd", false));
    rg->setProperty ("appliedGainDb", nullable (eng->getCurrentReplayGainDb()));

    // Volume
    auto* vol = section ("volume");
    const double v = getUserVolume();
    vol->setProperty ("volume", juce::roundToInt (v * 1000.0) / 10.0);
    vol->setProperty ("volumeDb", v >= 0.999 ? juce::var (0.0) : v <= 0.0 ? juce::var() : juce::var (juce::roundToInt (600.0 * std::log10 (v)) / 10.0));
    vol->setProperty ("muted", v <= 0.0);
    vol->setProperty ("bitPerfect", v >= 0.999);
    const bool profileLock = eng->isVolumeLockedByProfile();
    vol->setProperty ("volumeLocked", dop || profileLock);
    vol->setProperty ("lockReason", dop ? "dop" : profileLock ? "dsdDirect" : "");

    // Minuterie de veille
    auto* sl = section ("sleep");
    const auto mode = sleep->getMode();
    sl->setProperty ("active", sleep->isActive());
    sl->setProperty ("mode", mode == SleepTimer::Mode::Duration ? "minutes" : mode == SleepTimer::Mode::Clock ? "clock"
                           : mode == SleepTimer::Mode::EndOfTrack ? "endOfTrack" : mode == SleepTimer::Mode::EndOfAlbum ? "endOfAlbum" : "off");
    sl->setProperty ("remainingSeconds", (mode == SleepTimer::Mode::Duration || mode == SleepTimer::Mode::Clock) ? juce::var (juce::roundToInt (sleep->secondsLeft())) : juce::var());
    sl->setProperty ("durations", list ({ "15", "30", "45", "60" }));

    // Paroles & vues
    auto* views = section ("views");
    views->setProperty ("lyricsVisible", isLyricsVisible());
    views->setProperty ("lyricsOffsetMs", getLyricsOffsetMs());
    views->setProperty ("immersiveActive", isImmersiveOpen());
    const auto imm = ImmersiveConfig::resolve (*this);
    views->setProperty ("immersiveStyle", imm.layout);
    views->setProperty ("immersiveStyles", list (ImmersiveConfig::styleIds()));
    views->setProperty ("studioViewVisible", isStudioViewOpen());
    views->setProperty ("miniPlayerVisible", isMiniPlayerOpen());
    views->setProperty ("animatedCovers", imm.animatedCovers);
    views->setProperty ("animatedCoversBlocked", isStreamerMode());          // Streamer mode: always still
    views->setProperty ("animatedCoverAvailable", track != nullptr && track->source == "local" && juce::File::isAbsolutePath (track->uri)
                                                  && ! AnimatedCover::candidatesFor (juce::File (track->uri)).empty());
    views->setProperty ("streamerMode", isStreamerMode());
    views->setProperty ("window", getMainComponent() != nullptr);

    // Sorties DAC & moteur
    auto* dev = section ("devices");
    {
        const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        if (eng->getDeviceListGeneration() != streamDeckDevicesGen || now - streamDeckDevicesAt > 5.0)
        {
            // the system's list is costly on some drivers (ASIO): at a change, else every 5 s
            streamDeckDevicesGen = eng->getDeviceListGeneration();
            streamDeckDevicesAt = now;
            streamDeckDevices = eng->getDeviceNames();
        }
    }
    dev->setProperty ("list", list (streamDeckDevices));
    dev->setProperty ("active", eng->getDeviceName());
    dev->setProperty ("exclusive", settings.exclusive && premium);
    dev->setProperty ("memoryPlay", settings.memoryPlay);
    const auto family = activeFamily (settings, eng->getDeviceName());
    dev->setProperty ("hardwareFamily", family == DeviceFamily::Merging ? "merging" : family == DeviceFamily::Rme ? "rme" : family == DeviceFamily::Fiio ? "fiio" : "");
    {
        juce::StringArray names;
        for (int i = 0; i < familyProfileCount (family); ++i) names.add (profileName (family, i));
        dev->setProperty ("hardwareProfiles", list (names));
    }
    dev->setProperty ("hardwareProfile", family == DeviceFamily::None ? -1 : familyCurrentProfile (settings, family));
    return rootVar;
}

juce::String AppController::handleStreamDeckCommand (const juce::String& c, const juce::StringPairArray& p)
{
    const auto result = runStreamDeckCommand (c, p);
    streamDeckTick (true);                    // the plugin sees the result at once (and every other client too)
    auto* o = new juce::DynamicObject();
    juce::var answer (o);
    o->setProperty ("status", result.upToFirstOccurrenceOf (":", false, false));
    if (result.contains (":")) o->setProperty ("error", result.fromFirstOccurrenceOf (":", false, false));
    return juce::JSON::toString (answer, true);
}

namespace
{
    /** The next item of a list (dir +1 / -1, wrapping); the first one when `current` is not in it. */
    juce::String cycle (const juce::StringArray& items, const juce::String& current, int dir)
    {
        if (items.isEmpty()) return {};
        const int i = items.indexOf (current);
        if (i < 0) return items[0];
        return items[(i + (dir < 0 ? -1 : 1) + items.size()) % items.size()];
    }

    int direction (const juce::StringPairArray& p) { return p["dir"].getIntValue() < 0 ? -1 : 1; }

    bool truthy (const juce::String& v) { return v == "1" || v.equalsIgnoreCase ("true") || v.equalsIgnoreCase ("on"); }
}

juce::String AppController::runStreamDeckCommand (const juce::String& c, const juce::StringPairArray& p)
{
    using namespace streamdeck;
    const bool premium = isPremium();
    const juce::String ok ("ok"), pro ("premium_required"), locked ("locked"), bad ("bad_request");
    auto* main = getMainComponent();
    const juce::String unavailable ("unavailable");

    // Transport & bibliothèque
    if (c == "playPause") { eng->togglePlayPause(); return ok; }
    if (c == "play")      { eng->play(); return ok; }
    if (c == "pause")     { eng->pause(); return ok; }
    if (c == "stop")      { eng->stop(); return ok; }
    if (c == "next")      { eng->next(); return ok; }
    if (c == "previous")  { eng->previous(); return ok; }
    if (c == "seek")
    {
        if (eng->getCurrentIndex() < 0) return unavailable + ":track";
        const double len = eng->getDurationSeconds();
        double t = p.containsKey ("t") ? p["t"].getDoubleValue() : eng->getPositionSeconds() + p["d"].getDoubleValue();
        t = juce::jmax (0.0, len > 0.0 ? juce::jmin (t, len - 0.5) : t);
        eng->seek (t);
        return ok;
    }
    if (c == "toggleShuffle") { setShuffle (! eng->isShuffle()); return ok; }
    if (c == "cycleRepeat")
    {
        const auto r = eng->getRepeat();
        setRepeat (r == PlaybackEngine::Repeat::Off ? PlaybackEngine::Repeat::All : r == PlaybackEngine::Repeat::All ? PlaybackEngine::Repeat::One : PlaybackEngine::Repeat::Off);
        return ok;
    }
    if (c == "toggleFavorite")
    {
        const auto* t = currentTrack();
        if (t == nullptr || externalPlaying || t->id <= 0) return unavailable + ":track";
        toggleCurrentFavourite();
        return ok;
    }
    if (c == "stepABLoop")  { if (eng->getCurrentIndex() < 0) return unavailable + ":track"; stepLoop(); return ok; }
    if (c == "clearABLoop") { clearLoop(); return ok; }

    // Volume: never written while it is locked (DoP, RME DSD Direct); 0 dB is exactly 1.0 (bit-perfect)
    if (c == "setVolume" || c == "adjustVolume" || c == "toggleMute")
    {
        if (isVolumeLocked()) return locked;
        if (c == "toggleMute") { toggleMute(); return ok; }
        double v = getUserVolume();
        if (c == "setVolume") v = p["v"].getDoubleValue() / 100.0;
        else if (p.containsKey ("db"))
        {
            const double cur = v >= 0.999 ? 0.0 : v <= 0.0 ? -60.0 : 60.0 * std::log10 (v);
            const double db = juce::jmin (0.0, cur + p["db"].getDoubleValue());
            v = db > -0.05 ? 1.0 : std::pow (10.0, db / 60.0);
        }
        else v += p["pct"].getDoubleValue() / 100.0;
        if (v >= 0.999) v = 1.0;
        applyUserVolume (juce::jlimit (0.0, 1.0, v));
        return ok;
    }

    // AURA DSP
    if (c == "toggleDspModule" || c == "setDspModule")
    {
        const auto m = p["module"];
        const juce::StringArray premiumModules { "convolution", "e9ds", "smartComfort", "stageAir", "dspAutoByDevice" };
        const juce::StringArray freeModules { "headphoneEq", "parametricEq", "crossfeed", "autoTruePeak", "invertPhase" };
        if (! premiumModules.contains (m) && ! freeModules.contains (m)) return bad + ":module";
        if (premiumModules.contains (m) && ! premium) return pro;
        const auto state = buildStreamDeckState()["dsp"]["modules"][juce::Identifier (m)];
        const bool on = c == "setDspModule" ? truthy (p["on"]) : ! (bool) state["on"];
        auto& st = *studio;
        if (m == "headphoneEq")
        {
            if (! st.hasHeadphone()) return unavailable + ":headphone";
            setHeadphoneBypass (! on);
        }
        else if (m == "parametricEq") setParametricEq (st.parametricBands(), on, true);
        else if (m == "crossfeed")    setListening (st.monitor.load(), on, st.invertPhase.load());
        else if (m == "invertPhase")  setListening (st.monitor.load(), st.crossfeed.load(), on);
        else if (m == "autoTruePeak") setAutoTruePeak (on, eng->getSettings().truePeakCeilingDb);
        else if (m == "smartComfort") setSmartComfort (on);
        else if (m == "dspAutoByDevice") chainPresets->setAutoByDevice (on);
        else if (m == "e9ds") { auto& e = *e9dsState; setE9ds (on, e.focusHz.load(), e.amountDb.load(), e.mode.load()); }
        else if (m == "stageAir") { auto& a = *stageAirState; setStageAir (on, a.preset.load(), a.intensity.load()); }
        else if (m == "convolution")
        {
            auto id = convolutionState->filterId();
            if (id.isEmpty()) id = appSettings.get ("convolution").getProperty ("filter", "").toString();
            if (on && id.isEmpty()) return unavailable + ":filter";
            setConvolutionState (on, id, convolutionState->trimDb());
        }
        return ok;
    }
    if (c == "setMonitorMode" || c == "cycleMonitorMode")
    {
        const juce::StringArray modes { "stereo", "mono", "mid", "side" };
        const auto cur = monitorMode (studio->monitor.load());
        const auto next = c == "setMonitorMode" ? p["mode"] : cycle (modes, cur, direction (p));
        if (! modes.contains (next)) return bad + ":mode";
        setListening ((StudioToolsState::Monitor) modes.indexOf (next), studio->crossfeed.load(), studio->invertPhase.load());
        return ok;
    }
    if (c == "activateBitPerfect") { chainPresets->load (DspPresets::bitPerfectId); return ok; }
    if (c == "applyDspPreset" || c == "cycleDspPreset")
    {
        juce::StringArray ids, names;
        for (auto& item : chainPresets->list()) { ids.add (item.id); names.add (item.name); }
        juce::String id;
        if (c == "applyDspPreset")
        {
            id = p["id"].isNotEmpty() ? p["id"] : ids[names.indexOf (p["name"])];
            if (! ids.contains (id)) return bad + ":preset";
        }
        else
        {
            if (! premium) return pro;                 // named presets: Premium (Bit-Perfect has its own command)
            id = cycle (ids, chainPresets->activeId(), direction (p));
        }
        if (id != DspPresets::bitPerfectId && ! premium) return pro;
        if (id.isNotEmpty()) chainPresets->load (id);
        return ok;
    }

    // Moteur, conversion & DAC
    if (c == "setConversionMode" || c == "cycleConversionMode")
    {
        const auto modes = conversionModes();
        auto settings = eng->getSettings();
        const auto mode = c == "setConversionMode" ? p["mode"] : cycle (premium ? modes : juce::StringArray { "native" }, conversionMode (settings), direction (p));
        if (! modes.contains (mode)) return bad + ":mode";
        if (mode != "native" && ! premium) return pro;
        settings.upsampleToDxd = mode == "dxd";
        settings.pcmToDsd = mode == "xzAutomatic" ? EngineSettings::xzAutomatic : mode.startsWith ("dsd") ? mode.substring (3).getIntValue() : 0;
        eng->setSettings (settings);
        applyEngineSettings();
        return ok;
    }
    if (c == "setOutputDevice" || c == "cycleOutputDevice")
    {
        const auto names = eng->getDeviceNames();
        const auto name = c == "setOutputDevice" ? p["name"] : cycle (names, eng->getDeviceName(), direction (p));
        if (! names.contains (name)) return unavailable + ":device";
        if (name != eng->getDeviceName()) selectDevice (name);
        return ok;
    }
    if (c == "toggleExclusiveMode")
    {
        if (! premium) return pro;
        auto settings = eng->getSettings();
        settings.exclusive = ! settings.exclusive;
        eng->setSettings (settings);
        applyEngineSettings();
        return ok;
    }
    if (c == "toggleMemoryPlay")
    {
        auto settings = eng->getSettings();
        settings.memoryPlay = ! settings.memoryPlay;
        eng->setSettings (settings, false);
        applyEngineSettings();
        return ok;
    }
    if (c == "setHardwareProfile" || c == "cycleHardwareProfile")
    {
        if (! premium) return pro;
        auto settings = eng->getSettings();
        const auto family = activeFamily (settings, eng->getDeviceName());
        const int n = familyProfileCount (family);
        if (family == DeviceFamily::None || n == 0) return unavailable + ":profile";
        const int i = c == "setHardwareProfile" ? p["i"].getIntValue() : (familyCurrentProfile (settings, family) + direction (p) + n) % n;
        if (i < 0 || i >= n) return bad + ":profile";
        familySetProfile (settings, family, i);
        eng->setSettings (settings);
        applyEngineSettings();
        return ok;
    }
    if (c == "setDsdHandling")
    {
        if (! premium) return pro;
        const juce::StringArray ids { "auto", "native", "dop", "dxd" };
        if (! ids.contains (p["mode"])) return bad + ":mode";
        auto settings = eng->getSettings();
        settings.dsdMode = (DsdMode) ids.indexOf (p["mode"]);
        eng->setSettings (settings);
        applyEngineSettings();
        return ok;
    }

    // ReplayGain
    if (c == "setReplayGainMode" || c == "cycleReplayGainMode")
    {
        const juce::StringArray modes { "off", "album", "track", "auto" };
        const auto cur = modes[juce::jlimit (0, 3, (int) appSettings.get ("rgMode", 0))];
        const auto mode = c == "setReplayGainMode" ? p["mode"] : cycle (modes, cur, direction (p));
        if (! modes.contains (mode)) return bad + ":mode";
        appSettings.set ("rgMode", modes.indexOf (mode));
        applyReplayGain();
        return ok;
    }
    if (c == "toggleReplayGainDsd")
    {
        appSettings.set ("rgDsd", ! (bool) appSettings.get ("rgDsd", false));
        applyReplayGain();
        return ok;
    }

    // Minuterie de veille
    if (c == "setSleepTimer" || c == "cycleSleepTimer" || c == "adjustSleepTimer")
    {
        if (c == "adjustSleepTimer")
        {
            const int delta = p["minutes"].getIntValue();
            const int left = sleep->getMode() == SleepTimer::Mode::Duration ? (int) std::ceil (sleep->secondsLeft() / 60.0) : 0;
            const int next = juce::jlimit (0, 720, left + delta);
            if (next <= 0) sleep->cancel();
            else sleep->startMinutes (next);
            return ok;
        }
        juce::String value = p["value"];
        if (c == "cycleSleepTimer")
        {
            // off -> 15 -> 30 -> 45 -> 60 -> off (a timer set otherwise starts the cycle again at 15)
            const int left = sleep->getMode() == SleepTimer::Mode::Duration ? (int) std::ceil (sleep->secondsLeft() / 60.0) : -1;
            value = left < 0 ? "15" : left <= 15 ? "30" : left <= 30 ? "45" : left <= 45 ? "60" : "off";
        }
        if (value == "off") sleep->cancel();
        else if (value == "endOfTrack") { if (eng->getCurrentIndex() < 0) return unavailable + ":track"; sleep->startEndOfTrack(); }
        else if (value == "endOfAlbum") { if (eng->getCurrentIndex() < 0) return unavailable + ":track"; sleep->startEndOfAlbum(); }
        else if (value.getIntValue() > 0) sleep->startMinutes (juce::jlimit (1, 720, value.getIntValue()));
        else return bad + ":value";
        return ok;
    }

    // Paroles & vues
    if (c == "adjustLyricsOffset" || c == "resetLyricsOffset")
    {
        if (currentTrack() == nullptr) return unavailable + ":track";
        nudgeLyricsOffset (c == "resetLyricsOffset" ? 0 : juce::jlimit (-5000, 5000, p["ms"].getIntValue()));
        return ok;
    }
    if (c == "toggleAnimatedCovers" || c == "setImmersiveStyle" || c == "cycleImmersiveStyle")
    {
        auto o = appSettings.get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        if (c == "toggleAnimatedCovers" && isStreamerMode()) return unavailable + ":streamer";
        if (c == "toggleAnimatedCovers") o.getDynamicObject()->setProperty ("animatedCovers", ! (bool) o.getProperty ("animatedCovers", false));
        else
        {
            juce::StringArray styles;
            for (auto& id : ImmersiveConfig::styleIds()) if (premium || ! ImmersiveConfig::isPremiumStyle (id)) styles.add (id);
            const auto style = c == "setImmersiveStyle" ? p["style"] : cycle (styles, ImmersiveConfig::resolve (*this).layout, direction (p));
            if (! ImmersiveConfig::styleIds().contains (style)) return bad + ":style";
            if (! styles.contains (style)) return pro;
            o.getDynamicObject()->setProperty ("layout", style);
        }
        appSettings.set ("immersive", o);
        return ok;
    }
    if (c == "toggleStreamerMode") { setStreamerMode (! isStreamerMode()); return ok; }
    if (c == "toggleStudioView" && ! premium) return pro;
    if (main == nullptr && (c == "toggleLyrics" || c == "toggleImmersive" || c == "toggleStudioView" || c == "toggleMiniPlayer"))
        return unavailable + ":window";
    if (c == "toggleLyrics")     { toggleLyrics(); return ok; }
    if (c == "toggleImmersive")  { setImmersive (! isImmersiveOpen()); return ok; }
    if (c == "toggleStudioView") { toggleStudioView(); return ok; }
    if (c == "toggleMiniPlayer") { toggleMiniPlayer(); return ok; }

    if (c == "ping") return ok;
    return bad + ":command";
}

void AppController::streamDeckTick (bool force)
{
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    lastStreamDeckTick = now;
    if (! streamDeckBridge->isRunning()) return;
    ++streamDeckTicks;
    const auto state = buildStreamDeckState();
    streamDeckBridge->setState (juce::JSON::toString (state, true));
    auto* patch = new juce::DynamicObject();
    juce::var patchVar (patch);
    if (auto* o = state.getDynamicObject())
        for (auto& p : o->getProperties())
        {
            const auto name = p.name.toString();
            const auto json = juce::JSON::toString (p.value, true);
            auto& sent = streamDeckSent[name];
            if (json == sent) continue;
            if (name == "position" && ! force && sent.isNotEmpty())
            {
                // the position runs on its own: once a second (the plugin interpolates), at once after a jump / pause
                const auto old = juce::JSON::parse (sent);
                const double expected = (double) old.getProperty ("position", 0.0) + ((bool) old.getProperty ("playing", false) ? now - lastStreamDeckPosition : 0.0);
                const bool jumped = std::abs ((double) p.value.getProperty ("position", 0.0) - expected) > 1.0
                                 || (bool) p.value.getProperty ("playing", false) != (bool) old.getProperty ("playing", false)
                                 || (double) p.value.getProperty ("duration", 0.0) != (double) old.getProperty ("duration", 0.0);
                if (! jumped && now - lastStreamDeckPosition < 1.0) continue;
            }
            if (name == "position") lastStreamDeckPosition = now;
            sent = json;
            patch->setProperty (p.name, p.value);
        }
    if (! patch->getProperties().isEmpty()) streamDeckBridge->publish ("patch", juce::JSON::toString (patchVar, true));
}

} // namespace nx
