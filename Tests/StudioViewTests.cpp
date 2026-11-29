// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Studio View: the live high-resolution spectrum (juce_dsp lives in its own file: its SIMD templates clash with the engine tests').
#include "TestFramework.h"
#include "../Source/Ext/AudioAnalyzer.h"
#include "../Source/DSP/HeadphoneEq.h"
#include "../Source/DSP/StageAir.h"
#include <cmath>

extern thread_local bool nxtest_countAllocations;
extern std::atomic<long> nxtest_allocationCount;

using namespace nxtest;

NX_TEST_SECTION (127, "Studio View : spectre en direct haute résolution (jusqu'à Nyquist), 0 allocation côté thread audio")
{
    constexpr double pi = juce::MathConstants<double>::pi;
    // 2. live spectrum (Studio View): a 30 kHz tone at 96 kHz lands at 30 kHz; the tap the audio thread writes allocates nothing
    {
        nx::AnalyzerTap tap;
        tap.rate = 96000.0;
        std::vector<float> st (4096 * 2);
        for (int i = 0; i < 4096; ++i) st[(size_t) i * 2] = st[(size_t) i * 2 + 1] = 0.5f * (float) std::sin (2.0 * pi * 30000.0 * i / 96000.0);
        nxtest_allocationCount = 0;
        nxtest_countAllocations = true;
        for (int k = 0; k < 4; ++k) tap.push (st.data() + (size_t) k * 2048, 1024);
        nxtest_countAllocations = false;
        const long allocs = nxtest_allocationCount.load();
        nx::AudioAnalyzer an (tap);
        an.update (0.033, true);
        const auto& fine = an.getFineSpectrum();
        int best = 1;
        for (int i = 1; i < (int) fine.size(); ++i) if (fine[(size_t) i] > fine[(size_t) best]) best = i;
        const double hz = best * 96000.0 / nx::AudioAnalyzer::fftSize;
        t.check ((int) fine.size() == nx::AudioAnalyzer::fftSize / 2 && std::abs (hz - 30000.0) < 50.0 && fine[(size_t) best] > -12.0 && allocs == 0,
                 "spectre haute résolution jusqu'à 48 kHz : raie à "_t + juce::String (hz, 0) + " Hz (" + juce::String (fine[(size_t) best], 1)
                     + " dB), 0 allocation côté thread audio"_t);
    }
}

NX_TEST_SECTION (128, "Profils casque : HD 650 et Momentum M2 alignés sur les courbes de référence de l'éditeur EQ (à 0,3 dB près)")
{
    // Points read on the reference curves (EQ editor screenshots, "HD650" and "MOMENTUM M2" presets): Hz -> dB.
    struct P { double hz, db; };
    const P m2[] = { { 10, -2.35 }, { 20, -1.97 }, { 30, -1.42 }, { 60, -0.11 }, { 100, -0.11 }, { 150, -0.98 }, { 200, -1.31 }, { 500, -0.38 }, { 1000, 0.05 }, { 2000, 0.87 },
                     { 3000, -1.26 }, { 4000, -0.22 }, { 6000, -2.02 }, { 8000, -1.26 }, { 10000, -0.66 }, { 20000, -0.05 } };
    const P hd[] = { { 10, 5.46 }, { 30, 4.86 }, { 60, 2.90 }, { 100, -0.98 }, { 150, -4.21 }, { 200, -5.03 }, { 500, -2.51 }, { 1000, -2.51 }, { 2000, -1.04 }, { 3000, -3.11 },
                     { 5000, -1.20 }, { 8000, 0.27 }, { 10000, 0.38 }, { 15000, -2.79 }, { 20000, -4.21 } };
    auto worst = [] (const char* id, const P* pts, size_t n)
    {
        const auto* p = nx::hpeq::find (id);
        double w = 99.0;
        if (p != nullptr)
        {
            w = 0.0;
            for (size_t i = 0; i < n; ++i) w = std::max (w, std::abs (nx::hpeq::responseDb (*p, 192000.0, pts[i].hz) - pts[i].db));   // the editor draws the analogue curve
        }
        return w;
    };
    const double wm = worst ("momentum-m2", m2, sizeof (m2) / sizeof (P)), wh = worst ("hd-650", hd, sizeof (hd) / sizeof (P));
    t.check (wm < 0.3 && wh < 0.3, "écart maximal à la courbe de référence : Momentum M2 "_t + juce::String (wm, 2) + " dB, HD 650 " + juce::String (wh, 2) + " dB");
}

