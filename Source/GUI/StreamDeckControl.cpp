// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck, côté application: the snapshot the plugin shows (one JSON property per section), the commands
// it sends and the 10 Hz comparison that pushes a section as soon as it changes (only while a plugin listens).
#include "StreamDeckControl.h"
#include "AppController.h"
#include "../Core/Text.h"
#include "Immersive.h"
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

juce::String AppController::handleStreamDeckCommand (const juce::String& c, const juce::StringPairArray&)
{
    if (c == "ping") return R"({"status":"ok"})";
    return R"({"status":"bad_request","error":"command"})";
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
