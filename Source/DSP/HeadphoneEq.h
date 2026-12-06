// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Equalisers of the AURA DSP panel, RBJ biquads in 64 bits:
//   headphone profiles: the Aura ones (up to 8 bands; Momentum M2 and HD 650 follow the reference settings of the EQ
//   editor), studio curves, and the OPRA profiles (up to 24 bands, every OPRA filter type);
//   the parametric EQ edited by hand (7 bands by default, up to 20).
// OPRA gives no formula for Q: its authors (AutoEQ, oratory1990) design with the RBJ cookbook biquads, as here.
// Headroom management: the preamp is the peak boost of the whole curve (measured on 240 log-spaced points), so a
// full-scale track never clips.
#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <juce_core/juce_core.h>

namespace nx::hpeq
{

// LowShelf, Peak, HighShelf: the editor's types; the others come from OPRA profiles (slope: dB / octave of LowPass / HighPass)
enum class BandType { LowShelf, Peak, HighShelf, LowPass, HighPass, BandPass, BandStop };
struct Band { BandType type; double freq, gain, q; int slope = 12; };

struct Preset
{
    const char* id;
    const char* name;           // model ("Momentum M2")
    const char* maker;          // brand ("Sennheiser"), "" for studio curves
    const char* signature;      // second line ("Clear — ZEYN"), "" = none
    bool studioCurve;           // "Courbes studio" category (generic curves) instead of a headphone model
    int numBands;
    std::array<Band, 8> bands;
    juce::String displayName() const { return (juce::String::fromUTF8 (maker) + " " + juce::String::fromUTF8 (name)).trim(); }
    juce::String chipName() const { return juce::String::fromUTF8 (name).toUpperCase(); }
};

inline const std::array<Preset, 11>& presets()
{
    using T = BandType;
    static const std::array<Preset, 11> list {{
        // Momentum M2 and HD 650: the reference settings of the EQ editor (7 bands: Bass, Band 1-5, Treble), measured on the
        // editor's curve to within 0,1 dB (section 128). The shelves of Band 1 / 5 are shelves, as in the editor.
        { "momentum-m2", "Momentum M2", "Sennheiser", "Profil — ZEYN", false, 7, {{
            { T::LowShelf, 105.0, 4.0, 0.7 }, { T::LowShelf, 66.0, -6.5, 0.5 }, { T::Peak, 220.0, -1.0, 0.8 }, { T::Peak, 6500.0, -1.5, 3.0 },
            { T::Peak, 4000.0, 1.5, 2.5 }, { T::HighShelf, 10000.0, 1.0, 0.7 }, { T::HighShelf, 2700.0, -1.0, 2.8 } }} },
        { "momentum-m2-cl", "Momentum M2 CL", "Sennheiser", "Clear — ZEYN", false, 7, {{
            { T::LowShelf, 105.0, 4.0, 0.7 }, { T::Peak, 66.0, -6.5, 0.5 }, { T::Peak, 220.0, -1.0, 0.8 }, { T::Peak, 6500.0, -1.5, 3.0 },
            { T::Peak, 4000.0, 1.5, 2.5 }, { T::Peak, 2700.0, -1.0, 2.8 }, { T::HighShelf, 10000.0, 1.0, 0.7 } }} },
        { "hd-650", "HD 650", "Sennheiser", "Profil — ZEYN", false, 7, {{
            { T::LowShelf, 105.0, 5.5, 0.7 }, { T::Peak, 180.0, -5.5, 0.5 }, { T::Peak, 1130.0, -2.0, 1.4 }, { T::Peak, 3100.0, -3.0, 3.0 },
            { T::Peak, 5000.0, -1.0, 5.0 }, { T::Peak, 10500.0, 3.0, 1.4 }, { T::HighShelf, 10000.0, -5.0, 0.7 } }} },
        { "hd-600", "HD 600", "Sennheiser", "", false, 4, {{
            { T::LowShelf, 75.0, 4.0, 0.7 }, { T::Peak, 180.0, -1.5, 1.1 }, { T::Peak, 3300.0, -2.0, 2.5 }, { T::HighShelf, 10000.0, 1.5, 0.7 } }} },
        { "hd-800-s", "HD 800 S", "Sennheiser", "", false, 4, {{
            { T::LowShelf, 80.0, 4.5, 0.7 }, { T::Peak, 200.0, -1.5, 1.0 }, { T::Peak, 6000.0, -4.5, 4.0 }, { T::HighShelf, 10000.0, -2.0, 0.7 } }} },
        { "dt-1990-pro", "DT 1990 Pro", "Beyerdynamic", "", false, 3, {{
            { T::LowShelf, 80.0, 2.0, 0.7 }, { T::Peak, 200.0, -2.5, 1.0 }, { T::Peak, 8200.0, -5.5, 4.5 } }} },
        { "clear-mg", "Clear MG", "Focal", "", false, 3, {{
            { T::LowShelf, 80.0, 2.5, 0.7 }, { T::Peak, 1200.0, -1.5, 1.8 }, { T::HighShelf, 10000.0, 1.5, 0.7 } }} },
        { "em32", "EM32", "EarSonics", "", false, 3, {{
            { T::LowShelf, 60.0, 1.0, 0.7 }, { T::Peak, 3500.0, -1.5, 2.5 }, { T::HighShelf, 12000.0, 1.5, 0.7 } }} },
        { "warm", "Chaleur", "", "", true, 1, {{ { T::LowShelf, 105.0, 3.0, 0.7 } }} },
        { "clarity", "Clarté", "", "", true, 2, {{ { T::Peak, 3000.0, 1.5, 1.2 }, { T::HighShelf, 9000.0, 2.0, 0.7 } }} },
        { "night", "Écoute de nuit", "", "", true, 2, {{ { T::LowShelf, 120.0, -3.0, 0.7 }, { T::HighShelf, 8000.0, -2.0, 0.7 } }} },
    }};
    return list;
}

inline const Preset* find (const juce::String& id)
{
    for (auto& p : presets()) if (id == p.id) return &p;
    return nullptr;
}

/** Search: "hd650", "HD 650", "momentum m2", "focal"... (case, spaces and dashes ignored, every word must match). */
inline bool matches (const Preset& p, const juce::String& query)
{
    auto norm = [] (const juce::String& s) { return s.toLowerCase().removeCharacters (" -_.'"); };
    const auto hay = norm (juce::String::fromUTF8 (p.maker) + juce::String::fromUTF8 (p.name) + juce::String::fromUTF8 (p.signature));
    if (const auto q = norm (query); q.isEmpty() || hay.contains (q)) return true;
    for (auto& w : juce::StringArray::fromTokens (query, " ", {}))
        if (! hay.contains (norm (w))) return false;
    return true;
}

/** Parametric EQ (RME ADI-2 style): 7 bands by default — Bass (low shelf), Band 1-5 (peak; 1 and 5 may be shelves),
    Treble (high shelf) — and up to 20 (an OPRA profile duplicated into it). */
struct ParametricBands
{
    static constexpr int capacity = 20;
    std::array<Band, capacity> bands {};
    int count = 7;
    Band& operator[] (size_t i) noexcept { return bands[i]; }
    const Band& operator[] (size_t i) const noexcept { return bands[i]; }
    size_t size() const noexcept { return (size_t) count; }
    Band* begin() noexcept { return bands.data(); }
    Band* end() noexcept { return bands.data() + count; }
    const Band* begin() const noexcept { return bands.data(); }
    const Band* end() const noexcept { return bands.data() + count; }
    const Band* data() const noexcept { return bands.data(); }
};

inline ParametricBands flatParametric()
{
    using T = BandType;
    ParametricBands b;
    const Band seven[] = { { T::LowShelf, 100.0, 0.0, 0.7 }, { T::Peak, 200.0, 0.0, 1.0 }, { T::Peak, 500.0, 0.0, 1.0 }, { T::Peak, 1000.0, 0.0, 1.0 },
                           { T::Peak, 3000.0, 0.0, 1.0 }, { T::Peak, 6000.0, 0.0, 1.0 }, { T::HighShelf, 10000.0, 0.0, 0.7 } };
    for (int i = 0; i < 7; ++i) b[(size_t) i] = seven[i];
    return b;
}

/** A headphone profile in the 7 slots: low shelf -> Bass, high shelf -> Treble, the others -> Band 1-5 in order. */
inline ParametricBands toParametric (const Preset& p)
{
    auto out = flatParametric();
    int next = 1;
    for (int i = 0; i < p.numBands; ++i)
    {
        const auto& b = p.bands[(size_t) i];
        if (b.type == BandType::LowShelf && out[0].gain == 0.0) out[0] = b;
        else if (b.type == BandType::HighShelf && out[6].gain == 0.0) out[6] = b;
        else if (next <= 5) out[(size_t) next++] = b;
    }
    return out;
}

inline juce::String typeName (BandType t)
{
    switch (t)
    {
        case BandType::LowShelf:  return "lowshelf";
        case BandType::HighShelf: return "highshelf";
        case BandType::LowPass:   return "lowpass";
        case BandType::HighPass:  return "highpass";
        case BandType::BandPass:  return "bandpass";
        case BandType::BandStop:  return "bandstop";
        case BandType::Peak:      break;
    }
    return "peak";
}
inline BandType typeFromName (const juce::String& s)
{
    for (auto t : { BandType::LowShelf, BandType::HighShelf, BandType::LowPass, BandType::HighPass, BandType::BandPass, BandType::BandStop })
        if (s == typeName (t)) return t;
    return BandType::Peak;
}

/** Clamped to the editor's ranges: gain ±24 dB (0.1), 10 Hz-22 kHz, Q 0.1-20, slope 6-36 dB / octave. */
inline Band clampBand (Band b)
{
    b.gain = std::round (juce::jlimit (-24.0, 24.0, b.gain) * 10.0) / 10.0;
    b.freq = juce::jlimit (10.0, 22000.0, b.freq);
    b.q = juce::jlimit (0.1, 20.0, b.q);
    b.slope = juce::jlimit (1, 6, (b.slope + 3) / 6) * 6;
    return b;
}

/** Normalised biquad (a0 = 1). A first-order section has b2 = a2 = 0. */
struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

/** The most biquads one band list turns into (a profile's 24 bands, steep low / high pass filters as cascades). */
constexpr int maxSections = 32;

/** One second-order RBJ section (LowPass / HighPass: of quality q). Frequencies stay below 0.45 fs: stable up to Nyquist. */
inline Coeffs design (const Band& b, double fs)
{
    constexpr double pi = 3.14159265358979323846;
    const double f = juce::jlimit (10.0, fs * 0.45, b.freq);
    const double A = std::pow (10.0, b.gain / 40.0), w0 = 2.0 * pi * f / fs, cw = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * std::max (0.01, b.q)), sA = 2.0 * std::sqrt (A) * alpha;
    double b0, b1, b2, a0, a1, a2;
    switch (b.type)
    {
        case BandType::LowShelf:
            b0 = A * ((A + 1) - (A - 1) * cw + sA); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sA);
            a0 = (A + 1) + (A - 1) * cw + sA;       a1 = -2 * ((A - 1) + (A + 1) * cw);     a2 = (A + 1) + (A - 1) * cw - sA;
            break;
        case BandType::HighShelf:
            b0 = A * ((A + 1) + (A - 1) * cw + sA); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sA);
            a0 = (A + 1) - (A - 1) * cw + sA;       a1 = 2 * ((A - 1) - (A + 1) * cw);      a2 = (A + 1) - (A - 1) * cw - sA;
            break;
        case BandType::LowPass:
            b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case BandType::HighPass:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case BandType::BandPass:        // constant 0 dB peak gain
            b0 = alpha; b1 = 0; b2 = -alpha; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case BandType::BandStop:        // notch
            b0 = 1; b1 = -2 * cw; b2 = 1; a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
            break;
        case BandType::Peak:
        default:
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
            break;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

