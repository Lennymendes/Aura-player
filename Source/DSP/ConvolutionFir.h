// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The FIR convolution in the AURA DSP chain (its last stage: room / speaker correction sees the final signal).
//
// ConvolutionState: the settings (on, filter, trim) and a background thread that builds, for every chain, the engine
// its rate and channels need (filter loaded, resampled or read from the cache, FFT partitions) and hands it over;
// engines replaced go back to that thread to be freed. It also sends the filter's curve to StudioToolsState, whose
// single preamp covers EQ + FIR.
// ConvolutionProcessor: the chain's stage. A new engine (another filter, on, off) fades in over 30 ms against the
// current one (or the dry signal). Off and faded out: bypassed, so the stream is bit-perfect again.
#pragma once

#include "Convolver.h"
#include "StudioTools.h"
#include "../Library/FirLibrary.h"

namespace nx
{

class ConvolutionProcessor;

class ConvolutionState : private juce::Thread
{
public:
    explicit ConvolutionState (std::shared_ptr<FirLibrary> library);
    ~ConvolutionState() override;

    /** Message thread: what the chains should run. A change is built in the background, then faded in. */
    void set (bool enabled, const juce::String& filterId, double trimDb);
    /** The same filter rebuilt (its 4-channel order changed). */
    void reload();
    bool isEnabled() const;
    juce::String filterId() const;
    double trimDb() const;
    FirLibrary& library() { return *lib; }

    /** What the chain playing now runs (for the UI): its rate, the filter's rate it came from, taps, or why not. */
    struct Status
    {
        bool active = false;                // a filter is running
        bool pending = false;               // being prepared
        double rate = 0.0, sourceRate = 0.0;
        bool resampled = false;
        int taps = 0, channels = 0;
        juce::String error;
    };
    Status status() const;
    /** The filter's curve per output (L, R...), for the preview; empty before it is loaded. */
    std::vector<std::vector<double>> curves (std::vector<double>* freqs = nullptr) const;
    /** The filter's curve for the headroom (worst case over its outputs); empty while off or not loaded yet. */
    StudioToolsState::FirCurve curve() const;
    /** Called from the background thread when the curve or the status changed (the app moves it to the UI thread). */
    std::function<void()> onChange;
    /** Tests: true once every chain has been handed what the settings ask. */
    bool settled() const;

private:
    friend class ConvolutionProcessor;
    void attach (ConvolutionProcessor* p);
    void detach (ConvolutionProcessor* p);
    void run() override;
    juce::String wantedKey (const ConvolutionProcessor& p) const;
    void build (ConvolutionProcessor& p, const juce::String& key);
    void loadCurve();

    std::shared_ptr<FirLibrary> lib;
    mutable juce::CriticalSection lock;
    bool enabled = false;
    juce::String id;
    double trim = 0.0;
    int generation = 0;                     // + 1 at every set(): a filter edited in place (4-channel order) is rebuilt
    std::vector<ConvolutionProcessor*> processors;
    ConvolutionProcessor* lastPrepared = nullptr;
    std::vector<double> curveFreqs;
    std::vector<std::vector<double>> curveDb;
    StudioToolsState::FirCurve worst;
    juce::String curveFor;
};

class ConvolutionProcessor : public DspProcessor
{
public:
    ConvolutionProcessor (std::shared_ptr<ConvolutionState> state, dsp::Convolver::Mode mode);
    ~ConvolutionProcessor() override;

    juce::String getName() const override { return "Convolution FIR"; }
    bool prepare (double sampleRate, int numChannels, int maxBlock) override;
    void process (double* const* channels, int numChannels, int numFrames) noexcept override;
    void reset() noexcept override;
    bool isBypassed() const noexcept override;

    int fadeSamples() const noexcept { return fadeLength; }

private:
    friend class ConvolutionState;
    /** An engine handed to the audio thread; no engine = the dry signal. */
    struct Slot
    {
        std::unique_ptr<dsp::Convolver> engine;
        juce::String key;
    };
    void retire (Slot* s) noexcept;

    std::shared_ptr<ConvolutionState> state;
    const dsp::Convolver::Mode mode;
    // set by prepare() / the builder thread, under the state's lock
    double rate = 0.0;
    int channels = 0;
    juce::String builtKey;
    ConvolutionState::Status status;
    // audio thread
    std::atomic<Slot*> incoming { nullptr };
    static constexpr int numRetired = 4;
    std::atomic<Slot*> retired[numRetired] {};
    Slot* current = nullptr;
    Slot* next = nullptr;
    int fadeLeft = 0, fadeLength = 1;
    std::vector<double> bufA, bufB;
    std::vector<double*> ptrA, ptrB;
    int maxFrames = 0;
    std::atomic<bool> running { false };
};

} // namespace nx
