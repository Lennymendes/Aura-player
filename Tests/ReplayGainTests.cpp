// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// ReplayGain: the BS.1770-4 meter (K-weighting designed for each rate, 44,1 kHz to 384 kHz; gating; album = all the
// tracks' blocks), the tags of several formats (ID3 TXXX, Vorbis comments, APEv2 of WavPack, Opus R128 in Q7.8) brought
// to -18 LUFS, the choice album / track / Auto, the single gain stage (anti-clipping at 0 dBFS, or the Auto-Headroom
// ceiling), the measurement kept in SQLite with the file untouched, and in the engine: strictly bit-perfect when
// ReplayGain is off, the gain applied and shown in the Signal Path when it is on.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/DSP/Loudness.h"
#include "../Source/DSP/ReplayGain.h"
#include "../Source/Library/Library.h"
#include "../Source/Library/LibraryScanner.h"
#include "../Source/GUI/Waveform.h"
#include "../Source/Engine/PlaybackEngine.h"
#include "../Source/Output/CaptureBackend.h"
#include <wavpack.h>

namespace
{
    /** Stereo sine, the same in both channels, `peakDb` dBFS. */
    std::vector<double> sine (double rate, double seconds, double peakDb, double freq = 997.0)
    {
        const auto n = (size_t) std::llround (rate * seconds);
        std::vector<double> v (n * 2);
        const double a = std::pow (10.0, peakDb / 20.0);
        for (size_t i = 0; i < n; ++i) v[i * 2] = v[i * 2 + 1] = a * std::sin (2.0 * juce::MathConstants<double>::pi * freq * (double) i / rate);
        return v;
    }

    double measure (double rate, const std::vector<std::vector<double>>& parts)
    {
        nx::loudness::Meter m (rate, 2);
        for (auto& p : parts) m.add (p.data(), (int) (p.size() / 2));
        return m.integrated();
    }

    juce::String db (double v) { return juce::String (v, 2); }
}

