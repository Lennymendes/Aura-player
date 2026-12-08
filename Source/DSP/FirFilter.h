// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// FIR filters for the convolution: reading (.wav 16 / 24 / 32-bit integer and 32 / 64-bit float through Aura's own
// WAV decoder, never through float; .cfg in the ConvolverVST text format; .zip packs with one .wav or .cfg per sample
// rate), then preparing one for a chain: the variant at that exact rate if there is one, otherwise the nearest one
// resampled in 64 bits (gain fs_source / fs_target, so the pass band stays at 0 dB; the resampler's delay removed),
// trailing silence (below -150 dB) trimmed before the length cap. Background threads only.
#pragma once

#include "Convolver.h"
#include <functional>

namespace nx::fir
{

constexpr int maxTaps = 524288;          // per path, at the rate it runs at
constexpr double silenceDb = -150.0;     // trailing samples below this (relative to the path's peak) are trimmed
constexpr int maxChannels = 8;           // what the PCM chain carries

enum class Topology { Mono, Stereo, TrueStereo, Multichannel };

/** An impulse response file as stored: every channel, in double. */
struct Ir
{
    double rate = 0.0;
    std::vector<std::vector<double>> ch;
};
bool readWav (std::unique_ptr<juce::InputStream> in, Ir& out, juce::String& error);

/** One sample rate of a filter: paths from input channels to output channels. */
struct Variant
{
    double rate = 0.0;
    int numIn = 0, numOut = 0;
    std::vector<dsp::FirPath> paths;
};

/** A .wav: 1 channel = mono (every channel), 2 = stereo (L->L, R->R), 4 = True Stereo 2x2 in the order LL, LR, RL, RR
    (input-major) or, byOutputOrder, LL, RL, LR, RR; 3, 5..8 = one per channel. */
bool fromWav (const Ir& ir, bool byOutputOrder, Variant& out, juce::String& error);
/** ConvolverVST text configuration. `wav` returns the file a path names (nullptr: missing). */
bool fromCfg (const juce::String& text, const std::function<const Ir* (const juce::String& name)>& wav, Variant& out, juce::String& error);

struct Filter
{
    Topology topology = Topology::Stereo;
    int numIn = 0, numOut = 0;
    bool fourChannelWav = false;         // a 4-channel .wav without .cfg: its channel order is a user choice
    std::vector<Variant> variants;       // sorted by rate
};
/** A .wav, a .cfg (its .wav files next to it) or a .zip (one .wav or .cfg per sample rate). */
bool load (const juce::File& file, bool byOutputOrder, Filter& out, juce::String& error);
juce::String topologyName (const Filter& f);

/** What a chain runs: the paths for its channels at its rate. */
struct Prepared
{
    std::vector<dsp::FirPath> paths;
    double rate = 0.0, sourceRate = 0.0;
    bool resampled = false;
    int taps = 0;                        // longest path
    double peakDb = 0.0;                 // worst-case gain over frequency (sum of the paths into one output)
    juce::String error;                  // not applicable (channels, length): the chain passes the music through
    bool ok() const noexcept { return error.isEmpty() && ! paths.empty(); }
};
Prepared prepare (const Filter& f, double rate, int streamChannels);

/** 64-bit resampling of an impulse response, gain fs_from / fs_to, delay removed. */
std::vector<double> resample (const std::vector<double>& ir, double from, double to);
/** Magnitude (dB) of output `out` on `freqs`: the sum of the magnitudes of the paths into it (worst case). `peakDb`:
    its maximum over every frequency bin. */
std::vector<double> responseDb (const std::vector<dsp::FirPath>& paths, int out, double rate, const std::vector<double>& freqs, double* peakDb = nullptr,
                                double* peakHz = nullptr);
/** The worst-case peak (dB) over every output. */
double peakDb (const std::vector<dsp::FirPath>& paths, double rate);

} // namespace nx::fir
