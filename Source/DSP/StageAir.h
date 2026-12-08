// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Stage Air: opens the stage of a very frontal output stage (THX AAA dongles such as the FiiO KA17), in 64 bits.
//   Mid / Side, lossless: M = (L + R) / 2, S = (L - R) / 2, L = M + S, R = M - S. Only S is filtered; the processor adds
//   the filtered part back as a difference (L += d, R -= d with d = filtered(S) - S), so with the stage at rest the
//   output is bit-identical to the input, and M (voice, kick, 808) is never touched.
//   No Haas delay, no all-pass, no reverb: two RBJ high shelves in series on S, minimum phase, Q 0.55 / 0.5 (no
//   overshoot, so the gain at 20 kHz is the gain written in the preset):
//     body  +0.5 .. +1.0 dB from ~1 kHz up (0.04 dB at 200 Hz: S stays neutral below ~200 Hz)
//     air   +1.0 .. +2.0 dB around 2.5 .. 3.5 kHz (the "ouverture" of the reverb tails, air and side harmonics)
//   Headroom: a trim (-1.0 .. -2.0 dB) on both channels, as large as the boost up to 2 dB. The pathological case
//   (full-scale, hard anti-phase treble) could still gain up to boost - trim; real stereo never does.
//   Intensity 0..100 %: scales every gain in dB. Everything (intensity, preset, on/off) goes through a 30 ms one-pole
//   smoother of the 5 parameters, the coefficients are redesigned every 32 samples, the trim is ramped sample by
//   sample: no click, no zipper. Switched off, the gains fade to exactly 0 and the processor bypasses itself.
// Not for DSD native / DoP: those streams are never converted for this stage, so it simply does not apply to them.
// prepare() allocates nothing; process() is real-time safe.
#pragma once

#include "../Engine/DspChain.h"
#include "../Core/Text.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>

namespace nx
{
namespace air
{

struct Preset
{
    const char* id;
    const char* name;          // French key of the i18n dictionary
    double airDb, airHz;       // Side high shelf (the opening)
    double bodyDb, bodyHz;     // Side high shelf, very low (the 200 Hz neutral floor is checked by the bench)
    double trimDb;             // headroom compensation, both channels (negative)
};

inline const std::array<Preset, 3>& presets()
{
    static const std::array<Preset, 3> p { {
        { "subtle",   "Subtle Air",         1.0, 3500.0, 0.0, 1000.0, -1.0 },
        { "thx-ka17", "THX / KA17 Stage",   1.5, 3000.0, 0.5, 1000.0, -2.0 },
        { "wide",     "Wide Stage",         2.0, 2500.0, 1.0, 1000.0, -2.0 },
    } };
    return p;
}

} // namespace air

struct StageAirState
{
    std::atomic<bool> enabled { false };
    std::atomic<int> preset { 1 };               // index in air::presets(): THX / KA17 Stage by default
    std::atomic<double> intensity { 1.0 };       // 0 .. 1 (shown 0 .. 100 %)

    void set (bool on, int presetIndex, double amount)
    {
        preset = std::clamp (presetIndex, 0, (int) air::presets().size() - 1);
        intensity = std::clamp (amount, 0.0, 1.0);
        enabled = on;
    }
    const air::Preset& current() const noexcept { return air::presets()[(size_t) std::clamp (preset.load(), 0, (int) air::presets().size() - 1)]; }
};

class StageAirProcessor : public DspProcessor
{
public:
    explicit StageAirProcessor (std::shared_ptr<StageAirState> s) : state (std::move (s)) {}

    juce::String getName() const override
    {
        return "Stage Air " + tr (juce::String (state->current().name)) + " " + juce::String (juce::roundToInt (state->intensity.load() * 100.0)) + " %";
    }
    juce::String getDescription() const override { return "Ouvre la scène sur le canal Side seulement (Mid intact), 64 bits"_t; }
    bool isBypassed() const noexcept override { return ! stereo || (! state->enabled.load() && ! audible.load (std::memory_order_relaxed)); }

    bool prepare (double sampleRate, int numChannels, int) override
    {
        fs = sampleRate;
        stereo = numChannels == 2;
        smooth = 1.0 - std::exp (-(double) controlPeriod / (0.030 * fs));
        reset();
        return true;
    }

