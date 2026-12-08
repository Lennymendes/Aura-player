// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The FIR convolution in the chain: off = bypassed (bit-perfect), on / off / another filter faded in over 30 ms while
// playing DXD (no click, no NaN, no allocation), the native rate ready at prepare(), another rate resampled in the
// background, a reset leaving nothing behind, and the single preamp covering EQ + FIR.
#include "TestFramework.h"
#include "../Source/DSP/ConvolutionFir.h"
#include "../Source/DSP/FilterDesign.h"

extern thread_local bool nxtest_countAllocations;
extern std::atomic<long> nxtest_allocationCount;

namespace
{
    juce::File wavFile (const juce::File& f, const std::vector<std::vector<double>>& ch, double rate)
    {
        juce::MemoryOutputStream o;
        const int nc = (int) ch.size(), n = (int) ch[0].size();
        o.write ("RIFF", 4); o.writeInt (36 + n * nc * 8); o.write ("WAVE", 4);
        o.write ("fmt ", 4); o.writeInt (16); o.writeShort (3); o.writeShort ((short) nc);
        o.writeInt ((int) rate); o.writeInt ((int) rate * nc * 8); o.writeShort ((short) (nc * 8)); o.writeShort (64);
        o.write ("data", 4); o.writeInt (n * nc * 8);
        for (int i = 0; i < n; ++i) for (int c = 0; c < nc; ++c) o.writeDouble (ch[(size_t) c][(size_t) i]);
        f.replaceWithData (o.getData(), o.getDataSize());
        return f;
    }

    std::vector<double> bandIr (nx::hpeq::BandType type, double f, double gain, double fs, int len)
    {
        const nx::hpeq::Band band { type, f, gain, 0.707 };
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

    bool waitSettled (nx::ConvolutionState& s, int ms = 20000)
    {
        for (int i = 0; i < ms / 10; ++i) { if (s.settled()) return true; juce::Thread::sleep (10); }
        return false;
    }
}

NX_TEST_SECTION (138, "Convolution FIR dans la chaîne : bit-perfect coupée, fondus sans clic en DXD, fréquences, reprise, préampli commun")
{
    const double dxd = 352800.0;
    auto lib = std::make_shared<nx::FirLibrary> (t.tempDir.getChildFile ("ConvFIR"));
    nx::FirLibrary::Entry a, b, lin;
    juce::String e;
    // A: a 352,8 kHz filter with a long tail (low shelf at 10 Hz: ~95 000 taps above -150 dB); B: another one, and
    // L: a linear-phase one (its main tap 20 000 samples in), the hardest case for a fade
    auto irA = bandIr (nx::hpeq::BandType::LowShelf, 10.0, 4.0, dxd, 150000);
    auto irB = bandIr (nx::hpeq::BandType::Peak, 2000.0, -3.0, dxd, 8000);
    irB.insert (irB.begin(), 64, 0.0);
    const bool imported = lib->import (wavFile (t.tempDir.getChildFile ("A.wav"), { irA, irA }, dxd), a, e)
                          && lib->import (wavFile (t.tempDir.getChildFile ("B.wav"), { irB, irB }, dxd), b, e);
    const auto irL = nx::dsp::designLowpass (40001, 20000.0 / (dxd / 2.0), 140.0);
    const bool importedL = lib->import (wavFile (t.tempDir.getChildFile ("Lin.wav"), { irL, irL }, dxd), lin, e);
    auto state = std::make_shared<nx::ConvolutionState> (lib);
    nx::ConvolutionProcessor proc (state, nx::dsp::Convolver::Mode::Threaded);

    // 1. off: bypassed (the chain does not touch the stream: bit-perfect)
    proc.prepare (dxd, 2, 512);
    const bool offBypassed = imported && proc.isBypassed();

    // 2. playing DXD: on (A), A -> B, off, on again; each change fades in over 30 ms. No NaN, no allocation, no
    //    click: the steepest sample-to-sample step stays that of the music (a click from cleared memories is far larger)
    const int block = 512;
    std::vector<double> l ((size_t) block), r ((size_t) block);
    double* io[2] = { l.data(), r.data() };
    double prev = 0.0, maxStep = 0.0, maxAmp = 0.0;
    bool finite = true;
    long phase = 0;
    nxtest_allocationCount = 0;
    auto play = [&] (double seconds)
    {
        const int blocks = (int) (seconds * dxd / block);
        for (int k = 0; k < blocks; ++k)
        {
            for (int i = 0; i < block; ++i, ++phase) l[(size_t) i] = r[(size_t) i] = 0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * phase / dxd);
            nxtest_countAllocations = true;
            if (! proc.isBypassed()) proc.process (io, 2, block);
            nxtest_countAllocations = false;
            for (int i = 0; i < block; ++i)
            {
                finite = finite && std::isfinite (l[(size_t) i]);
                maxStep = std::max (maxStep, std::abs (l[(size_t) i] - prev));
                maxAmp = std::max (maxAmp, std::abs (l[(size_t) i]));
                prev = l[(size_t) i];
            }
            juce::Thread::sleep (0);
        }
    };
    play (0.2);
    state->set (true, a.id, 0.0);
    const bool builtA = waitSettled (*state);
    play (0.5);
    const auto stA = state->status();
    state->set (true, b.id, 0.0);
    waitSettled (*state);
    play (0.3);
    state->set (false, b.id, 0.0);
    waitSettled (*state);
    play (0.3);
    const bool offAgain = proc.isBypassed();
    state->set (true, a.id, 0.0);
    waitSettled (*state);
    play (0.3);
    state->set (true, lin.id, 0.0);                 // linear phase: its sound arrives 57 ms later, faded in
    waitSettled (*state);
    play (0.3);
    state->set (true, a.id, 0.0);
    waitSettled (*state);
    play (0.3);
    // a sine of amplitude A at 440 Hz moves at most 2 pi f A / fs per sample
    const double sineStep = 2.0 * juce::MathConstants<double>::pi * 440.0 * std::max (0.4, maxAmp) / dxd;
    t.check (importedL && offBypassed && builtA && stA.active && ! stA.resampled && stA.taps > 3 * 16 * 1024 && finite && nxtest_allocationCount.load() == 0
                 && maxStep < sineStep * 1.5 && offAgain,
             "en lecture DXD : coupée = contournée (bit-perfect), activation, A → B, arrêt, réactivation, filtre à phase linéaire et retour, en fondus de 30 ms : 0 allocation, aucun NaN, pas de clic (pas max "_t
                 + juce::String (maxStep, 6) + " pour " + juce::String (sineStep, 6) + " de sinus), filtre de "_t + juce::String (stA.taps) + " taps natif à 352,8 kHz (queue comprise)");

