// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Linux: MPRIS2 on the session bus as a desktop sees it (a second connection reads Aura's properties and drives it),
// the cover as a file whose name changes with each picture, the volume lock respected, the sleep inhibition, and
// nothing breaking without a session bus (headless). The CI runs the bench under dbus-run-session (NX_EXPECT_DBUS=1).
#include "TestFramework.h"
#include "../Source/Platform/MediaControls.h"
#include "../Source/Platform/DbusLinux.h"
#include "../Source/Platform/SystemMonitor.h"
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#if JUCE_LINUX
 #include <cstdlib>
#endif

NX_TEST_SECTION (149, "Linux : MPRIS2 (org.mpris.MediaPlayer2.aura), pochette, volume verrouillé, anti-veille, sans bus de session")
{
   #if ! JUCE_LINUX
    t.check (nx::dbus::available() == false && nx::SleepBlocker::isSupported(), "hors Linux : pas de bus de session, la veille passe par le système"_t);
   #else
    const bool expected = juce::SystemStats::getEnvironmentVariable ("NX_EXPECT_DBUS", {}) == "1";
    if (! nx::dbus::available())
    {
        t.check (! expected, "bus de session absent, non exigé ici (le CI Linux l'exige : NX_EXPECT_DBUS=1)"_t);
        t.info (juce::String::fromUTF8 ("pas de bus de session : MPRIS non testé ici"));
    }
    else
    {
        auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        juce::StringArray called;
        double seekTo = -1.0, volumeSet = -1.0;
        int loopSet = -1;
        nx::MediaControls::Callbacks cb;
        cb.play = [&] { called.add ("play"); };
        cb.pause = [&] { called.add ("pause"); };
        cb.toggle = [&] { called.add ("toggle"); };
        cb.next = [&] { called.add ("next"); };
        cb.previous = [&] { called.add ("previous"); };
        cb.stop = [&] { called.add ("stop"); };
        cb.seek = [&] (double s) { seekTo = s; };
        cb.setLoop = [&] (int l) { loopSet = l; };
        cb.setShuffle = [&] (bool) { called.add ("shuffle"); };
        cb.setVolume = [&] (double v) { volumeSet = v; };
        cb.artworkDir = t.tempDir.getChildFile ("mpris149");
        auto mc = nx::MediaControls::create (std::move (cb), nullptr);

        auto png = [] (juce::Colour c)
        {
            juce::Image img (juce::Image::RGB, 8, 8, true);
            img.clear (img.getBounds(), c);
            juce::MemoryOutputStream out;
            juce::PNGImageFormat().writeImageToStream (img, out);
            return out.getMemoryBlock();
        };
        nx::NowPlayingInfo info;
        info.hasTrack = true; info.playing = true;
        info.title = "Night Drive"; info.artist = "Zeyn"; info.album = "Neon Roads";
        info.duration = 215.0; info.position = 12.0;
        info.loop = 2; info.shuffle = true; info.volume = 0.5; info.canNext = true; info.canPrevious = true;
        info.artworkId = "cover-a"; info.artworkPng = png (juce::Colours::red);
        mc->update (info);

        nx::dbus::Client desk;
        const juce::String dest = "org.mpris.MediaPlayer2.aura", path = "/org/mpris/MediaPlayer2", player = "org.mpris.MediaPlayer2.Player";
        desk.watchSignals (path);
        auto prop = [&] (const juce::String& iface, const juce::String& p) { return desk.getProperty (dest, path, iface, p); };
        const auto meta = prop (player, "Metadata");
        const auto art = meta.getProperty ("mpris:artUrl", {}).toString();
        const auto artFile = juce::URL (art).getLocalFile();
        const bool identity = prop ("org.mpris.MediaPlayer2", "Identity").toString() == "Aura" && mc->getName().contains ("org.mpris.MediaPlayer2.aura");
        const bool state = prop (player, "PlaybackStatus").toString() == "Playing" && prop (player, "LoopStatus").toString() == "Playlist"
                           && (bool) prop (player, "Shuffle") && std::abs ((double) prop (player, "Volume") - 0.5) < 1e-9
                           && (bool) prop (player, "CanGoNext") && (bool) prop (player, "CanControl")
                           && std::abs ((double) (juce::int64) prop (player, "Position") / 1.0e6 - 12.0) < 1.0;
        const bool metadata = meta.getProperty ("xesam:title", {}).toString() == "Night Drive"
                              && meta.getProperty ("xesam:artist", {}).getArray() != nullptr && meta.getProperty ("xesam:artist", {})[0].toString() == "Zeyn"
                              && (juce::int64) meta.getProperty ("mpris:length", 0) == (juce::int64) 215000000
                              && meta.getProperty ("mpris:trackid", {}).toString().startsWith ("/org/nextdsp/aura/track/")
                              && art.startsWith ("file://") && artFile.getFileName() == "cover_1.png" && artFile.existsAsFile();
        t.check (identity && state && metadata, "MPRIS2 : Identity, PlaybackStatus, LoopStatus, Shuffle, Volume, Position, Metadata (titre, artiste, "
                                                "durée, pochette file://) lus par un second client"_t + " [" + juce::String ((int) identity)
                                                + juce::String ((int) state) + juce::String ((int) metadata) + "] " + art);

        // commands: PlayPause, Next, Stop, Seek (relative), SetPosition (absolute, this track only), LoopStatus, Volume
        const auto trackId = meta.getProperty ("mpris:trackid", {}).toString();
        desk.call (dest, path, player, "PlayPause");
        desk.call (dest, path, player, "Next");
        desk.call (dest, path, player, "Stop");
        desk.setProperty (dest, path, player, "LoopStatus", "Track");
        desk.setProperty (dest, path, player, "Volume", 0.25);
        pump (200);
        const double afterSetPos = [&] { desk.callPathInt64 (dest, path, player, "SetPosition", trackId, 30000000); pump (150); return seekTo; }();
        const bool wrongTrackIgnored = [&] { seekTo = -1.0; desk.callPathInt64 (dest, path, player, "SetPosition", "/org/nextdsp/aura/track/999", 1000000); pump (150); return seekTo < 0.0; }();
        desk.callInt64 (dest, path, player, "Seek", 5000000);
        pump (150);
        t.check (called.contains ("toggle") && called.contains ("next") && called.contains ("stop") && loopSet == 1 && std::abs (volumeSet - 0.25) < 1e-9
                     && std::abs (afterSetPos - 30.0) < 1e-6 && wrongTrackIgnored && seekTo > 16.0 && seekTo < 20.0,
                 "commandes MPRIS : PlayPause, Next, Stop, LoopStatus, Volume, SetPosition (piste courante seulement), Seek relatif"_t);

        // the volume is locked (fixed volume, RME DSD Direct): a request is ignored and the real value (100 %) shown
        info.volumeLocked = true;
        mc->update (info);
        volumeSet = -1.0;
        desk.setProperty (dest, path, player, "Volume", 0.1);
        pump (150);
        t.check (volumeSet < 0.0 && std::abs ((double) prop (player, "Volume") - 1.0) < 1e-9,
                 "volume verrouillé : la demande Volume est ignorée, 1,0 exposé (bit-perfect préservé)"_t);

        // a new cover: a new file name (desktops cache by URL), the previous file removed; a seek -> Seeked
        info.artworkId = "cover-b"; info.artworkPng = png (juce::Colours::blue);
        info.title = "Neon"; info.position = 100.0;
        mc->update (info);
        info.artworkPng = {};
        info.position = 160.0;                          // jumped (a seek)
        mc->update (info);
        const auto signals = desk.drainSignals (400).joinIntoString (" | ");
        const auto art2 = juce::URL (prop (player, "Metadata").getProperty ("mpris:artUrl", {}).toString()).getLocalFile();
        t.check (art2.getFileName() == "cover_2.png" && art2.existsAsFile() && ! artFile.existsAsFile()
                     && signals.contains ("PropertiesChanged") && signals.contains ("Metadata") && signals.contains ("Seeked"),
                 "nouvelle pochette sous un nouveau nom (cover_2.png, l'ancienne supprimée), signaux PropertiesChanged / Seeked : "_t + signals);

        // sleep: held while asked, released at once (the CI's bus has no portal nor ScreenSaver: nothing held, no hang)
        nx::SleepBlocker blocker;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        blocker.setActive (true);
        blocker.setActive (false);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        t.check (nx::SleepBlocker::isSupported() && ! blocker.isActive() && ms < 100.0,
                 "anti-veille : pris et relâché sans bloquer le fil message ("_t + juce::String (ms, 1) + " ms)");
        mc.reset();
        pump (100);
        t.check (! nx::dbus::Client().getProperty (dest, path, "org.mpris.MediaPlayer2", "Identity").toString().contains ("Aura"),
                 "Aura fermé : le nom org.mpris.MediaPlayer2.aura est libéré"_t);
    }

    // without a session bus (headless): no MPRIS, no sleep inhibition, nothing hangs nor crashes
    {
        const auto bus = juce::SystemStats::getEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS", {});
        const auto runtime = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {});
        unsetenv ("DBUS_SESSION_BUS_ADDRESS");
        unsetenv ("XDG_RUNTIME_DIR");
        auto none = nx::MediaControls::create ({}, nullptr);
        none->update ({});
        nx::SleepBlocker blocker;
        blocker.setActive (true);
        const bool ok = ! nx::dbus::available() && none->getName() == "aucune" && ! nx::SleepBlocker::isSupported() && ! blocker.isActive();
        if (bus.isNotEmpty()) setenv ("DBUS_SESSION_BUS_ADDRESS", bus.toRawUTF8(), 1);
        if (runtime.isNotEmpty()) setenv ("XDG_RUNTIME_DIR", runtime.toRawUTF8(), 1);
        t.check (ok, "sans bus de session : contrôles système absents, veille non gérée, aucun blocage"_t);
    }
   #endif
}
