// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Studio tools of the player bar: listening checks used in mastering, applied in 64 bits after the decoder.
//   Mono (L+R)      both channels carry (L + R) / 2
//   Solo Mid / Side M = (L + R) / 2 or S = (L − R) / 2 on both channels
//   Phase (Ø)       polarity inversion of both channels (absolute phase)
//   Smart crossfeed Bauer stereophonic-to-binaural crossfeed (bs2b, 700 Hz / 4.5 dB), off by itself in mono
//   Headphone EQ    an Aura profile (HeadphoneEq.h) or an OPRA one, bypass switch
//   Parametric EQ   7 to 20 bands edited by hand, in series after the headphone EQ; one preamp: the lower of the
//                   profile's own and the one that cancels the peak of the combined curve (no clipping)
// Any EQ change (profile, band, switch) is crossfaded over 20 ms between two filter banks: no click, no pop; so is a
// change of listening (Mono / Mid / Side, crossfeed, polarity).
// Any active tool takes the stream out of bit-perfect (the Signal Path says so); all off = bypassed.
// The switches are atomics read by the audio thread: toggling never rebuilds the chain.
#pragma once

#include "../Engine/DspChain.h"
#include "HeadphoneEq.h"
#include "../Core/Text.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace nx
{

struct StudioToolsState
{
    enum class Monitor { Stereo, Mono, MidSolo, SideSolo };
    std::atomic<Monitor> monitor { Monitor::Stereo };
    std::atomic<bool> invertPhase { false };
    std::atomic<bool> crossfeed { false };

    // headphone profile: an Aura preset (eqPreset = its index in hpeq::presets()) or an OPRA profile (eqPreset = -1,
    // headphone().id set), or none. Bypass keeps the choice. Message thread only, except the atomics.
    struct HeadphoneProfile
    {
        juce::String id, name, maker, author, details;   // OPRA: id "vendor:model::profile", author, details
        std::vector<hpeq::Band> bands;
        double preampDb = 0.0;                            // the profile's own preamp (OPRA gain_db; 0 for Aura presets)
        bool isOpra() const { return id.isNotEmpty(); }
        juce::String displayName() const { return (maker + " " + name).trim(); }
    };
    static constexpr int maxHeadphoneBands = 24;
    std::atomic<int> eqPreset { -1 };
    std::atomic<bool> eqBypass { false };
    std::atomic<bool> autoHeadroom { true };
    std::atomic<double> eqPreampDb { 0.0 };              // applied: min (profile preamp, - peak of the combined curve)
    std::atomic<double> eqProfilePreampDb { 0.0 };       // the profile's own
    std::atomic<int> eqVersion { 0 };                    // + 1 at every change the audio thread must pick up

    StudioToolsState() { peqBands = hpeq::flatParametric(); publish(); }

    bool hasHeadphone() const noexcept { return hpChosen.load(); }
    bool eqActive() const noexcept { return hpChosen.load() && ! eqBypass.load(); }
    bool peqActive() const noexcept { return peqEnabled.load(); }
    bool anyActive() const noexcept { return monitor.load() != Monitor::Stereo || invertPhase.load() || crossfeed.load() || eqActive() || peqActive() || firActive(); }

    // FIR convolution (it runs at the end of the chain): its magnitude curve, so the one preamp here covers EQ + FIR
    // together, plus its manual trim. Message thread only, except firActive().
    struct FirCurve
    {
        std::vector<double> freqs, db;      // ascending, log-spaced; worst case over the outputs
        double peakDb = 0.0, peakHz = 1000.0;
    };
    void setFir (bool on, FirCurve curve, double trimDb)
    {
        fir = std::move (curve);
        firOn = on && fir.freqs.size() >= 2;
        firTrimDb = juce::jlimit (-12.0, 6.0, trimDb);
        updateHeadroom();
    }
    bool firActive() const noexcept { return firOn.load(); }
    double firTrim() const noexcept { return firTrimDb; }
    const FirCurve& firCurve() const noexcept { return fir; }
    /** The FIR's dB at f (linear in log f between its points). */
    double firDb (double f) const
    {
        const auto& x = fir.freqs;
        if (x.size() < 2) return 0.0;
        if (f <= x.front()) return fir.db.front();
        if (f >= x.back()) return fir.db.back();
        const auto i = (size_t) (std::upper_bound (x.begin(), x.end(), f) - x.begin());
        const double t = std::log (f / x[i - 1]) / std::log (x[i] / x[i - 1]);
        return fir.db[i - 1] + t * (fir.db[i] - fir.db[i - 1]);
    }
    const hpeq::Preset* eqPresetInfo() const noexcept
    {
        const int i = eqPreset.load();
        return i >= 0 && i < (int) hpeq::presets().size() ? &hpeq::presets()[(size_t) i] : nullptr;
    }
    const HeadphoneProfile& headphone() const noexcept { return hp; }

    /** Message thread: chooses an Aura headphone preset (-1 = none). */
    void setEq (int index, bool bypass)
    {
        HeadphoneProfile p;
        const bool valid = index >= 0 && index < (int) hpeq::presets().size();
        if (valid)
        {
            const auto& pr = hpeq::presets()[(size_t) index];
            p.name = juce::String::fromUTF8 (pr.name);
            p.maker = juce::String::fromUTF8 (pr.maker);
            p.bands.assign (pr.bands.begin(), pr.bands.begin() + pr.numBands);
        }
        eqPreset = valid ? index : -1;
        hp = std::move (p);
        hpChosen = valid;
        eqBypass = bypass;
        updateHeadroom();
    }
    /** Message thread: chooses an OPRA (or any) profile; an empty band list = none. Bands past 24 are left out. */
    void setHeadphoneProfile (HeadphoneProfile p, bool bypass)
    {
        if ((int) p.bands.size() > maxHeadphoneBands) p.bands.resize ((size_t) maxHeadphoneBands);
        eqPreset = -1;
        hpChosen = ! p.bands.empty();
        hp = std::move (p);
        eqBypass = bypass;
        updateHeadroom();
    }
    /** Message thread: bypass on / off, the profile kept. */
    void setEqBypass (bool bypass) { eqBypass = bypass; updateHeadroom(); }
    /** Message thread: the bands of the parametric EQ (1 to 20, clamped to the editor's ranges) and its switch. */
    void setParametric (const hpeq::ParametricBands& bands, bool enabled)
    {
        hpeq::ParametricBands b;
        b.count = juce::jlimit (1, hpeq::ParametricBands::capacity, bands.count);
        for (size_t i = 0; i < b.size(); ++i) b[i] = hpeq::clampBand (bands[i]);
        peqBands = b;
        peqEnabled = enabled;
        updateHeadroom();
    }
    hpeq::ParametricBands parametricBands() const { return peqBands; }
    /** The combined curve (headphone profile then parametric EQ, the ones that are on), without the preamp. */
    double combinedDb (double fs, double freq) const
    {
        double db = 0.0;
        if (eqActive()) db += hpeq::responseDb (hp.bands.data(), (int) hp.bands.size(), fs, freq);
        if (peqActive()) db += hpeq::responseDb (peqBands.data(), peqBands.count, fs, freq);
        if (firActive()) db += firDb (freq);
        return db;
    }
    /** Headroom: the lower of the profile's own preamp and the one that cancels the peak of the combined curve, so
        nothing ever clips. Publishes everything to the audio thread. */
    void updateHeadroom()
    {
        if (batchDepth > 0) { batchChanged = true; return; }
        const bool any = eqActive() || peqActive() || firActive();
        double peak = any ? hpeq::peakBoostOf ([this] (double f) { return combinedDb (48000.0, f); }) : 0.0;
        if (firActive()) peak = std::max (peak, combinedDb (48000.0, fir.peakHz));     // a narrow FIR peak between grid points
        const double profile = eqActive() ? hp.preampDb : 0.0;
        const double headroom = peak > 0.0 ? -(peak + 0.1) : 0.0;
        eqProfilePreampDb = profile;
        eqPreampDb = ! any ? 0.0 : (autoHeadroom.load() ? std::min (profile, headroom) : profile) + (firActive() ? firTrimDb : 0.0);
        if (preampCap) eqPreampDb = std::min (eqPreampDb.load(), *preampCap);
        publish();
    }

    /** Message thread: several changes published as one (a whole chain preset): one preamp, one crossfade. */
    void beginBatch() { ++batchDepth; }
    void endBatch()
    {
        if (--batchDepth == 0 && batchChanged) { batchChanged = false; updateHeadroom(); }
    }
    /** Message thread: the preamp may not rise above capDb (held while the FIR fades out or in), none = free. */
    void setPreampCap (std::optional<double> capDb) { preampCap = capDb; updateHeadroom(); }

    // ---- what the audio thread reads: atomics published with a sequence counter (odd while being written) ----------
    struct AtomicBand
    {
        std::atomic<int> type { 1 }, slope { 12 };
        std::atomic<double> freq { 1000.0 }, gain { 0.0 }, q { 1.0 };
        void set (const hpeq::Band& b) noexcept { type = (int) b.type; slope = b.slope; freq = b.freq; gain = b.gain; q = b.q; }
        hpeq::Band get() const noexcept { return { (hpeq::BandType) type.load(), freq.load(), gain.load(), q.load(), slope.load() }; }
    };
    struct Published
    {
        std::array<hpeq::Band, maxHeadphoneBands> hp {};
        std::array<hpeq::Band, hpeq::ParametricBands::capacity> peq {};
        int numHp = 0, numPeq = 0;
        double preampDb = 0.0;
    };
    /** Audio thread: the current parameters; false while the message thread is writing them (try again next block). */
    bool read (Published& out) const noexcept
    {
        const int s1 = sequence.load (std::memory_order_acquire);
        if ((s1 & 1) != 0) return false;
        out.numHp = aHpCount.load();
        out.numPeq = aPeqCount.load();
        for (int i = 0; i < out.numHp; ++i) out.hp[(size_t) i] = aHp[(size_t) i].get();
        for (int i = 0; i < out.numPeq; ++i) out.peq[(size_t) i] = aPeq[(size_t) i].get();
        out.preampDb = aPreampDb.load();
        std::atomic_thread_fence (std::memory_order_acquire);
        return sequence.load (std::memory_order_relaxed) == s1;
    }

private:
    void publish()
    {
        sequence.fetch_add (1);                         // odd: being written
        const int nh = eqActive() ? (int) hp.bands.size() : 0, np = peqActive() ? peqBands.count : 0;
        for (int i = 0; i < nh; ++i) aHp[(size_t) i].set (hp.bands[(size_t) i]);
        for (int i = 0; i < np; ++i) aPeq[(size_t) i].set (peqBands[(size_t) i]);
        aHpCount = nh;
        aPeqCount = np;
        aPreampDb = eqPreampDb.load();
        sequence.fetch_add (1);                         // even: complete
        ++eqVersion;
    }

    HeadphoneProfile hp;
    hpeq::ParametricBands peqBands;
    std::atomic<bool> hpChosen { false }, peqEnabled { false }, firOn { false };
    FirCurve fir;
    double firTrimDb = 0.0;
    int batchDepth = 0;
    bool batchChanged = false;
    std::optional<double> preampCap;
    std::array<AtomicBand, maxHeadphoneBands> aHp;
    std::array<AtomicBand, hpeq::ParametricBands::capacity> aPeq;
    std::atomic<int> aHpCount { 0 }, aPeqCount { 0 }, sequence { 0 };
    std::atomic<double> aPreampDb { 0.0 };
public:
    juce::String describe() const;
};

class StudioToolsProcessor : public DspProcessor
{
public:
    explicit StudioToolsProcessor (std::shared_ptr<StudioToolsState> s) : state (std::move (s)) {}

    juce::String getName() const override { return "Outils Studio : "_t + state->describe(); }
    juce::String getDescription() const override { return "Mono, solo Mid / Side, phase, crossfeed, égaliseurs (64 bits)"_t; }
    // after the last tool goes off, the EQ still runs until its fade-out is done
    bool isBypassed() const noexcept override { return ! state->anyActive() && ! eqRunning.load() && ! listenRunning.load(); }

    bool prepare (double sampleRate, int, int) override
    {
        fs = sampleRate;
        fadeLength = juce::jmax (1, juce::roundToInt (0.020 * sampleRate));
        seenEqVersion = -1;
        // bs2b default level: 700 Hz, 4.5 dB of feed
        constexpr double pi = 3.14159265358979323846;
        const double fcLo = 700.0, feed = 4.5;
        const double gbLo = feed * -5.0 / 6.0 - 3.0, gbHi = feed / 6.0 - 3.0;
        const double gLo = std::pow (10.0, gbLo / 20.0);
        const double gHi = 1.0 - std::pow (10.0, gbHi / 20.0);
        const double fcHi = fcLo * std::pow (2.0, (gbLo - 20.0 * std::log10 (gHi)) / 12.0);
        double x = std::exp (-2.0 * pi * fcLo / sampleRate);
        b1Lo = x; a0Lo = gLo * (1.0 - x);
        x = std::exp (-2.0 * pi * fcHi / sampleRate);
        b1Hi = x; a0Hi = 1.0 - gHi * (1.0 - x); a1Hi = -x;
        gain = 1.0 / (1.0 - gHi + gLo);
        reset();
        return true;
    }

    /** A silent point (track change, seek): the latest EQ settings are taken at once, without a fade. */
    void reset() noexcept override
    {
        xf = {};
        listen = wanted();
        listenLeft = 0;
        listenRunning = listen.active();
        if (fadeLeft > 0) { current = 1 - current; fadeLeft = 0; }
        if (pollEq()) { current = 1 - current; fadeLeft = 0; }
        for (auto& b : banks) b.z = {};
        eqRunning = ! banks[(size_t) current].identity();
    }

    void process (double* const* ch, int numChannels, int numFrames) noexcept override
    {
        // preamp and both EQs on every channel (a 5.1 stream kept multichannel: C, LFE, surrounds too)
        applyEq (ch, juce::jmin (numChannels, maxEqChannels), numFrames);
        // listening: a change crossfades the old way of listening into the new one over 20 ms (both run meanwhile)
        if (listenLeft == 0)
            if (const auto w = wanted(); w != listen)
            {
                before = listen;
                listen = w;
                listenLeft = fadeLength;
                std::swap (xf[0], xf[1]);
                xf[0] = {};                               // the new one's crossfeed starts from rest (faded in)
            }
        listenRunning = listenLeft > 0 || listen.active();
        if (! listenRunning.load()) return;
        const int done = fadeLength - listenLeft;
        auto weight = [&] (int i) { return listenLeft == 0 ? 1.0 : std::min (1.0, (double) (done + i + 1) / (double) fadeLength); };
        auto sign = [&] (int i) { return (listen.invert ? -1.0 : 1.0) * weight (i) + (before.invert ? -1.0 : 1.0) * (1.0 - weight (i)); };
        if (numChannels < 2)
        {
            for (int i = 0; i < numFrames; ++i) ch[0][i] *= sign (i);
        }
        else
        {
            double* l = ch[0];
            double* r = ch[1];
            for (int i = 0; i < numFrames; ++i)
            {
                double L = l[i], R = r[i];
                render (listen, xf[0], L, R);
                if (listenLeft > 0)
                {
                    double pL = l[i], pR = r[i];
                    render (before, xf[1], pL, pR);
                    const double w = weight (i);
                    L = pL + (L - pL) * w;
                    R = pR + (R - pR) * w;
                }
                l[i] = L;
                r[i] = R;
            }
            // extra channels (multichannel): polarity only
            for (int c = 2; c < numChannels; ++c)
                if (listen.invert || listenLeft > 0)
                    for (int i = 0; i < numFrames; ++i) ch[c][i] *= sign (i);
        }
        listenLeft = std::max (0, listenLeft - numFrames);
    }

private:
    static constexpr int maxEqChannels = 8;            // what the PCM chain carries

    struct Listen
    {
        StudioToolsState::Monitor monitor = StudioToolsState::Monitor::Stereo;
        bool crossfeed = false, invert = false;
        bool active() const noexcept { return monitor != StudioToolsState::Monitor::Stereo || crossfeed || invert; }
        bool operator!= (const Listen& o) const noexcept { return monitor != o.monitor || crossfeed != o.crossfeed || invert != o.invert; }
    };
    struct Crossfeed { std::array<double, 2> lo {}, hi {}, asis {}; };

    Listen wanted() const noexcept
    {
        const auto m = state->monitor.load();
        return { m, state->crossfeed.load() && m == StudioToolsState::Monitor::Stereo, state->invertPhase.load() };
    }

    /** One way of listening on a stereo sample (its own crossfeed memory). */
    void render (const Listen& how, Crossfeed& x, double& L, double& R) const noexcept
    {
        switch (how.monitor)
        {
            case StudioToolsState::Monitor::Mono:
            case StudioToolsState::Monitor::MidSolo:  L = R = 0.5 * (L + R); break;
            case StudioToolsState::Monitor::SideSolo: L = R = 0.5 * (L - R); break;
            case StudioToolsState::Monitor::Stereo:   break;
        }
        if (how.crossfeed)
        {
            x.lo[0] = a0Lo * L + b1Lo * x.lo[0];
            x.lo[1] = a0Lo * R + b1Lo * x.lo[1];
            x.hi[0] = a0Hi * L + a1Hi * x.asis[0] + b1Hi * x.hi[0];
            x.hi[1] = a0Hi * R + a1Hi * x.asis[1] + b1Hi * x.hi[1];
            x.asis[0] = L; x.asis[1] = R;
            L = (x.hi[0] + x.lo[1]) * gain;
            R = (x.hi[1] + x.lo[0]) * gain;
        }
        if (how.invert) { L = -L; R = -R; }
    }
    // a filter bank: the headphone profile's sections then the parametric EQ's, after one preamp
    struct Bank
    {
        std::array<hpeq::Coeffs, 2 * hpeq::maxSections> c {};
        int n = 0;
        double preamp = 1.0;
        std::array<std::array<std::array<double, 2>, 2 * hpeq::maxSections>, maxEqChannels> z {};
        bool identity() const noexcept { return n == 0 && preamp == 1.0; }
    };

    /** Audio thread: new settings -> designed into the bank not playing; true when one was built. */
    bool pollEq() noexcept
    {
        const int v = state->eqVersion.load();
        if (v == seenEqVersion || ! state->read (params)) return false;
        seenEqVersion = v;
        auto& next = banks[(size_t) (1 - current)];
        next.n = hpeq::sections (params.hp.data(), params.numHp, fs, next.c.data(), hpeq::maxSections);
        next.n += hpeq::sections (params.peq.data(), params.numPeq, fs, next.c.data() + next.n, hpeq::maxSections);
        next.preamp = std::pow (10.0, params.preampDb / 20.0);      // also alone: the FIR's headroom
        next.z = {};
        return true;
    }

    /** Headphone profile then parametric EQ, in series, after one preamp. A change fades from the playing bank to the
        new one over 20 ms (both run meanwhile). No allocation, no lock. */
    void applyEq (double* const* ch, int numChannels, int numFrames) noexcept
    {
        if (fadeLeft == 0 && pollEq()) fadeLeft = fadeLength;
        auto& a = banks[(size_t) current];
        auto& b = banks[(size_t) (1 - current)];
        if (fadeLeft == 0)
        {
            if (! a.identity())
                for (int c = 0; c < numChannels; ++c)
                    for (int i = 0; i < numFrames; ++i) ch[c][i] = runBiquads (a.c.data(), a.n, a.z[(size_t) c].data(), ch[c][i] * a.preamp);
        }
        else
        {
            const int done = fadeLength - fadeLeft;
            for (int c = 0; c < numChannels; ++c)
                for (int i = 0; i < numFrames; ++i)
                {
                    const double x = ch[c][i];
                    const double ya = runBiquads (a.c.data(), a.n, a.z[(size_t) c].data(), x * a.preamp);
                    const double yb = runBiquads (b.c.data(), b.n, b.z[(size_t) c].data(), x * b.preamp);
                    const double w = std::min (1.0, (double) (done + i + 1) / (double) fadeLength);
                    ch[c][i] = ya + (yb - ya) * w;
                }
            fadeLeft = std::max (0, fadeLeft - numFrames);
            if (fadeLeft == 0) current = 1 - current;
        }
        eqRunning = fadeLeft > 0 || ! banks[(size_t) current].identity();
    }

    static double runBiquads (const hpeq::Coeffs* k, int n, std::array<double, 2>* z, double y) noexcept
    {
        for (int b = 0; b < n; ++b)
        {
            const double out = k[b].b0 * y + z[b][0];          // transposed direct form II
            z[b][0] = k[b].b1 * y - k[b].a1 * out + z[b][1];
            z[b][1] = k[b].b2 * y - k[b].a2 * out;
            y = out;
        }
        return y;
    }

    std::shared_ptr<StudioToolsState> state;
    double fs = 44100.0;
    int seenEqVersion = -1, current = 0, fadeLeft = 0, fadeLength = 882;
    std::array<Bank, 2> banks;
    StudioToolsState::Published params;
    std::atomic<bool> eqRunning { false };
    double a0Lo = 0, b1Lo = 0, a0Hi = 0, a1Hi = 0, b1Hi = 0, gain = 1;
    std::array<Crossfeed, 2> xf {};                 // [0] the current listening's, [1] the one fading out
    Listen listen, before;
    int listenLeft = 0;
    std::atomic<bool> listenRunning { false };
};

inline juce::String StudioToolsState::describe() const
{
    juce::StringArray parts;
    switch (monitor.load())
    {
        case Monitor::Mono:     parts.add ("Mono (L+R)"); break;
        case Monitor::MidSolo:  parts.add ("Solo Mid"); break;
        case Monitor::SideSolo: parts.add ("Solo Side"); break;
        case Monitor::Stereo:   break;
    }
    if (invertPhase.load()) parts.add (juce::String::fromUTF8 ("Phase \xc3\x98"));
    if (crossfeed.load()) parts.add (monitor.load() == Monitor::Stereo ? "Crossfeed" : "Crossfeed (inactif en mono)"_t);
    if (eqActive()) parts.add ("EQ " + hp.displayName());
    if (peqActive()) parts.add ("EQ paramétrique"_t);
    return parts.isEmpty() ? "aucun"_t : parts.joinIntoString (" + ");
}

} // namespace nx
