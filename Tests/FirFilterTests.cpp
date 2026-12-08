// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Convolution filters: reading every .wav sample format exactly, .cfg (True Stereo, weights, delays), .zip packs (the
// native rate chosen), 4-channel order, channel mapping, resampling at 0 dB with the timing kept, trailing silence
// trimmed before the length cap, invalid files refused, and the filter library (copy, rename, delete, cache).
#include "TestFramework.h"
#include "../Source/DSP/FirFilter.h"
#include "../Source/DSP/HeadphoneEq.h"
#include "../Source/Library/FirLibrary.h"

using namespace nxtest;
namespace fir = nx::fir;

namespace
{
    juce::MemoryBlock text (const juce::String& s) { return juce::MemoryBlock (s.toRawUTF8(), s.getNumBytesAsUTF8()); }

    std::vector<double> noiseLike (int n, unsigned seed)
    {
        juce::Random r ((juce::int64) seed);
        std::vector<double> v ((size_t) n);
        for (auto& x : v) x = r.nextDouble() - 0.5;
        v.back() = 0.25;
        return v;
    }

    /** A WAV file: format 1 (integer 16 / 24 / 32) or 3 (float 32 / 64). */
    juce::MemoryBlock wav (const std::vector<std::vector<double>>& ch, double rate, int bits, bool isFloat)
    {
        juce::MemoryOutputStream o;
        const int nc = (int) ch.size(), n = (int) ch[0].size(), bps = bits / 8;
        const int data = n * nc * bps;
        o.write ("RIFF", 4); o.writeInt (36 + data); o.write ("WAVE", 4);
        o.write ("fmt ", 4); o.writeInt (16); o.writeShort ((short) (isFloat ? 3 : 1)); o.writeShort ((short) nc);
        o.writeInt ((int) rate); o.writeInt ((int) rate * nc * bps); o.writeShort ((short) (nc * bps)); o.writeShort ((short) bits);
        o.write ("data", 4); o.writeInt (data);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < nc; ++c)
            {
                const double v = ch[(size_t) c][(size_t) i];
                if (isFloat && bits == 64) o.writeDouble (v);
                else if (isFloat) o.writeFloat ((float) v);
                else
                {
                    const auto q = (juce::int64) std::llround (v * std::pow (2.0, bits - 1));
                    for (int b = 0; b < bps; ++b) o.writeByte ((char) ((q >> (8 * b)) & 0xff));
                }
            }
        return o.getMemoryBlock();
    }

    juce::File save (const juce::File& f, const juce::MemoryBlock& mb) { f.replaceWithData (mb.getData(), mb.getSize()); return f; }

    std::vector<double> impulse (int at, double g, int len = 0) { std::vector<double> v ((size_t) std::max (len, at + 1), 0.0); v[(size_t) at] = g; return v; }

    /** The impulse response of an RBJ band at `fs`. */
    std::vector<double> bandIr (const nx::hpeq::Band& band, double fs, int len)
    {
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

    juce::File zip (const juce::File& dest, const std::vector<std::pair<juce::String, juce::MemoryBlock>>& files)
    {
        juce::ZipFile::Builder b;
        for (auto& [name, mb] : files) b.addEntry (new juce::MemoryInputStream (mb, true), 9, name, juce::Time::getCurrentTime());
        dest.deleteFile();
        juce::FileOutputStream out (dest);
        b.writeToStream (out, nullptr);
        return dest;
    }
}