    // 3. the next track at the same rate: ready in prepare() (no dry start); at 96 kHz: resampled in the background
    proc.prepare (dxd, 2, 512);
    const bool readyAtOnce = ! proc.isBypassed() && state->status().active;
    proc.prepare (96000.0, 2, 512);
    const bool dryFirst = proc.isBypassed() || ! state->status().active;
    const bool built96 = waitSettled (*state);
    const auto st96 = state->status();
    t.check (readyAtOnce && built96 && st96.active && st96.resampled && st96.sourceRate == dxd && st96.rate == 96000.0,
             "même fréquence : filtre prêt dès la préparation ; à 96 kHz : rééchantillonné en arrière-plan depuis 352,8 kHz ("_t
                 + juce::String ((int) dryFirst) + ")");

    // 4. a reset (seek, track change): nothing of the previous music afterwards, even the 150 000-tap tail
    {
        std::vector<double> x ((size_t) block);
        double* p2[2] = { x.data(), x.data() };
        for (int k = 0; k < 200; ++k) { for (auto& v : x) v = (std::rand() / (double) RAND_MAX) - 0.5; proc.process (p2, 1, block); }
        proc.reset();
        double peak = 0.0;
        for (int k = 0; k < 400; ++k) { std::fill (x.begin(), x.end(), 0.0); proc.process (p2, 1, block); for (double v : x) peak = std::max (peak, std::abs (v)); }
        t.check (peak == 0.0, "reprise : après une recherche ou un changement de piste, aucun résidu (queue de "_t + juce::String (stA.taps) + " taps comprise)");
    }

    // 5. one preamp for EQ + FIR: a +6 dB low shelf FIR and a +6 dB peak EQ at 3 kHz need -6,1 dB, not -12,1
    {
        nx::StudioToolsState studio;
        state->set (true, a.id, 0.0);
        waitSettled (*state);
        auto lowShelf = bandIr (nx::hpeq::BandType::LowShelf, 100.0, 6.0, dxd, 150000);
        nx::FirLibrary::Entry c;
        lib->import (wavFile (t.tempDir.getChildFile ("C.wav"), { lowShelf, lowShelf }, dxd), c, e);
        state->set (true, c.id, 0.0);
        waitSettled (*state);
        const auto curve = state->curve();
        studio.setFir (true, curve, 0.0);
        const double firOnly = studio.eqPreampDb.load();
        const bool alone = studio.anyActive() && studio.firActive();
        auto bands = nx::hpeq::flatParametric();
        bands[3] = { nx::hpeq::BandType::Peak, 3000.0, 6.0, 1.0 };
        studio.setParametric (bands, true);
        const double joint = studio.eqPreampDb.load();
        studio.setFir (true, curve, 2.0);
        const double trimmed = studio.eqPreampDb.load();
        studio.setFir (false, {}, 0.0);
        studio.setParametric (nx::hpeq::flatParametric(), false);
        t.check (alone && std::abs (curve.peakDb - 6.0) < 0.05 && std::abs (firOnly + 6.1) < 0.06 && joint > -6.3 && joint < -6.0
                     && std::abs (trimmed - (joint + 2.0)) < 1e-9 && ! studio.anyActive(),
                 "préampli commun EQ + FIR : FIR seule "_t + juce::String (firOnly, 2) + " dB, FIR +6 dB à 100 Hz et EQ +6 dB à 3 kHz "
                     + juce::String (joint, 2) + " dB (et non -12,1), réglage fin +2 dB : " + juce::String (trimmed, 2) + " dB");
    }
}
