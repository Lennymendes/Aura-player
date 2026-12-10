// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck, the snapshot: the wire badge (PCM, DXD 352,8 / 384 kHz, DSD DoP / native), the conversion axis
// (XZ Automatic...), every section of a live snapshot, a change pushed at the next 10 Hz comparison, and no work at all without a plugin.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/GUI/AppController.h"
#include "../Source/GUI/StreamDeckControl.h"
#include "../Source/Output/CaptureBackend.h"

namespace
{
    nx::PlaybackPlan planOf (nx::WireFormat wire, double deviceRate, double srcRate, int srcBits, bool dsdSource, nx::PlaybackPlan::Conversion c)
    {
        nx::PlaybackPlan p;
        p.wire = wire;
        p.deviceRate = deviceRate;
        p.source.sampleRate = srcRate;
        p.source.bitsPerSample = dsdSource ? 1 : srcBits;
        p.source.kind = dsdSource ? nx::SampleKind::Dsd : nx::SampleKind::PcmInt;
        p.conversion = c;
        return p;
    }

    /** The data of the last "event: <name>" in an SSE text, parsed. */
    juce::var lastEvent (const juce::String& text, const juce::String& name)
    {
        const auto at = text.lastIndexOf ("event: " + name + "\n");
        if (at < 0) return {};
        return juce::JSON::parse (text.substring (at).fromFirstOccurrenceOf ("data: ", false, false).upToFirstOccurrenceOf ("\n", false, false));
    }
}