NX_TEST_SECTION (145, "ReplayGain : BS.1770-4 à toutes les fréquences, tags multi-formats, RG2 / R128, anti-écrêtage, Auto, SQLite, bit-perfect")
{
    using namespace nx::replaygain;

    // 1. K-weighting at 48 kHz = the coefficients printed in BS.1770-4; a -23 dBFS 997 Hz sine reads -23 LUFS at every rate
    {
        const auto k = nx::loudness::kWeighting (48000.0);
        const bool coeffs = std::abs (k[0].b0 - 1.53512485958697) < 1e-6 && std::abs (k[0].a1 + 1.69065929318241) < 1e-6
                            && std::abs (k[0].a2 - 0.73248077421585) < 1e-6 && std::abs (k[1].a1 + 1.99004745483398) < 1e-6
                            && std::abs (k[1].a2 - 0.99007225036621) < 1e-6;
        bool all = true;
        juce::String report;
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 352800.0, 384000.0 })
        {
            const double l = measure (rate, { sine (rate, 6.0, -23.0) });
            all = all && std::abs (l + 23.0) < 0.1;
            report << juce::String (rate / 1000.0, 1) << " kHz " << db (l) << " · ";
        }
        t.check (coeffs && all, "K-weighting calculé pour la fréquence réelle (48 kHz = coefficients de la norme) : "_t + report);
    }

    // 2. gating: silence (absolute gate) and a part 26 LU lower (relative gate) do not pull the result down
    {
        const double rate = 48000.0;
        const auto loud = sine (rate, 20.0, -23.0), quiet = sine (rate, 5.0, -49.0);
        const std::vector<double> silence ((size_t) rate * 2 * 10, 0.0);
        const double l = measure (rate, { quiet, loud, silence, quiet });
        t.check (std::abs (l + 23.0) < 0.1, "portes -70 LUFS et -10 LU : "_t + db (l) + " LUFS (attendu -23,0)");
    }

    // 3. album = all the tracks' blocks: two stored histograms summed read as the meter over both tracks
    {
        const double rate = 44100.0;
        nx::loudness::Meter a (rate, 2), b (rate, 2), both (rate, 2);
        const auto ta = sine (rate, 8.0, -14.0, 440.0), tb = sine (rate, 12.0, -26.0, 2000.0);
        a.add (ta.data(), (int) ta.size() / 2);
        b.add (tb.data(), (int) tb.size() / 2);
        both.add (ta.data(), (int) ta.size() / 2);
        both.add (tb.data(), (int) tb.size() / 2);
        auto sum = nx::loudness::Histogram::fromString (a.blocks().toString());
        sum.add (nx::loudness::Histogram::fromString (b.blocks().toString()));
        t.check (std::abs (sum.integrated() - both.integrated()) < 0.1,
                 "loudness d'album depuis les histogrammes stockés : "_t + db (sum.integrated()) + " / " + db (both.integrated()) + " LUFS");
    }

    // 4. tags: ID3v2.4 TXXX (MP3), Vorbis comments (FLAC / Ogg), APEv2 (WavPack, real file), Opus R128 (Q7.8 + 5 dB)
    {
        nx::TagData id3, vorbis, opus;
        {
            juce::MemoryOutputStream f;
            auto frame = [&f] (const char* desc, const char* value)
            {
                const auto body = juce::String ("\x03") + desc + juce::String::charToString (0) + value;
                const int n = 1 + (int) std::strlen (desc) + 1 + (int) std::strlen (value);
                f.write ("TXXX", 4);
                for (int sh : { 21, 14, 7, 0 }) f.writeByte ((char) ((n >> sh) & 0x7f));
                f.writeShort (0);
                f.writeByte (3); f.write (desc, std::strlen (desc)); f.writeByte (0); f.write (value, std::strlen (value));
                juce::ignoreUnused (body);
            };
            frame ("REPLAYGAIN_TRACK_GAIN", "-7.25 dB");
            frame ("REPLAYGAIN_TRACK_PEAK", "0.5");
            frame ("REPLAYGAIN_ALBUM_GAIN", "-6,10 dB");
            juce::MemoryOutputStream tag;
            tag.write ("ID3\x04\x00\x00", 6);
            for (int sh : { 21, 14, 7, 0 }) tag.writeByte ((char) ((f.getDataSize() >> sh) & 0x7f));
            tag.write (f.getData(), f.getDataSize());
            nx::parseId3v2 ((const uint8_t*) tag.getData(), tag.getDataSize(), id3);
        }
        {
            juce::MemoryOutputStream vc;
            vc.writeInt (4); vc.write ("Aura", 4);
            const juce::StringArray e { "REPLAYGAIN_TRACK_GAIN=+2.50 dB", "REPLAYGAIN_ALBUM_GAIN=-1.00 dB", "REPLAYGAIN_ALBUM_PEAK=1.0" };
            vc.writeInt (e.size());
            for (auto& s : e) { vc.writeInt ((int) s.length()); vc.write (s.toRawUTF8(), (size_t) s.length()); }
            nx::parseVorbisComment ((const uint8_t*) vc.getData(), vc.getDataSize(), vorbis);
        }
        nx::addVorbisField ("R128_TRACK_GAIN", "-1280", opus);      // -5 dB at -23 LUFS = 0 dB at -18 LUFS
        nx::addVorbisField ("R128_ALBUM_GAIN", "512", opus);        // +2 dB -> +7 dB
        nx::addVorbisField ("REPLAYGAIN_TRACK_GAIN", "-9 dB", opus); // R128 wins in an Opus file

        auto wv = t.tempDir.getChildFile ("rg145.wv");
        {
            struct Out { juce::MemoryOutputStream s; static int block (void* id, void* d, int32_t n) { return static_cast<juce::MemoryOutputStream*> (id)->write (d, (size_t) n) ? 1 : 0; } } o;
            auto* ctx = WavpackOpenFileOutput (&Out::block, &o.s, nullptr);
            WavpackConfig c {};
            c.num_channels = 2; c.bytes_per_sample = 2; c.bits_per_sample = 16; c.sample_rate = 44100; c.channel_mask = 3;
            std::vector<int32_t> pcm (4410 * 2, 0);
            WavpackSetConfiguration64 (ctx, &c, 4410, nullptr);
            WavpackPackInit (ctx);
            WavpackPackSamples (ctx, pcm.data(), 4410);
            WavpackFlushSamples (ctx);
            WavpackAppendTagItem (ctx, "REPLAYGAIN_TRACK_GAIN", "-3.40 dB", 8);
            WavpackAppendTagItem (ctx, "REPLAYGAIN_TRACK_PEAK", "0.25", 4);
            WavpackWriteTag (ctx);
            WavpackCloseFile (ctx);
            wv.replaceWithData (o.s.getData(), o.s.getDataSize());
        }
        nx::TagData ape;
        nx::readTags (wv, ape);

        const auto a = read (id3.fields), b = read (vorbis.fields), c = read (opus.fields), d = read (ape.fields);
        const bool ok = std::abs (a.trackGain + 7.25) < 1e-9 && std::abs (a.trackPeak + 6.0206) < 1e-3 && std::abs (a.albumGain + 6.1) < 1e-9
                        && std::abs (b.trackGain - 2.5) < 1e-9 && std::abs (b.albumGain + 1.0) < 1e-9 && std::abs (b.albumPeak) < 1e-9
                        && std::abs (c.trackGain) < 1e-9 && std::abs (c.albumGain - 7.0) < 1e-9
                        && std::abs (d.trackGain + 3.4) < 1e-9 && std::abs (d.trackPeak + 12.0412) < 1e-3;
        t.check (ok, "tags ID3 TXXX / Vorbis / APEv2 (WavPack) / Opus R128 : "_t + db (a.trackGain) + ", " + db (b.trackGain) + ", "
                         + db (c.trackGain) + " (R128 -1280 = -5 dB à -23 LUFS), " + db (d.trackGain) + " dB");
    }

    // 5. RG2 / R128 alignment: a track measured at -23 LUFS gets +5 dB, like an R128 tag of 0, like an RG2 tag of +5 dB
    {
        Tags r128;
        r128.trackGain = parseR128 ("0");
        const auto measured = choose (Mode::Track, false, {}, -23.0, none, 0.0, 0.0);
        const auto tagged = choose (Mode::Track, false, r128, none, none, 0.0, 0.0);
        t.check (std::abs (measured.gainDb - 5.0) < 1e-9 && std::abs (tagged.gainDb - 5.0) < 1e-9 && parseGain ("bogus") != parseGain ("bogus"),
                 "référence commune -18 LUFS : mesure -23 LUFS = R128 0 = RG2 +5,00 dB"_t);
    }

    // 6. the choice: album / track / Auto (album when the order follows the album, track in shuffle), fallbacks, preamps
    {
        Tags tg;
        tg.trackGain = -4.0; tg.albumGain = -6.0; tg.trackPeak = -1.0; tg.albumPeak = -0.5;
        const auto al = choose (Mode::Album, false, tg, none, none, 1.0, 0.0), tr = choose (Mode::Track, true, tg, none, none, 1.0, 0.0);
        const auto autoAlbum = choose (Mode::Auto, true, tg, none, none, 0.0, 0.0), autoShuffle = choose (Mode::Auto, false, tg, none, none, 0.0, 0.0);
        Tags trackOnly; trackOnly.trackGain = -2.0;
        const auto noAlbumTag = choose (Mode::Album, true, trackOnly, none, -20.0, 0.0, 0.0);   // the album measurement before the track tag
        const auto nothing = choose (Mode::Album, true, {}, none, none, 0.0, -3.0), off = choose (Mode::Off, true, tg, -20.0, -20.0, 0.0, 0.0);
        const bool ok = al.gainDb == -5.0 && al.peakDb == -0.5 && al.source == Source::TagAlbum
                        && tr.gainDb == -3.0 && tr.peakDb == -1.0 && autoAlbum.gainDb == -6.0 && autoShuffle.gainDb == -4.0
                        && noAlbumTag.gainDb == 2.0 && noAlbumTag.source == Source::MeasuredAlbum
                        && nothing.gainDb == -3.0 && nothing.source == Source::None && std::isnan (off.gainDb);
        t.check (ok, "Album / Piste / Auto (album en lecture suivie, piste en aléatoire), repli sur la mesure, préamplis"_t);
    }

    // 7. one gain stage: anti-clipping under 0 dBFS, the Auto-Headroom ceiling when it is on, nothing at all when both are off
    {
        const bool ok = stageDb (false, -1.0, true, 6.0, -3.0) == 3.0        // +6 dB on a -3 dBFS peak: capped at 0 dBFS
                        && stageDb (true, -1.0, true, 6.0, -3.0) == 2.0      // the Auto-Headroom ceiling wins (-1 dBTP)
                        && stageDb (true, -1.0, false, 6.0, -3.0) == 2.0
                        && stageDb (false, -1.0, false, 6.0, -3.0) == 6.0    // anti-clipping off: as asked
                        && stageDb (false, -1.0, true, -8.0, 0.5) == -8.0    // already under the ceiling
                        && stageDb (false, -1.0, true, 6.0, none) == 6.0     // peak unknown: no cap
                        && std::abs (stageDb (true, -1.0, true, none, -0.2) + 0.8) < 1e-12   // ReplayGain off: the Auto-Headroom alone
                        && stageDb (false, -1.0, true, none, 3.0) == 0.0     // all off: 0 dB
                        && linear (0.0) == 1.0;
        t.check (ok, "étage de gain unique : anti-écrêtage 0,0 dBFS, plafond Auto-Headroom s'il est actif, 0 dB sinon"_t);
    }

    // 8. SQLite: the measurement is stored in the library, the file is not touched; the album appears once all its tracks are
    {
        auto dir = t.tempDir.getChildFile ("rg145/Album");
        dir.createDirectory();
        const auto pa = nxtest::sinePcm (44100 * 4, 2, 24, 44100.0, 997.0, std::pow (10.0, -20.0 / 20.0));
        const auto pb = nxtest::sinePcm (44100 * 4, 2, 24, 44100.0, 997.0, std::pow (10.0, -30.0 / 20.0));
        auto fa = dir.getChildFile ("01.wav"), fb = dir.getChildFile ("02.wav");
        nxtest::writeWav (fa, &pa, nullptr, 2, 44100, 24, 24, false);
        nxtest::writeWav (fb, &pb, nullptr, 2, 44100, 24, 24, false);
        juce::MemoryBlock before;
        fa.loadFileAsData (before);
        const auto mtime = fa.getLastModificationTime();
        nx::Library lib;
        juce::String err;
        lib.openInMemory (t.tempDir.getChildFile ("rg145art"), err);
        nx::LibraryScanner scanner (lib);
        scanner.scanFolderNow (dir);
        const auto an = nx::TrackAnalyzer::analyse (fa, 400, [] { return false; });
        const auto bn = nx::TrackAnalyzer::analyse (fb, 400, [] { return false; });
        const bool analysed = an != nullptr && bn != nullptr && std::abs (an->lufs + 20.0) < 0.15 && std::abs (bn->lufs + 30.0) < 0.15;
        if (analysed) lib.setLoudness (fa.getFullPathName(), an->lufs, an->loudness);
        const auto half = lib.getLoudness ("local", fa.getFullPathName());
        if (analysed) lib.setLoudness (fb.getFullPathName(), bn->lufs, bn->loudness);
        scanner.scanFolderNow (dir);                                    // a rescan of unchanged files keeps the measurement
        const auto whole = lib.getLoudness ("local", fa.getFullPathName());
        juce::MemoryBlock after;
        fa.loadFileAsData (after);
        // album of a -20 and a -30 LUFS track of equal length: energy mean, about -22,6 LUFS (the -30 one passes the gates)
        const double expect = -0.691 + 10.0 * std::log10 (0.5 * (std::pow (10.0, (-20.0 + 0.691) / 10.0) + std::pow (10.0, (-30.0 + 0.691) / 10.0)));
        const bool ok = analysed && std::abs (half.trackLufs + 20.0) < 0.15 && std::isnan (half.albumLufs)
                        && std::abs (whole.albumLufs - expect) < 0.15 && before == after && fa.getLastModificationTime() == mtime;
        t.check (ok, "mesure BS.1770-4 gardée dans SQLite (piste "_t + db (whole.trackLufs) + ", album " + db (whole.albumLufs)
                         + " LUFS, album seulement quand toutes ses pistes sont mesurées), fichier intact");
    }

    // 9. the engine: ReplayGain off = strictly bit-perfect; on (-6,02 dB) = half the amplitude, shown in the Signal Path;
    //    +12 dB with anti-clipping on a -6 dBFS peak = capped at 0 dBFS
    {
        const auto pcm = nxtest::sinePcm (44100 * 2, 2, 24, 44100.0, 1000.0, 0.5);
        auto f = t.tempDir.getChildFile ("rg145_play.wav");
        nxtest::writeWav (f, &pcm, nullptr, 2, 44100, 24, 24, false);
        auto run = [&] (double rgDb, double peakDb, juce::String* node)
        {
            auto c = std::make_unique<nx::CaptureBackend>();
            auto* cap = c.get();
            nx::PlaybackEngine engine (std::move (c));
            auto st = engine.getSettings();
            st.transitionFades = false;
            engine.setSettings (st);
            nx::PlayableItem it;
            it.id = it.uri = f.getFullPathName();
            it.replayGainDb = rgDb;
            it.replayGainPeakDb = peakDb;
            engine.setQueue ({ it }, 0, true);
            const auto t0 = juce::Time::getMillisecondCounter();
            int blocks = 0;
            while (juce::Time::getMillisecondCounter() - t0 < 30000)
            {
                engine.serviceMessageThread();
                if (engine.getState() == nx::PlaybackEngine::State::Stopped && blocks > 0) break;
                if (! cap->isRunning()) { juce::Thread::sleep (1); continue; }
                for (int w = 0; w < 2000 && engine.isDecoderBusy() && engine.getBufferedBytes() < (1u << 18); ++w) juce::Thread::sleep (1);
                cap->pump (1024);
                if (++blocks == 4 && node != nullptr)
                    for (auto& n : engine.getSignalPath().nodes) if (n.stage == "ReplayGain") *node = n.title + " (" + n.detail + ")";
            }
            return cap->capturedInt;
        };
        auto ratio = [&pcm] (const std::vector<int32_t>& got)
        {
            double a = 0.0, b = 0.0;
            // from 0,5 s: the gain stage glides to its value at the start (no step), like the volume
            for (size_t i = 44100; i < std::min (got.size(), pcm.size()); ++i) { a += (double) got[i] * got[i]; b += (double) pcm[i] * pcm[i]; }
            return b > 0.0 ? std::sqrt (a / b) : 0.0;
        };
        const auto off = run (none, none, nullptr);
        const bool bitPerfect = off.size() >= pcm.size() && std::equal (pcm.begin(), pcm.end(), off.begin());
        juce::String node, capped;
        const double half = ratio (run (-20.0 * std::log10 (2.0), none, &node));
        const double cap = ratio (run (12.0, 20.0 * std::log10 (0.5), &capped));
        t.check (bitPerfect, "ReplayGain désactivé : sortie identique au fichier, bit à bit"_t);
        t.check (std::abs (half - 0.5) < 0.001 && node.contains ("-6,0 dB"), "ReplayGain -6,02 dB appliqué (rapport "_t + juce::String (half, 4) + "), Signal Path : " + node);
        t.check (std::abs (cap - 2.0) < 0.002 && capped.contains ("0,0 dBFS"), "+12 dB sur une crête à -6 dBFS : limité à 0,0 dBFS (rapport "_t + juce::String (cap, 4) + ") · " + capped);
    }
}