NX_TEST_SECTION (137, "Convolution FIR : import .wav / .zip / .cfg, rééchantillonnage à 0 dB, limites, bibliothèque de filtres")
{
    const auto dir = t.tempDir.getChildFile ("fir");
    dir.createDirectory();
    juce::String e;

    // 1. every sample format, read exactly (integers k / 2^(bits-1), floats as stored)
    {
        std::vector<double> v { 0.5, -0.25, 0.125, -1.0, 0.0, 0.75 };
        bool ok = true;
        juce::String which;
        for (auto [bits, fl] : { std::pair<int, bool> { 16, false }, { 24, false }, { 32, false }, { 32, true }, { 64, true } })
        {
            std::vector<double> w = v;
            if (fl && bits == 64) w[2] = 0.1234567890123456789;          // not representable in float: must stay exact
            fir::Ir ir;
            const bool r = fir::readWav (std::make_unique<juce::MemoryInputStream> (wav ({ w, w }, 48000.0, bits, fl), true), ir, e);
            bool same = r && ir.rate == 48000.0 && ir.ch.size() == 2;
            for (size_t i = 0; same && i < w.size(); ++i)
                same = ir.ch[1][i] == (fl && bits == 32 ? (double) (float) w[i] : w[i]);
            ok = ok && same;
            which << bits << (fl ? "f " : " ");
        }
        t.check (ok, "lecture .wav exacte en 16 / 24 / 32 bits entiers et 32 / 64 bits flottants ("_t + which.trim() + ")");
    }

    // 2. invalid and over-long files: refused with a clear message; trailing silence trimmed before the cap
    {
        juce::StringArray msgs;
        auto refused = [&] (const juce::File& f) { fir::Filter x; juce::String m; const bool r = fir::load (f, false, x, m); msgs.add (m); return ! r && m.isNotEmpty(); };
        auto truncated = wav ({ impulse (0, 1.0, 1000) }, 48000.0, 24, false);
        truncated.setSize (truncated.getSize() / 2);
        const bool a = refused (save (dir.getChildFile ("texte.wav"), text ("pas un wav du tout")));
        const bool b = refused (save (dir.getChildFile ("tronque.wav"), truncated));
        auto noisy = std::vector<double> ((size_t) fir::maxTaps + 10, 0.0);
        for (size_t i = 0; i < noisy.size(); i += 97) noisy[i] = 0.001;
        noisy.back() = 0.001;
        const bool c = refused (save (dir.getChildFile ("long.wav"), wav ({ noisy }, 44100.0, 32, true)));
        const bool d = refused (save (dir.getChildFile ("vide.zip"), text ("PK")));
        const bool z = refused (zip (dir.getChildFile ("deux48.zip"), { { "a.wav", wav ({ impulse (0, 1.0) }, 48000.0, 24, false) }, { "b.wav", wav ({ impulse (1, 1.0) }, 48000.0, 24, false) } }));
        const bool g = refused (zip (dir.getChildFile ("cfgmanque.zip"), { { "x.cfg", text ("48000 1 1 0\n0 0\nabsent.wav\n0\n0.0\n0.0\n") } }));
        // a REW-style 1 048 576-tap file whose end is silent: trimmed to its 100 000 real taps, accepted
        auto rew = std::vector<double> ((size_t) 1048576, 0.0);
        for (size_t i = 0; i < 100000; ++i) rew[i] = std::sin ((double) i) * std::exp (-(double) i / 20000.0);
        rew[100000] = 1e-9;                                               // still above -150 dB of the peak? no: 1e-9 < 3e-8
        fir::Filter f;
        const bool trimmed = fir::load (save (dir.getChildFile ("rew.wav"), wav ({ rew, rew }, 48000.0, 64, true)), false, f, e)
                             && (int) f.variants[0].paths[0].ir.size() <= 100000;
        t.check (a && b && c && d && z && g && trimmed,
                 "fichiers invalides refusés avec un message (pas un WAV, tronqué, trop long, .zip vide, deux filtres à 48 kHz, .cfg sans son .wav) ; IR REW d'un million de taps à fin silencieuse ramenée à "_t
                     + juce::String (f.variants.empty() ? 0 : (int) f.variants[0].paths[0].ir.size()) + " taps : " + msgs.joinIntoString (" | ").substring (0, 300));
    }

    // 3. resampling 48 -> 96 and 384 kHz: the pass band stays at 0 dB, the response and the timing are kept
    {
        const nx::hpeq::Band peak { nx::hpeq::BandType::Peak, 1000.0, 6.0, 1.41 };
        auto h = bandIr (peak, 48000.0, 20000);
        // delayed by 100 samples (2,083 ms): after resampling the energy must still arrive at 2,083 ms
        h.insert (h.begin(), 100, 0.0);
        double worst = 0.0;
        juce::String timing;
        bool aligned = true;
        for (const double to : { 96000.0, 384000.0 })
        {
            const auto r = fir::resample (h, 48000.0, to);
            const std::vector<nx::dsp::FirPath> p { { 0, 0, r } };
            const auto got = fir::responseDb (p, 0, to, { 50.0, 200.0, 1000.0, 3000.0, 10000.0 });
            const double want[] = { nx::hpeq::responseDb (&peak, 1, 48000.0, 50.0), nx::hpeq::responseDb (&peak, 1, 48000.0, 200.0), 6.0,
                                    nx::hpeq::responseDb (&peak, 1, 48000.0, 3000.0), nx::hpeq::responseDb (&peak, 1, 48000.0, 10000.0) };
            for (int i = 0; i < 5; ++i) worst = std::max (worst, std::abs (got[(size_t) i] - want[i]));
            size_t at = 0;
            for (size_t i = 0; i < r.size(); ++i) if (std::abs (r[i]) > std::abs (r[at])) at = i;
            const double expect = 100.0 * to / 48000.0;
            aligned = aligned && std::abs ((double) at - expect) <= 1.0;
            timing << juce::String (to / 1000.0, 0) << " kHz : pic à " << (int) at << " (attendu " << (int) expect << ")  ";
        }
        t.check (worst < 0.01 && aligned, "IR 48 kHz rééchantillonnée à 96 et 384 kHz : bande passante à 0 dB et peaking conservés (écart "_t
                                              + juce::String (worst, 4) + " dB), retard conservé : " + timing);
    }

    // 4. a .zip pack: the variant at the chain's exact rate, untouched; otherwise the nearest above, resampled
    {
        const auto pack = zip (dir.getChildFile ("pack.zip"),
                               { { "Room_44.wav", wav ({ impulse (1, 0.5), impulse (1, 0.5) }, 44100.0, 24, false) },
                                 { "dossier/Room_96.wav", wav ({ impulse (2, 0.5), impulse (2, 0.5) }, 96000.0, 32, true) },
                                 { "Room_384.wav", wav ({ impulse (3, 0.5), impulse (3, 0.5) }, 384000.0, 64, true) },
                                 { "__MACOSX/._Room_44.wav", text ("x") } });
        fir::Filter f;
        const bool loaded = fir::load (pack, false, f, e) && f.variants.size() == 3 && f.topology == fir::Topology::Stereo;
        const auto p96 = fir::prepare (f, 96000.0, 2), p48 = fir::prepare (f, 48000.0, 2), p352 = fir::prepare (f, 352800.0, 2);
        const bool native = p96.ok() && ! p96.resampled && p96.paths[0].ir.size() == 3 && p96.paths[1].ir[2] == 0.5;
        const bool chosen = p48.ok() && p48.resampled && p48.sourceRate == 96000.0 && p352.ok() && p352.sourceRate == 384000.0;
        t.check (loaded && native && chosen, "paquet .zip multi-fréquences : à 96 kHz le filtre 96 kHz tel quel, à 48 kHz celui de 96 kHz rééchantillonné, à 352,8 kHz celui de 384 kHz ; "_t + e);
    }

    // 5. True Stereo: a .cfg (paths, weights, delays) and a 4-channel .wav in both orders
    {
        const auto mono = [&] (int at) { return wav ({ impulse (at, 1.0) }, 48000.0, 32, true); };
        const juce::String cfg = "48000 2 2 0\n0 0\n0 1\nLL.wav\n0\n0.0\n0.0\nC:\\Filtres\\LR.wav\n0\n0.0\n1.5\nRL.wav\n0\n1.0\n0.0\nRR.wav\n0\n1.0\n1.0\n";
        const auto pack = zip (dir.getChildFile ("ts.zip"), { { "ts.cfg", text (cfg) },
                                                              { "LL.wav", mono (0) }, { "LR.wav", mono (5) }, { "RL.wav", mono (6) }, { "RR.wav", mono (7) } });
        fir::Filter f;
        bool ok = fir::load (pack, false, f, e) && f.topology == fir::Topology::TrueStereo && f.variants[0].paths.size() == 4;
        // output 1 has a 1 ms delay (48 samples); L->R weight 0.5
        if (ok)
            for (auto& p : f.variants[0].paths)
            {
                size_t at = 0;
                for (size_t i = 0; i < p.ir.size(); ++i) if (p.ir[i] != 0.0) at = i;
                const size_t want = p.in == 0 && p.out == 0 ? 0 : p.in == 0 ? 5 + 48 : p.out == 0 ? 6 : 7 + 48;
                const double g = p.in == 0 && p.out == 1 ? 0.5 : 1.0;
                ok = ok && at == want && p.ir[at] == g;
            }
        // 4 channels: LL, LR, RL, RR by default; grouped by output when asked
        const auto four = save (dir.getChildFile ("four.wav"), wav ({ impulse (0, 1.0, 8), impulse (1, 1.0, 8), impulse (2, 1.0, 8), impulse (3, 1.0, 8) }, 48000.0, 32, true));
        fir::Filter a, b;
        const bool la = fir::load (four, false, a, e), lb = fir::load (four, true, b, e);
        auto delayOf = [] (const fir::Filter& x, int in, int out)
        {
            for (auto& p : x.variants[0].paths) if (p.in == in && p.out == out) { for (size_t i = 0; i < p.ir.size(); ++i) if (p.ir[i] != 0.0) return (int) i; }
            return -1;
        };
        const bool orders = la && lb && a.fourChannelWav && delayOf (a, 0, 1) == 1 && delayOf (a, 1, 0) == 2 && delayOf (b, 0, 1) == 2 && delayOf (b, 1, 0) == 1;
        juce::String diag;
        for (auto& p : f.variants.empty() ? std::vector<nx::dsp::FirPath>() : f.variants[0].paths)
        {
            size_t at = 0;
            for (size_t i = 0; i < p.ir.size(); ++i) if (p.ir[i] != 0.0) at = i;
            diag << p.in << ">" << p.out << "@" << (int) at << "x" << p.ir[at] << " ";
        }
        diag << "| " << (int) la << (int) lb << (int) a.fourChannelWav << " " << delayOf (a, 0, 1) << delayOf (a, 1, 0) << delayOf (b, 0, 1) << delayOf (b, 1, 0) << " " << e;
        t.check (ok && orders, "True Stereo : .cfg ConvolverVST (chemins, poids, retards, chemins Windows) et .wav 4 canaux LL, LR, RL, RR ou par sortie LL, RL, LR, RR "_t + diag);
    }

    // 6. channel mapping: mono on every channel, stereo on a mono stream (left), stereo on 6 channels refused
    {
        fir::Filter mono, st;
        fir::load (save (dir.getChildFile ("m.wav"), wav ({ impulse (0, 1.0) }, 48000.0, 24, false)), false, mono, e);
        fir::load (save (dir.getChildFile ("s.wav"), wav ({ impulse (0, 1.0), impulse (4, 1.0) }, 48000.0, 24, false)), false, st, e);
        const auto m6 = fir::prepare (mono, 48000.0, 6), s1 = fir::prepare (st, 48000.0, 1), s6 = fir::prepare (st, 48000.0, 6);
        t.check (m6.ok() && m6.paths.size() == 6 && m6.paths[5].in == 5 && m6.paths[5].out == 5 && s1.ok() && s1.paths.size() == 1 && s1.paths[0].ir.size() == 1
                     && ! s6.ok() && s6.error.isNotEmpty(),
                 "canaux : filtre mono sur 6 canaux, filtre stéréo sur un flux mono (gauche), stéréo sur 6 canaux non appliqué et dit ("_t + s6.error + ")");

        // True Stereo 2x2 on a mono stream: the left output's two paths (LL + RL), both from the one channel; its
        // peak is that sum's (+6 dB for two unit impulses), no more cut than that
        fir::Filter ts;
        fir::load (dir.getChildFile ("four.wav"), false, ts, e);
        const auto t1 = fir::prepare (ts, 48000.0, 1);
        bool routed = t1.ok() && t1.paths.size() == 2;
        for (auto& q : t1.paths) routed = routed && q.in == 0 && q.out == 0;
        t.check (ts.topology == fir::Topology::TrueStereo && routed && std::abs (t1.peakDb - 20.0 * std::log10 (2.0)) < 0.01,
                 "True Stereo 2×2 sur un flux mono : sortie gauche = LL + RL depuis le canal unique ("_t + juce::String ((int) t1.paths.size())
                     + " chemins, crête " + juce::String (t1.peakDb, 2) + " dB) "_t + t1.error);
    }

    // 7. peak for the headroom: a +6 dB peaking filter reads +6 dB; True Stereo adds its two inputs (worst case)
    {
        const nx::hpeq::Band peak { nx::hpeq::BandType::Peak, 1000.0, 6.0, 1.41 };
        const double pk = fir::peakDb ({ { 0, 0, bandIr (peak, 48000.0, 20000) } }, 48000.0);
        const double ts = fir::peakDb ({ { 0, 0, impulse (0, 1.0) }, { 1, 0, impulse (3, 0.5) } }, 48000.0);
        t.check (std::abs (pk - 6.0) < 0.01 && std::abs (ts - 20.0 * std::log10 (1.5)) < 1e-9,
                 "gain crête de l'IR : peaking +6 dB lu "_t + juce::String (pk, 3) + " dB ; True Stereo, somme des deux entrées "_t + juce::String (ts, 2) + " dB");
    }

    // 8. the library: a copy (the original can go), rename, 4-channel order, the resampled cache, delete, a missing copy
    {
        nx::FirLibrary lib (t.tempDir.getChildFile ("Convolution"));
        lib.maxCacheBytes = 9 * 1024 * 1024;          // 96 kHz 1,9 Mo + 192 kHz 3,8 Mo fit; with 384 kHz 7,7 Mo, the oldest go
        const auto original = save (dir.getChildFile ("Salon REW.wav"), wav ({ noiseLike (60000, 1), noiseLike (60000, 2) }, 48000.0, 32, true));
        nx::FirLibrary::Entry en;
        const bool imported = lib.import (original, en, e) && en.name == "Salon REW" && en.topology == "Stéréo"_t && en.taps == 60000 && en.rates.size() == 1;
        original.deleteFile();
        bool c1 = true, c2 = false;
        const auto p1 = lib.prepare (en.id, 96000.0, 2, &c1);
        const auto p2 = lib.prepare (en.id, 96000.0, 2, &c2);
        bool same = p1.ok() && p2.ok() && p1.paths.size() == p2.paths.size();
        for (size_t i = 0; same && i < p1.paths.size(); ++i) same = p1.paths[i].ir == p2.paths[i].ir;
        const bool cached = ! c1 && c2 && same && p2.resampled && p2.sourceRate == 48000.0;
        // over the cache limit: the oldest prepared rates go
        lib.prepare (en.id, 192000.0, 2);
        lib.prepare (en.id, 384000.0, 2);
        juce::int64 cacheBytes = 0;
        for (auto& f : lib.getRoot().findChildFiles (juce::File::findFiles, true, "*.fir")) cacheBytes += f.getSize();
        bool c3 = true;
        lib.prepare (en.id, 384000.0, 2, &c3);                // the newest: still there
        bool c4 = true;
        lib.prepare (en.id, 96000.0, 2, &c4);                 // the oldest: evicted, prepared again
        const bool evicted = c3 && ! c4;
        const auto newName = juce::String::fromUTF8 ("Salon (corrigé)");
        const bool renamed = lib.rename (en.id, newName) && lib.list().front().name == newName;
        // the copy disappears (disk error, hand-deleted): said, no crash
        nx::FirLibrary::Entry after;
        lib.getRoot().getChildFile (en.id).getChildFile ("Salon REW.wav").deleteFile();
        lib.find (en.id, after);
        fir::Filter x;
        juce::String missingError;
        const bool missing = after.missing && ! lib.load (en.id, x, missingError) && missingError.isNotEmpty();
        const bool removed = lib.remove (en.id) && lib.list().empty();
        t.check (imported && cached && cacheBytes <= lib.maxCacheBytes && evicted && renamed && missing && removed,
                 "bibliothèque : copie dans Convolution/ (l'original peut disparaître), version 96 kHz mise en cache puis relue, cache borné (les plus anciennes partent, "_t
                     + juce::String (cacheBytes / 1024) + " Ko), renommer, copie manquante signalée, suppression ; " + e + missingError);
    }
}