NX_TEST_SECTION (157, "Pont Stream Deck, instantané : badges PCM / DXD 384 kHz / DSD DoP, axe de conversion, sections, changement poussé aussitôt")
{
    using nx::PlaybackPlan;
    const auto pcm = nx::streamdeck::describeWire (planOf (nx::WireFormat::Pcm, 96000.0, 96000.0, 24, false, PlaybackPlan::Conversion::None), 24);
    const auto dxd384 = nx::streamdeck::describeWire (planOf (nx::WireFormat::Pcm, 384000.0, 48000.0, 16, false, PlaybackPlan::Conversion::Resample), 24);
    const auto dxd352 = nx::streamdeck::describeWire (planOf (nx::WireFormat::Pcm, 352800.0, 2822400.0, 1, true, PlaybackPlan::Conversion::DsdToPcm), 32);
    const auto dop256 = nx::streamdeck::describeWire (planOf (nx::WireFormat::DoP, 705600.0, 11289600.0, 1, true, PlaybackPlan::Conversion::None), 24);
    const auto nat128 = nx::streamdeck::describeWire (planOf (nx::WireFormat::NativeDsd, 5644800.0, 44100.0, 16, false, PlaybackPlan::Conversion::PcmToDsd), 0);
    t.check (pcm.badge == "24 / 96 kHz" && pcm.kind == "PCM" && dxd384.badge == "DXD 384 kHz" && dxd384.kind == "DXD" && dxd384.bits == 24
                 && dxd352.badge == "DXD 352,8 kHz" && dop256.badge == "DSD256 DoP" && dop256.transport == "DoP" && dop256.outputRate == 11289600.0
                 && nat128.badge == "DSD128" && nat128.transport == "native" && nat128.dsdRate == "DSD128",
             "badges : 24 / 96 kHz, DXD 384 kHz, DXD 352,8 kHz, DSD256 DoP, DSD128 natif"_t);

    nx::EngineSettings s;
    juce::StringArray modes;
    modes.add (nx::streamdeck::conversionMode (s));
    s.upsampleToDxd = true;   modes.add (nx::streamdeck::conversionMode (s));
    s.pcmToDsd = nx::EngineSettings::xzAutomatic; modes.add (nx::streamdeck::conversionMode (s));
    s.pcmToDsd = 256;         modes.add (nx::streamdeck::conversionMode (s));
    t.check (modes.joinIntoString (",") == "native,dxd,xzAutomatic,dsd256" && nx::streamdeck::conversionLabel ("xzAutomatic") == "XZ Automatic"
                 && nx::streamdeck::conversionLabel ("dsd128") == "PCM -> DSD128",
             "axe de conversion : Natif, DXD, XZ Automatic, PCM -> DSD64 / 128 / 256 (noms réels du moteur)"_t);

    // live, in Free
    auto dir = t.tempDir.getChildFile ("streamdeck157");
    dir.createDirectory();
    auto wav = dir.getChildFile ("01 Piste.wav");
    nxtest::writeWavInts (wav, std::vector<int32_t> (44100 * 2 * 20, 500), 2, 44100.0, 16, 16, false);
    nx::AppController::Options opts;
    opts.dataDir = dir.getChildFile ("data");
    opts.dataDir.createDirectory();
    opts.resourcesDir = nx::AppController::defaultResourcesDir();
    opts.createWindow = false;
    auto backend = std::make_unique<nx::CaptureBackend>();
    auto* dac = backend.get();
    opts.backend = std::move (backend);
    nx::AppController app (std::move (opts));
    auto pump = [&] (int ms)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (juce::Time::getMillisecondCounter() < end)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
            app.engine().serviceMessageThread();
            if (dac->isRunning()) dac->pump (256);
        }
    };
    const bool on = app.setStreamDeckEnabled (true) && app.streamDeckPairingFile().existsAsFile();
    nx::TrackInfo tr;
    tr.source = "local";
    tr.uri = tr.externalId = wav.getFullPathName();
    tr.title = "Piste";
    tr.duration = 20.0;
    app.playTracks ({ tr }, 0);
    for (int i = 0; i < 100 && app.engine().getSignalPath().nodes.empty(); ++i) pump (20);
    pump (300);
    t.check (on && app.getStreamDeckTickCount() == 0, "aucun plugin connecté : aucune comparaison (0 % processeur)"_t);

    const auto snap = app.buildStreamDeckState();
    juce::StringArray sections;
    if (auto* o = snap.getDynamicObject()) for (auto& p : o->getProperties()) sections.add (p.name.toString());
    const auto tel = snap["telemetry"];
    t.check (sections.joinIntoString (",") == "bridge,license,transport,position,telemetry,conversion,dsp,replayGain,volume,sleep,views,devices"
                 && tel["formatBadge"].toString().endsWith (" / 44,1 kHz") && (bool) tel["bitPerfect"] == (tel["quality"].toString() == "Bit-perfect")
                 && tel["streamKind"].toString() == "PCM"
                 && tel["dsdTransport"].toString() == "none" && snap["transport"]["title"].toString() == "Piste"
                 && snap["license"]["edition"].toString() == "free" && snap["conversion"]["available"].size() == 1
                 && (bool) snap["dsp"]["modules"]["e9ds"]["locked"] && ! (bool) snap["dsp"]["modules"]["crossfeed"]["locked"]
                 && snap["volume"]["volumeDb"].isDouble() && (double) snap["volume"]["volumeDb"] == 0.0 && ! (bool) snap["volume"]["volumeLocked"]
                 && snap["devices"]["list"].size() >= 1,
             "instantané complet en lecture PCM 16 / 44,1 kHz (Free) : "_t + sections.joinIntoString (", ") + " · " + tel["formatBadge"].toString()
                 + " · " + juce::JSON::toString (tel, true) + " · volume " + juce::JSON::toString (snap["volume"], true));

    // a plugin connects: the snapshot at once, then a toggle made in Aura arrives as a patch at the next 10 Hz comparison
    juce::StreamingSocket sock;
    const bool connected = sock.connect ("127.0.0.1", app.streamDeck().getPort(), 2000);
    const juce::String req = "GET /api/streamdeck/events HTTP/1.1\r\nHost: 127.0.0.1\r\nAuthorization: Bearer " + app.streamDeck().getToken() + "\r\n\r\n";
    sock.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8());
    juce::String received;
    auto readFor = [&] (int ms, std::function<bool()> done)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        char buf[8192];
        while (! done() && juce::Time::getMillisecondCounter() < end)
        {
            pump (5);
            while (sock.waitUntilReady (true, 0) == 1)
            {
                const int n = sock.read (buf, sizeof (buf), false);
                if (n <= 0) break;
                received += juce::String::fromUTF8 (buf, n);
            }
        }
    };
    readFor (3000, [&] { return received.contains ("event: state"); });
    readFor (1000, [&] { return app.getStreamDeckTickCount() > 3; });
    const int ticksWithClient = app.getStreamDeckTickCount();
    received.clear();
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto& st = app.studioTools();
    app.setListening (st.monitor.load(), true, st.invertPhase.load());
    double pushedMs = -1.0;
    readFor (2000, [&]
    {
        const auto patch = lastEvent (received, "patch");
        if ((bool) patch["dsp"]["modules"]["crossfeed"]["on"]) { pushedMs = juce::Time::getMillisecondCounterHiRes() - t0; return true; }
        return false;
    });
    t.check (connected && ticksWithClient > 3 && pushedMs >= 0.0 && pushedMs < 250.0,
             "Smart Crossfeed activé dans Aura : poussé au plugin en "_t + juce::String (pushedMs, 1) + " ms (comparaison à 10 Hz ; < 250 ms sur la CI)");

    // the plugin leaves: the comparison stops
    sock.close();
    pump (4000);                               // the next writes (position, once a second) fail: the place is freed
    const int afterClose = app.getStreamDeckTickCount();
    pump (600);
    t.check (app.streamDeck().getClientCount() == 0 && app.getStreamDeckTickCount() == afterClose, "plugin parti : place libérée, plus aucune comparaison"_t);
    app.engine().stop();
    app.setStreamDeckEnabled (false);
    t.check (! app.streamDeckPairingFile().exists(), "pont désactivé : streamdeck.json supprimé"_t);
}