    void reset() noexcept override
    {
        z1[0] = z1[1] = z2[0] = z2[1] = 0.0;
        cur = {};
        designed = false;
        gain = 1.0;
        tick = 0;
        audible.store (false, std::memory_order_relaxed);
    }

    void process (double* const* ch, int numChannels, int numFrames) noexcept override
    {
        if (numChannels != 2) return;
        const bool on = state->enabled.load();
        if (! audible.load (std::memory_order_relaxed)) { if (! on) return; reset(); cur.airHz = target (on).airHz; cur.bodyHz = target (on).bodyHz; }
        double* l = ch[0];
        double* r = ch[1];
        for (int i = 0; i < numFrames; ++i)
        {
            if (tick == 0) controlStep (on);
            tick = (tick + 1) % controlPeriod;
            gain += gainStep;
            if (identity)                                           // all gains exactly 0: nothing to add, nothing to trim
                continue;
            const double s = (l[i] - r[i]) * 0.5;
            double y = s;
            y = run (0, s, body);
            y = run (1, y, airC);
            const double d = y - s;                                 // what the shelves add to Side
            l[i] = (l[i] + d) * gain;
            r[i] = (r[i] - d) * gain;
        }
        audible.store (! (identity && ! on), std::memory_order_relaxed);
    }

private:
    static constexpr int controlPeriod = 32;
    struct Coef { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct Params { double airDb = 0, airHz = 3000, bodyDb = 0, bodyHz = 1000, trimDb = 0; };

    Params target (bool on) const noexcept
    {
        const auto& p = state->current();
        const double k = on ? state->intensity.load() : 0.0;
        return { p.airDb * k, p.airHz, p.bodyDb * k, p.bodyHz, p.trimDb * k };
    }

    double run (int stage, double x, const Coef& k) noexcept     // transposed direct form II
    {
        const double y = k.b0 * x + z1[stage];
        z1[stage] = k.b1 * x - k.a1 * y + z2[stage];
        z2[stage] = k.b2 * x - k.a2 * y;
        return y;
    }

    void controlStep (bool on) noexcept
    {
        const auto t = target (on);
        auto toward = [this] (double& v, double goal) { v += smooth * (goal - v); if (std::abs (goal - v) < 1e-6) v = goal; };
        toward (cur.airDb, t.airDb); toward (cur.airHz, t.airHz);
        toward (cur.bodyDb, t.bodyDb); toward (cur.bodyHz, t.bodyHz);
        toward (cur.trimDb, t.trimDb);
        identity = cur.airDb == 0.0 && cur.bodyDb == 0.0 && cur.trimDb == 0.0;
        if (! identity || ! designed)
        {
            airC = shelf (cur.airHz, cur.airDb, 0.55);
            body = shelf (cur.bodyHz, cur.bodyDb, 0.5);
            designed = true;
        }
        const double goal = cur.trimDb == 0.0 ? 1.0 : std::pow (10.0, cur.trimDb / 20.0);
        gainStep = (goal - gain) / (double) controlPeriod;
        if (identity) { gain = goal; gainStep = 0.0; z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
    }

    Coef shelf (double hz, double db, double q) const noexcept       // RBJ high shelf, exact identity at 0 dB
    {
        if (db == 0.0) return {};
        constexpr double pi = 3.14159265358979323846;
        const double a = std::pow (10.0, db / 40.0), w = 2.0 * pi * std::min (hz, 0.45 * fs) / fs;
        const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q), sq = 2.0 * std::sqrt (a) * alpha;
        const double a0 = (a + 1.0) - (a - 1.0) * cw + sq;
        return { a * ((a + 1.0) + (a - 1.0) * cw + sq) / a0, -2.0 * a * ((a - 1.0) + (a + 1.0) * cw) / a0, a * ((a + 1.0) + (a - 1.0) * cw - sq) / a0,
                 2.0 * ((a - 1.0) - (a + 1.0) * cw) / a0, ((a + 1.0) - (a - 1.0) * cw - sq) / a0 };
    }

    std::shared_ptr<StageAirState> state;
    double fs = 48000.0, smooth = 0.0;
    bool stereo = true, designed = false, identity = true;
    Params cur;
    Coef body, airC;
    double z1[2] {}, z2[2] {};
    double gain = 1.0, gainStep = 0.0;
    int tick = 0;
    std::atomic<bool> audible { false };
};

} // namespace nx