/** The sections of one band, written to out (at most room); returns how many. A 0 dB peak / shelf is a pass-through
    (none). LowPass / HighPass: a Butterworth cascade of slope / 6 orders (a first-order section when odd). */
inline int sections (const Band& b, double fs, Coeffs* out, int room) noexcept
{
    constexpr double pi = 3.14159265358979323846;
    const bool pass = b.type == BandType::LowPass || b.type == BandType::HighPass;
    if (! pass)
    {
        const bool gainType = b.type == BandType::Peak || b.type == BandType::LowShelf || b.type == BandType::HighShelf;
        if ((gainType && b.gain == 0.0) || room < 1) return 0;
        out[0] = design (b, fs);
        return 1;
    }
    const int order = juce::jlimit (1, 6, b.slope / 6);
    int n = 0;
    if (order % 2 == 1 && n < room)
    {
        const double K = std::tan (pi * juce::jlimit (10.0, fs * 0.45, b.freq) / fs);
        Coeffs c;
        c.a1 = (K - 1.0) / (K + 1.0);
        c.b0 = b.type == BandType::LowPass ? K / (K + 1.0) : 1.0 / (K + 1.0);
        c.b1 = b.type == BandType::LowPass ? c.b0 : -c.b0;
        out[n++] = c;
    }
    for (int k = 0; k < order / 2 && n < room; ++k)
    {
        Band s = b;
        s.q = 1.0 / (2.0 * std::sin ((2.0 * k + 1.0) * pi / (2.0 * order)));   // Butterworth pole pair k
        out[n++] = design (s, fs);
    }
    return n;
}

