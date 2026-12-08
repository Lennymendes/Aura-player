// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// FIR convolution engine (64-bit, partitioned): exactness against the direct sum, delays, known filters at 44,1 and
// 384 kHz, the 2x2 True Stereo matrix, reset, a late worker, no allocation, and the CPU cost.
#include "TestFramework.h"
#include "../Source/DSP/Convolver.h"
#include "../Source/DSP/FilterDesign.h"
#include "../Source/DSP/HeadphoneEq.h"
#include <complex>
#include <limits>
#include <random>

extern thread_local bool nxtest_countAllocations;
extern std::atomic<long> nxtest_allocationCount;
namespace nxtest { double threadCpuSeconds(); }

namespace
{
    using nx::dsp::Convolver;
    using nx::dsp::FirPath;

    /** Runs `x` (planar) through `cv` in callbacks of varying size; returns the output. */
    std::vector<std::vector<double>> run (Convolver& cv, std::vector<std::vector<double>> x, std::vector<int> sizes = { 37, 512, 1, 4096, 129, 2000 })
    {
        const int n = (int) x[0].size();
        size_t k = 0;
        for (int at = 0; at < n;)
        {
            const int len = std::min (sizes[k++ % sizes.size()], n - at);
            std::vector<double*> ptrs;
            for (auto& c : x) ptrs.push_back (c.data() + at);
            cv.process (ptrs.data(), (int) ptrs.size(), len);
            at += len;
        }
        return x;
    }

    std::vector<double> noise (int n, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::uniform_real_distribution<double> d (-0.5, 0.5);
        std::vector<double> v ((size_t) n);
        for (auto& s : v) s = d (rng);
        return v;
    }

    /** Amplitude of the f component of y (least squares over its second half). */
    double amplitudeAt (const std::vector<double>& y, double f, double fs)
    {
        // y ~ a cos + b sin: the 2x2 normal equations (cos and sin are not orthogonal over a partial period)
        const double w = 2.0 * juce::MathConstants<double>::pi * f / fs;
        double cc = 0.0, ss = 0.0, cs = 0.0, yc = 0.0, ys = 0.0;
        for (size_t i = y.size() / 2; i < y.size(); ++i)
        {
            const double c = std::cos (w * (double) i), s = std::sin (w * (double) i);
            cc += c * c; ss += s * s; cs += c * s; yc += y[i] * c; ys += y[i] * s;
        }
        const double det = cc * ss - cs * cs, a = (yc * ss - ys * cs) / det, b = (ys * cc - yc * cs) / det;
        return std::sqrt (a * a + b * b);
    }
}

