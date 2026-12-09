// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Integrated loudness, ITU-R BS.1770-4 / EBU R128, for ReplayGain 2 (reference -18 LUFS).
//  - K-weighting (head shelf + RLB high-pass) designed for the file's own rate, 44,1 kHz to 384 kHz and DSD's
//    decimated rate, from the standard's analogue prototype (the same derivation as libebur128): at 48 kHz it gives
//    the coefficients printed in the standard.
//  - 400 ms blocks every 100 ms; channel weights L / R / C 1, LFE out, surrounds 1,41 (WAV order: 5.1 = L R C LFE Ls Rs).
//  - Gating: -70 LUFS absolute, then -10 LU under the mean of what passed. The blocks are kept as a histogram of
//    0,1 LU steps: a track stores it (a few hundred bytes), an album's loudness is that of all its tracks' blocks.
#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

namespace nx::loudness
{

struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

/** The two K-weighting stages for `rate` (pre-filter shelf, then the RLB high-pass). */
inline std::array<Biquad, 2> kWeighting (double rate)
{
    std::array<Biquad, 2> k;
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        k[0] = { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0,
                 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / rate);
        const double a0 = 1.0 + K / Q + K * K;
        k[1] = { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
    }
    return k;
}

/** Block loudness histogram: bin i covers [-70 + 0,1 i, -70 + 0,1 (i + 1)) LUFS, up to +5. */
struct Histogram
{
    static constexpr int bins = 750;
    std::array<juce::uint32, bins> count {};

    void add (double blockLufs) noexcept
    {
        if (blockLufs < -70.0) return;                                   // the absolute gate
        count[(size_t) juce::jlimit (0, bins - 1, (int) std::floor ((blockLufs + 70.0) * 10.0))] += 1;
    }
    void add (const Histogram& o) noexcept { for (int i = 0; i < bins; ++i) count[(size_t) i] += o.count[(size_t) i]; }
    static double centre (int i) noexcept { return -70.0 + 0.1 * i + 0.05; }

    /** Gated integrated loudness (LUFS), NaN when nothing passed the gates (silence, too short). */
    double integrated() const noexcept
    {
        auto meanOver = [this] (double gate)
        {
            double energy = 0.0, n = 0.0;
            for (int i = 0; i < bins; ++i)
                if (count[(size_t) i] > 0 && centre (i) >= gate)
                {
                    energy += count[(size_t) i] * std::pow (10.0, (centre (i) + 0.691) / 10.0);
                    n += count[(size_t) i];
                }
            return n > 0.0 ? -0.691 + 10.0 * std::log10 (energy / n) : std::numeric_limits<double>::quiet_NaN();
        };
        const double ungated = meanOver (-70.0);
        return std::isfinite (ungated) ? meanOver (ungated - 10.0) : ungated;
    }

    /** "bin:count bin:count ..." (only the bins used). */
    juce::String toString() const
    {
        juce::String s;
        for (int i = 0; i < bins; ++i)
            if (count[(size_t) i] > 0) s << (s.isEmpty() ? "" : " ") << i << ":" << (int) count[(size_t) i];
        return s;
    }
    static Histogram fromString (const juce::String& s)
    {
        Histogram h;
        for (auto& item : juce::StringArray::fromTokens (s, " ", {}))
        {
            const int i = item.upToFirstOccurrenceOf (":", false, false).getIntValue();
            const auto c = (juce::uint32) juce::jmax (0, item.fromFirstOccurrenceOf (":", false, false).getIntValue());
            if (i >= 0 && i < bins) h.count[(size_t) i] += c;
        }
        return h;
    }
};

class Meter
{
public:
    Meter (double rate, int channels) : ch (juce::jlimit (1, 8, channels)), k (kWeighting (rate))
    {
        hop = juce::jmax (1, (int) std::llround (rate * 0.1));
        z.assign ((size_t) ch * 4, 0.0);
        for (int c = 0; c < ch; ++c)
            weight[(size_t) c] = ch >= 5 && c == 3 ? 0.0 : (ch >= 5 && c >= 4 ? 1.41 : 1.0);   // LFE out, surrounds +1,5 dB
    }

    /** Interleaved samples, full scale = 1. */
    void add (const double* x, int frames) noexcept
    {
        for (int i = 0; i < frames; ++i)
        {
            for (int c = 0; c < ch; ++c)
            {
                double v = x[(size_t) i * ch + c];
                double* s = z.data() + (size_t) c * 4;
                for (int st = 0; st < 2; ++st)                          // transposed direct form II
                {
                    const auto& q = k[(size_t) st];
                    const double y = q.b0 * v + s[st * 2];
                    s[st * 2] = q.b1 * v - q.a1 * y + s[st * 2 + 1];
                    s[st * 2 + 1] = q.b2 * v - q.a2 * y;
                    v = y;
                }
                quarter[(size_t) c] += v * v;
            }
            if (++filled == hop)
            {
                // a 400 ms block = the last 4 quarters of 100 ms
                double sum = 0.0;
                for (int c = 0; c < ch; ++c)
                {
                    auto& q = quarters[(size_t) c];
                    q[(size_t) (quartersSeen % 4)] = quarter[(size_t) c] / hop;
                    quarter[(size_t) c] = 0.0;
                    sum += weight[(size_t) c] * 0.25 * (q[0] + q[1] + q[2] + q[3]);
                }
                filled = 0;
                if (++quartersSeen >= 4 && sum > 0.0) histogram.add (-0.691 + 10.0 * std::log10 (sum));
            }
        }
    }

    const Histogram& blocks() const noexcept { return histogram; }
    double integrated() const noexcept { return histogram.integrated(); }

private:
    int ch, hop = 4800, filled = 0;
    juce::int64 quartersSeen = 0;
    std::array<Biquad, 2> k;
    std::vector<double> z;
    std::array<double, 8> weight {}, quarter {};
    std::array<std::array<double, 4>, 8> quarters {};
    Histogram histogram;
};

/** ReplayGain 2: the gain (dB) that brings `lufs` to -18 LUFS. EBU R128 tags (-23 LUFS) are 5 dB lower. */
inline double replayGainDb (double lufs) noexcept { return -18.0 - lufs; }
inline double r128ToReplayGainDb (int q78) noexcept { return q78 / 256.0 + 5.0; }

} // namespace nx::loudness