NX_TEST_SECTION (129, "Stage Air : Mid / Side sans perte, Side seul, neutre sous 200 Hz, marge, bypass et réglages sans clic")
{
    constexpr double pi = juce::MathConstants<double>::pi;
    auto make = [] (double fs, bool on, int preset, double amount)
    {
        auto st = std::make_shared<nx::StageAirState>();
        st->set (on, preset, amount);
        auto pr = std::make_unique<nx::StageAirProcessor> (st);
        pr->prepare (fs, 2, 512);
        return std::make_pair (st, std::move (pr));
    };
    auto run = [] (nx::StageAirProcessor& pr, std::vector<double>& l, std::vector<double>& r)
    {
        for (size_t at = 0; at < l.size(); at += 512)
        {
            double* ch[2] = { l.data() + at, r.data() + at };
            pr.process (ch, 2, (int) std::min<size_t> (512, l.size() - at));
        }
    };
    auto rms = [] (const std::vector<double>& v, size_t from)
    {
        double s = 0.0;
        for (size_t i = from; i < v.size(); ++i) s += v[i] * v[i];
        return std::sqrt (s / (double) (v.size() - from));
    };

    // 1. at rest, or at intensity 0: bit-identical, and the processor bypasses itself
    juce::Random rnd (7);
    std::vector<double> l0 (44100), r0 (44100);
    for (size_t i = 0; i < l0.size(); ++i) { l0[i] = rnd.nextDouble() * 1.8 - 0.9; r0[i] = 0.6 * l0[i] + 0.4 * (rnd.nextDouble() - 0.5); }
    bool identical = true;
    for (auto [on, amount] : { std::pair<bool, double> { false, 1.0 }, { true, 0.0 } })
    {
        auto [st, pr] = make (96000.0, on, 1, amount);
        auto l = l0, r = r0;
        run (*pr, l, r);
        identical = identical && l == l0 && r == r0;
    }
    auto [offState, offProc] = make (96000.0, false, 1, 1.0);
    t.check (identical && offProc->isBypassed(), "Stage Air au repos ou à 0 % : sortie identique à l'entrée au bit près, processeur contourné"_t);

    // 2. Mid intact: a mono signal comes out mono (L == R, bit for bit), scaled by the headroom trim only
    {
        auto [st, pr] = make (352800.0, true, 1, 1.0);
        std::vector<double> l (352800), r;
        for (size_t i = 0; i < l.size(); ++i) l[i] = 0.5 * std::sin (2.0 * pi * 1000.0 * (double) i / 352800.0) + 0.2 * std::sin (2.0 * pi * 80.0 * (double) i / 352800.0);
        r = l;
        const auto in = l;
        run (*pr, l, r);
        const double trim = std::pow (10.0, nx::air::presets()[1].trimDb / 20.0);
        double worstErr = 0.0;
        for (size_t i = 300000; i < l.size(); ++i) worstErr = std::max (worstErr, std::abs (l[i] - in[i] * trim));
        t.check (l == r && worstErr < 1e-12, "Mid intact : un signal mono reste mono et ne reçoit que la marge de "_t + juce::String (nx::air::presets()[1].trimDb, 1) + " dB (écart " + juce::String (worstErr, 14) + ")");
    }

    // 3. Side response (L = -R sine), relative to the trim: neutral below 200 Hz, the preset's opening at the top, at 44.1 kHz and DXD
    {
        juce::String table;
        bool ok = true;
        for (double fs : { 44100.0, 352800.0 })
            for (int pi_ = 0; pi_ < 3; ++pi_)
            {
                const auto& p = nx::air::presets()[(size_t) pi_];
                auto gainAt = [&] (double hz)
                {
                    auto [st, pr] = make (fs, true, pi_, 1.0);
                    std::vector<double> l ((size_t) fs), r;
                    for (size_t i = 0; i < l.size(); ++i) l[i] = 0.4 * std::sin (2.0 * pi * hz * (double) i / fs);
                    r = l;
                    for (auto& v : r) v = -v;
                    const auto in = l;
                    run (*pr, l, r);
                    return 20.0 * std::log10 (rms (l, l.size() / 2) / rms (in, in.size() / 2)) - p.trimDb;
                };
                const double g100 = gainAt (100.0), g200 = gainAt (200.0), g10k = gainAt (10000.0), top = p.airDb + p.bodyDb;
                ok = ok && std::abs (g100) < 0.05 && std::abs (g200) < 0.12 && g10k > 0.9 * top - 0.25 && g10k < top + 0.05;
                table << (fs > 100000.0 ? "DXD " : "44,1 ") << p.id << " " << juce::String (g100, 2) << "/" << juce::String (g200, 2) << "/" << juce::String (g10k, 2) << "  ";
            }
        t.check (ok, "Côté Side seul : 100 Hz et 200 Hz neutres, ouverture du preset à 10 kHz (dB à 100 Hz / 200 Hz / 10 kHz) : "_t + table);
    }

    // 4. headroom: correlated stereo (a mix) never peaks higher than the input; 0 allocation on the audio thread
    {
        auto [st, pr] = make (96000.0, true, 2, 1.0);
        auto l = l0, r = r0;
        l.resize (96000, 0.0); r.resize (96000, 0.0);
        for (size_t i = 44100; i < l.size(); ++i) { l[i] = l[i - 44100]; r[i] = r[i - 44100]; }
        const auto peakIn = std::max (*std::max_element (l.begin(), l.end()), -*std::min_element (l.begin(), l.end()));
        nxtest_allocationCount = 0;
        nxtest_countAllocations = true;
        run (*pr, l, r);
        nxtest_countAllocations = false;
        double peakOut = 0.0;
        for (size_t i = 0; i < l.size(); ++i) peakOut = std::max ({ peakOut, std::abs (l[i]), std::abs (r[i]) });
        t.check (peakOut <= peakIn && nxtest_allocationCount.load() == 0,
                 "Marge : crête en sortie "_t + juce::String (20.0 * std::log10 (peakOut / peakIn), 2) + " dB par rapport à l'entrée (Wide Stage, 100 %), "
                 + juce::String ((int) nxtest_allocationCount.load()) + " allocation côté audio");
    }

    // 5. no click: switching on and off, changing intensity and preset move the signal no faster than the signal itself
    {
        constexpr double fs = 96000.0;
        auto [st, pr] = make (fs, false, 1, 1.0);
        std::vector<double> l ((size_t) fs * 4), r;
        for (size_t i = 0; i < l.size(); ++i) l[i] = 0.5 * std::sin (2.0 * pi * 6000.0 * (double) i / fs);
        r = l;
        for (size_t i = 0; i < r.size(); ++i) r[i] = 0.5 * std::sin (2.0 * pi * 6000.0 * (double) i / fs + 1.1);       // side content too
        const auto inL = l;
        double maxIn = 0.0;
        for (size_t i = 1; i < l.size(); ++i) maxIn = std::max (maxIn, std::abs (inL[i] - inL[i - 1]));
        double maxOut = 0.0, prev = 0.0;
        for (size_t at = 0; at < l.size(); at += 512)
        {
            const double sec = (double) at / fs;
            if (sec >= 0.5 && sec < 0.5 + 512.0 / fs) st->set (true, 1, 1.0);          // on
            if (sec >= 1.5 && sec < 1.5 + 512.0 / fs) st->set (true, 1, 0.3);          // intensity
            if (sec >= 2.0 && sec < 2.0 + 512.0 / fs) st->set (true, 2, 0.3);          // preset
            if (sec >= 3.0 && sec < 3.0 + 512.0 / fs) st->set (false, 2, 0.3);         // off
            double* ch[2] = { l.data() + at, r.data() + at };
            pr->process (ch, 2, 512);
            for (size_t i = at; i < at + 512; ++i) { if (i > 0) maxOut = std::max (maxOut, std::abs (l[i] - prev)); prev = l[i]; }
        }
        t.check (maxOut <= maxIn * 1.3 && pr->isBypassed(),
                 "Sans clic : pente maximale en sortie "_t + juce::String (maxOut / maxIn, 3) + " x celle du signal (mise en marche, intensité, preset, arrêt) ; contourné à la fin"_t);
    }
}