NX_TEST_SECTION (136, "Convolution FIR 64 bits : exactitude, retards, filtres connus, matrice 2x2, reprise, temps réel")
{
    // 1. Dirac: the input exactly, latency() samples late, at every rate (head-only and head + tail sizes)
    {
        bool ok = true;
        juce::String lat;
        for (const double fs : { 44100.0, 96000.0, 192000.0, 384000.0 })
        {
            Convolver cv;
            ok = cv.prepare (fs, 2, { { 0, 0, { 1.0 } }, { 1, 1, { 1.0 } } }, Convolver::Mode::Synchronous) && ok;
            const auto x = noise (20000, 1);
            const auto y = run (cv, { x, x });
            const int L = cv.latency();
            double err = 0.0;
            for (int i = 0; i < 20000; ++i) err = std::max (err, std::abs (y[0][(size_t) i] - (i >= L ? x[(size_t) (i - L)] : 0.0)));
            ok = ok && err < 1e-15 && L == Convolver::headBlockFor (fs);
            lat << juce::String (fs / 1000.0, 1) << " kHz " << L << " éch. (" << juce::String (1000.0 * L / fs, 2) << " ms)  ";
        }
        t.check (ok, "Dirac : sortie = entrée à moins de 1e-15 près, avec la latence d'un bloc de tête : "_t + lat);
    }

    // 2. pure delays of K samples, in the head and far in the tail (threaded and synchronous)
    {
        bool ok = true;
        double worst = 0.0;
        for (const auto mode : { Convolver::Mode::Threaded, Convolver::Mode::Synchronous })
            for (const int K : { 5, 777, 30000, 140000 })
            {
                Convolver cv;
                std::vector<double> ir ((size_t) K + 1, 0.0);
                ir.back() = 1.0;
                ok = cv.prepare (44100.0, 1, { { 0, 0, ir } }, mode) && ok;
                const auto x = noise (K + 60000, 2);
                std::vector<std::vector<double>> y;
                if (mode == Convolver::Mode::Threaded)
                {
                    // paced roughly like a device: the worker gets its time
                    y = { x };
                    for (int at = 0; at < (int) x.size(); at += 4096)
                    {
                        double* p[1] = { y[0].data() + at };
                        cv.process (p, 1, std::min (4096, (int) x.size() - at));
                        juce::Thread::sleep (1);
                    }
                }
                else y = run (cv, { x });
                const int L = cv.latency();
                for (int i = 0; i < (int) x.size(); ++i)
                    worst = std::max (worst, std::abs (y[0][(size_t) i] - (i >= K + L ? x[(size_t) (i - K - L)] : 0.0)));
            }
        t.check (ok && worst < 1e-14, "retard pur de K = 5 / 777 / 30 000 / 140 000 échantillons : décalage exact (écart max "_t + juce::String (worst, 18) + "), fil de queue et mode synchrone");
    }

    // 3. a long random IR against the direct sum (spot checks), both modes, with a late worker forcing the fallback
    {
        const int L = 100000;
        const auto ir = noise (L, 3);
        const auto x = noise (160000, 4);
        double worst = 0.0;
        int late = 0;
        bool ok = true;
        for (int pass = 0; pass < 3; ++pass)
        {
            Convolver cv;
            ok = cv.prepare (48000.0, 1, { { 0, 0, ir } }, pass == 1 ? Convolver::Mode::Synchronous : Convolver::Mode::Threaded) && ok;
            if (pass == 2) cv.workerDelayMs = 30;      // a machine too slow: the calling thread takes over
            const auto y = run (cv, { x });
            const int lat = cv.latency();
            for (int s = 0; s < 400; ++s)
            {
                const int i = lat + (int) ((juce::int64) s * 397 % (160000 - lat));
                double ref = 0.0;
                const int n = i - lat;
                for (int k = 0; k < L && k <= n; ++k) ref += ir[(size_t) k] * x[(size_t) (n - k)];
                worst = std::max (worst, std::abs (y[0][(size_t) i] - ref));
            }
            if (pass == 2) late = cv.lateBlocks.load();
        }
        t.check (ok && worst < 1e-11 && late > 0,
                 "IR aléatoire de 100 000 taps = somme directe (écart max "_t + juce::String (worst, 16) + ") : fil de queue, synchrone, et fil de queue en retard ("
                     + juce::String (late) + " blocs repris par le fil appelant)");
    }

    // 4. known filters at 44,1 and 384 kHz: an RBJ peak (its impulse response) and a Kaiser low pass, measured on sines
    {
        double worstPeak = 0.0, worstLp = 0.0;
        for (const double fs : { 44100.0, 384000.0 })
        {
            const int taps = fs > 100000.0 ? 131072 : 16384;
            // peak +6 dB at 1 kHz, Q 1.41: the biquad's impulse response, long enough to have decayed below 1e-15
            const nx::hpeq::Band band { nx::hpeq::BandType::Peak, 1000.0, 6.0, 1.41 };
            nx::hpeq::Coeffs c[4];
            nx::hpeq::sections (&band, 1, fs, c, 4);
            std::vector<double> peak ((size_t) taps);
            double z1 = 0.0, z2 = 0.0;
            for (int i = 0; i < taps; ++i)
            {
                const double in = i == 0 ? 1.0 : 0.0, out = c[0].b0 * in + z1;
                z1 = c[0].b1 * in - c[0].a1 * out + z2;
                z2 = c[0].b2 * in - c[0].a2 * out;
                peak[(size_t) i] = out;
            }
            const auto lp = nx::dsp::designLowpass (fs > 100000.0 ? 4001 : 501, 8000.0 / (fs / 2.0), 140.0);
            for (const double f : { 100.0, 700.0, 1000.0, 1400.0, 5000.0, 12000.0 })
            {
                const int n = (int) fs / 2 + taps;
                std::vector<double> s ((size_t) n);
                for (int i = 0; i < n; ++i) s[(size_t) i] = 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * f * i / fs);
                Convolver a, b;
                a.prepare (fs, 1, { { 0, 0, peak } }, Convolver::Mode::Synchronous);
                b.prepare (fs, 1, { { 0, 0, lp } }, Convolver::Mode::Synchronous);
                const double gp = 20.0 * std::log10 (amplitudeAt (run (a, { s })[0], f, fs) / 0.5);
                worstPeak = std::max (worstPeak, std::abs (gp - nx::hpeq::responseDb (&band, 1, fs, f)));
                // theory for the FIR: |sum h[n] e^-jwn|
                std::complex<double> hsum = 0.0;
                for (size_t k = 0; k < lp.size(); ++k) hsum += lp[k] * std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * f / fs * (double) k);
                const double gl = amplitudeAt (run (b, { s })[0], f, fs) / 0.5;
                if (std::abs (hsum) > 1e-5) worstLp = std::max (worstLp, std::abs (20.0 * std::log10 (gl / std::abs (hsum))));
            }
        }
        t.check (worstPeak < 0.001 && worstLp < 0.001,
                 "filtres connus à 44,1 et 384 kHz : peaking RBJ (écart "_t + juce::String (worstPeak, 6) + " dB) et passe-bas Kaiser (écart "
                     + juce::String (worstLp, 6) + " dB) mesurés sur sinus = théorie");
    }

    // 5. True Stereo 2x2: LL, LR, RL, RR each a different gain and delay; crosstalk exactly where it belongs
    {
        auto imp = [] (int at, double g) { std::vector<double> v ((size_t) at + 1, 0.0); v.back() = g; return v; };
        Convolver cv;
        const bool ok = cv.prepare (96000.0, 2, { { 0, 0, imp (0, 1.0) }, { 0, 1, imp (10, 0.5) }, { 1, 0, imp (20, -0.25) }, { 1, 1, imp (50000, 0.8) } },
                                    Convolver::Mode::Synchronous);
        const auto xl = noise (90000, 5), xr = noise (90000, 6);
        const auto y = run (cv, { xl, xr });
        const int Lt = cv.latency();
        double err = 0.0;
        auto at = [] (const std::vector<double>& v, int i) { return i >= 0 ? v[(size_t) i] : 0.0; };
        for (int i = 0; i < 90000; ++i)
        {
            const int n = i - Lt;
            err = std::max (err, std::abs (y[0][(size_t) i] - (n >= 0 ? at (xl, n) - 0.25 * at (xr, n - 20) : 0.0)));
            err = std::max (err, std::abs (y[1][(size_t) i] - (n >= 0 ? 0.5 * at (xl, n - 10) + 0.8 * at (xr, n - 50000) : 0.0)));
        }
        t.check (ok && err < 1e-14, "matrice True Stereo 2x2 : L→L, L→R, R→L, R→R exacts, diaphonie là où elle doit être (écart "_t + juce::String (err, 18) + ")");
    }

    // 6. reset (seek, track change): nothing of the previous music comes out afterwards, even its far tail
    {
        Convolver cv;
        cv.prepare (44100.0, 1, { { 0, 0, noise (120000, 7) } }, Convolver::Mode::Threaded);
        run (cv, { noise (100000, 8) });
        cv.reset();
        const auto y = run (cv, { std::vector<double> (150000, 0.0) });
        double peak = 0.0;
        for (double v : y[0]) peak = std::max (peak, std::abs (v));
        t.check (peak == 0.0, "reprise (recherche, changement de piste) : aucun résidu de la musique précédente, queue de 120 000 taps comprise"_t);
    }

    // 7. no allocation while processing, in real time: stereo 65 536 taps at 96 kHz and 131 072 taps at 384 kHz, paced
    //    as a device would (blocks of 512), the worker on its own thread; CPU time of the audio thread and synchronous cost
    {
        juce::String report;
        bool ok = true;
        for (const auto& [fs, taps] : { std::pair<double, int> { 96000.0, 65536 }, { 384000.0, 131072 } })
        {
            const std::vector<FirPath> st { { 0, 0, noise (taps, 9) }, { 1, 1, noise (taps, 10) } };
            Convolver cv;
            ok = cv.prepare (fs, 2, st, Convolver::Mode::Threaded) && ok;
            const int block = 512, seconds = 2, blocks = (int) (fs * seconds / block);
            std::vector<double> l ((size_t) block), r ((size_t) block);
            double* io[2] = { l.data(), r.data() };
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const double c0 = nxtest::threadCpuSeconds();
            nxtest_allocationCount = 0;
            bool finite = true;
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i) l[(size_t) i] = r[(size_t) i] = 0.1 * std::sin (0.01 * (b * block + i));
                nxtest_countAllocations = true;
                cv.process (io, 2, block);
                nxtest_countAllocations = false;
                finite = finite && std::isfinite (l[0]) && std::isfinite (r[(size_t) block - 1]);
                // keep to real time: wait until this block's time has passed
                const double due = start + 1000.0 * (b + 1) * block / fs;
                while (juce::Time::getMillisecondCounterHiRes() < due) juce::Thread::sleep (1);
            }
            const double audioCpu = nxtest::threadCpuSeconds() - c0;
            const long allocs = nxtest_allocationCount.load();
            // all of it on one thread (the decoder's synchronous mode), as fast as possible
            Convolver sync;
            sync.prepare (fs, 2, st, Convolver::Mode::Synchronous);
            const double s0 = nxtest::threadCpuSeconds();
            const auto w0 = juce::Time::getMillisecondCounterHiRes();
            for (int b = 0; b < blocks; ++b) sync.process (io, 2, block);
            const double syncCpu = c0 >= 0.0 ? nxtest::threadCpuSeconds() - s0 : (juce::Time::getMillisecondCounterHiRes() - w0) / 1000.0;
            const double audioPct = 100.0 * audioCpu / seconds, syncPct = 100.0 * syncCpu / seconds;
            ok = ok && allocs == 0 && finite && syncPct < 60.0 && (c0 < 0.0 || audioPct < 35.0);
            report << juce::String (fs / 1000.0, 0) << " kHz " << taps << " taps : fil audio " << (c0 >= 0.0 ? juce::String (audioPct, 1) + " %" : juce::String ("n.d."))
                   << ", tout sur un fil " << juce::String (syncPct, 1) << " %, retards " << cv.lateBlocks.load() << ", allocations " << (int) allocs << " ; ";
        }
        t.check (ok, "temps réel (blocs de 512, fil de queue séparé), 0 allocation, temps CPU / temps audio : "_t + report);
    }

    // 8. invalid input: refused with a message, no crash
    {
        Convolver cv;
        juce::String e1, e2, e3;
        const bool r1 = cv.prepare (48000.0, 2, { { 0, 5, { 1.0 } } }, Convolver::Mode::Synchronous, &e1);
        const bool r2 = cv.prepare (48000.0, 1, { { 0, 0, { 1.0, std::numeric_limits<double>::quiet_NaN() } } }, Convolver::Mode::Synchronous, &e2);
        const bool r3 = cv.prepare (48000.0, 1, { { 0, 0, {} } }, Convolver::Mode::Synchronous, &e3);
        double* none[1] = { nullptr };
        cv.process (none, 1, 0);
        t.check (! r1 && ! r2 && ! r3 && e1.isNotEmpty() && e2.isNotEmpty() && e3.isNotEmpty() && ! cv.isPrepared(),
                 "filtre invalide (canal hors flux, NaN, vide) : refusé avec un message, rien ne plante ("_t + e2 + ")");
    }
}