/** Every section of a band list, in order, up to room (bands past it are left out: OPRA lists them by priority). */
inline int sections (const Band* bands, int numBands, double fs, Coeffs* out, int room) noexcept
{
    int n = 0;
    for (int i = 0; i < numBands && n < room; ++i) n += sections (bands[i], fs, out + n, room - n);
    return n;
}

/** Magnitude of a band list at `freq` (dB). */
inline double responseDb (const Band* bands, int numBands, double fs, double freq)
{
    constexpr double pi = 3.14159265358979323846;
    const std::complex<double> z1 = std::polar (1.0, -2.0 * pi * freq / fs), z2 = z1 * z1;
    Coeffs c[maxSections];
    const int n = sections (bands, numBands, fs, c, maxSections);
    double db = 0.0;
    for (int i = 0; i < n; ++i)
        db += 20.0 * std::log10 (std::abs ((c[i].b0 + c[i].b1 * z1 + c[i].b2 * z2) / (1.0 + c[i].a1 * z1 + c[i].a2 * z2)));
    return db;
}

/** Magnitude of the whole preset at `freq` (dB, without the preamp). */
inline double responseDb (const Preset& p, double fs, double freq) { return responseDb (p.bands.data(), p.numBands, fs, freq); }

/** Largest boost of a curve between 20 Hz and 20 kHz (0 if it only cuts): the automatic headroom. */
template <typename Fn> double peakBoostOf (Fn&& curveDb)
{
    double peak = 0.0;
    for (int i = 0; i < 240; ++i) peak = std::max (peak, curveDb (20.0 * std::pow (1000.0, i / 239.0)));
    return peak;
}

inline double peakBoostDb (const Preset& p, double fs) { return peakBoostOf ([&] (double f) { return responseDb (p, fs, f); }); }

} // namespace nx::hpeq
