// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "ConvolutionFir.h"
#include <cstring>

namespace nx
{

namespace
{
    bool isDry (const void* slot, const dsp::Convolver* engine) noexcept { return slot == nullptr || engine == nullptr; }
}

//==============================================================================
ConvolutionState::ConvolutionState (std::shared_ptr<FirLibrary> library)
    : juce::Thread ("Aura FIR builder"), lib (std::move (library))
{
    startThread (juce::Thread::Priority::low);
}

ConvolutionState::~ConvolutionState() { stopThread (10000); }

void ConvolutionState::set (bool on, const juce::String& filterId, double trimDb)
{
    {
        const juce::ScopedLock l (lock);
        if (filterId != id) ++generation;
        enabled = on;
        id = filterId;
        trim = juce::jlimit (-12.0, 6.0, trimDb);
    }
    notify();
}

void ConvolutionState::reload()
{
    { const juce::ScopedLock l (lock); ++generation; curveFor = {}; }
    notify();
}

bool ConvolutionState::isEnabled() const   { const juce::ScopedLock l (lock); return enabled; }
juce::String ConvolutionState::filterId() const { const juce::ScopedLock l (lock); return id; }
double ConvolutionState::trimDb() const    { const juce::ScopedLock l (lock); return trim; }

ConvolutionState::Status ConvolutionState::status() const
{
    const juce::ScopedLock l (lock);
    if (lastPrepared == nullptr) return {};
    auto s = lastPrepared->status;
    s.pending = lastPrepared->builtKey != wantedKey (*lastPrepared);
    return s;
}

std::vector<std::vector<double>> ConvolutionState::curves (std::vector<double>* freqs) const
{
    const juce::ScopedLock l (lock);
    if (freqs != nullptr) *freqs = curveFreqs;
    return curveDb;
}

StudioToolsState::FirCurve ConvolutionState::curve() const
{
    const juce::ScopedLock l (lock);
    return enabled && id.isNotEmpty() && curveFor == id + "#" + juce::String (generation) ? worst : StudioToolsState::FirCurve {};
}

bool ConvolutionState::settled() const
{
    const juce::ScopedLock l (lock);
    for (auto* p : processors)
        if (p->rate > 0.0 && p->builtKey != wantedKey (*p)) return false;     // built and handed over
    return ! enabled || id.isEmpty() || curveFor == id + "#" + juce::String (generation);
}

void ConvolutionState::attach (ConvolutionProcessor* p) { const juce::ScopedLock l (lock); processors.push_back (p); }

void ConvolutionState::detach (ConvolutionProcessor* p)
{
    const juce::ScopedLock l (lock);
    processors.erase (std::remove (processors.begin(), processors.end(), p), processors.end());
    if (lastPrepared == p) lastPrepared = nullptr;
}

juce::String ConvolutionState::wantedKey (const ConvolutionProcessor& p) const
{
    // under the lock: the engine a chain should run (empty: none)
    if (! enabled || id.isEmpty() || p.rate <= 0.0) return {};
    return id + "#" + juce::String (generation) + "@" + juce::String (juce::roundToInt (p.rate)) + "x" + juce::String (p.channels);
}

void ConvolutionState::build (ConvolutionProcessor& p, const juce::String& key)
{
    // not under the lock: loading, resampling, FFT of the partitions
    double rate;
    int ch;
    juce::String filter;
    {
        const juce::ScopedLock l (lock);
        rate = p.rate;
        ch = p.channels;
        filter = id;
    }
    auto slot = std::make_unique<ConvolutionProcessor::Slot>();
    slot->key = key;
    ConvolutionState::Status st;
    st.rate = rate;
    st.channels = ch;
    if (key.isNotEmpty())
    {
        const auto prepared = lib->prepare (filter, rate, ch);
        st.sourceRate = prepared.sourceRate;
        st.resampled = prepared.resampled;
        st.taps = prepared.taps;
        st.error = prepared.error;
        if (prepared.ok())
        {
            auto engine = std::make_unique<dsp::Convolver>();
            juce::String e;
            if (engine->prepare (rate, ch, prepared.paths, p.mode, &e)) { slot->engine = std::move (engine); st.active = true; }
            else st.error = e;
        }
    }
    std::unique_ptr<ConvolutionProcessor::Slot> replaced;
    {
        const juce::ScopedLock l (lock);
        if (std::find (processors.begin(), processors.end(), &p) == processors.end() || p.rate != rate || p.channels != ch || wantedKey (p) != key) return;
        // a slot not picked up yet by the audio thread is replaced (it never played: freed here)
        replaced.reset (p.incoming.exchange (slot.release()));
        p.builtKey = key;
        p.status = st;
    }
    if (onChange) onChange();
}

void ConvolutionState::loadCurve()
{
    juce::String want, filter;
    {
        const juce::ScopedLock l (lock);
        if (! enabled || id.isEmpty()) return;
        want = id + "#" + juce::String (generation);
        if (curveFor == want) return;
        filter = id;
    }
    fir::Filter f;
    juce::String e;
    std::vector<double> freqs;
    std::vector<std::vector<double>> db;
    StudioToolsState::FirCurve w;
    if (lib->load (filter, f, e))
    {
        // the highest rate the filter was made for: its whole band
        const auto& v = f.variants.back();
        const double top = std::min (40000.0, v.rate * 0.5);
        for (int i = 0; i < 400; ++i) freqs.push_back (10.0 * std::pow (top / 10.0, i / 399.0));
        int outs = 0;
        for (auto& p : v.paths) outs = std::max (outs, p.out + 1);
        w.peakDb = -240.0;
        for (int o = 0; o < outs; ++o)
        {
            double pk = 0.0, hz = 1000.0;
            db.push_back (fir::responseDb (v.paths, o, v.rate, freqs, &pk, &hz));
            if (pk > w.peakDb) { w.peakDb = pk; w.peakHz = std::max (1.0, hz); }
        }
        w.freqs = freqs;
        w.db.assign (freqs.size(), -240.0);
        for (auto& c : db) for (size_t i = 0; i < c.size(); ++i) w.db[i] = std::max (w.db[i], c[i]);
    }
    {
        const juce::ScopedLock l (lock);
        curveFreqs = std::move (freqs);
        curveDb = std::move (db);
        worst = std::move (w);
        curveFor = want;
    }
    if (onChange) onChange();
}

void ConvolutionState::run()
{
    while (! threadShouldExit())
    {
        // engines the audio threads gave back: freed here (a threaded engine waits for its worker to stop)
        std::vector<std::unique_ptr<ConvolutionProcessor::Slot>> freed;
        std::vector<std::pair<ConvolutionProcessor*, juce::String>> todo;
        {
            const juce::ScopedLock l (lock);
            for (auto* p : processors)
            {
                for (auto& r : p->retired) if (auto* s = r.exchange (nullptr)) freed.emplace_back (s);
                if (p->rate > 0.0 && p->builtKey != wantedKey (*p)) todo.push_back ({ p, wantedKey (*p) });
            }
        }
        freed.clear();
        loadCurve();
        for (auto& [p, key] : todo)
        {
            if (threadShouldExit()) break;
            // the processor may have gone meanwhile: build() checks under the lock before touching it
            bool alive;
            { const juce::ScopedLock l (lock); alive = std::find (processors.begin(), processors.end(), p) != processors.end(); }
            if (alive) build (*p, key);
        }
        wait (todo.empty() ? 40 : 1);
    }
}

//==============================================================================
ConvolutionProcessor::ConvolutionProcessor (std::shared_ptr<ConvolutionState> s, dsp::Convolver::Mode m)
    : state (std::move (s)), mode (m)
{
    state->attach (this);
}

ConvolutionProcessor::~ConvolutionProcessor()
{
    state->detach (this);
    delete incoming.exchange (nullptr);
    for (auto& r : retired) delete r.exchange (nullptr);
    delete current;
    delete next;
}

bool ConvolutionProcessor::prepare (double sampleRate, int numChannels, int maxBlock)
{
    // device stopped: nothing runs process() now, the engines can be dropped here
    delete incoming.exchange (nullptr);
    for (auto& r : retired) delete r.exchange (nullptr);
    delete current;
    delete next;
    current = next = nullptr;
    fadeLeft = 0;
    fadeLength = std::max (1, juce::roundToInt (0.030 * sampleRate));
    maxFrames = std::max (1, maxBlock);
    const int nc = juce::jlimit (1, fir::maxChannels, numChannels);
    bufA.assign ((size_t) nc * (size_t) maxFrames, 0.0);
    bufB.assign ((size_t) nc * (size_t) maxFrames, 0.0);
    ptrA.assign ((size_t) nc, nullptr);
    ptrB.assign ((size_t) nc, nullptr);
    for (int c = 0; c < nc; ++c) { ptrA[(size_t) c] = bufA.data() + (size_t) c * maxFrames; ptrB[(size_t) c] = bufB.data() + (size_t) c * maxFrames; }

    juce::String key, filter;
    {
        const juce::ScopedLock l (state->lock);
        rate = sampleRate;
        channels = nc;
        builtKey = {};
        status = {};
        status.rate = rate;
        status.channels = nc;
        state->lastPrepared = this;
        key = state->wantedKey (*this);
        filter = state->id;
    }
    // ready at once when no resampling is needed (the variant at this rate, or the cache): the track starts with it
    if (key.isNotEmpty() && state->lib->quick (filter, sampleRate, nc)) state->build (*this, key);
    if (auto* s = incoming.exchange (nullptr)) current = s;
    running = current != nullptr && current->engine != nullptr;
    state->notify();
    return true;
}

bool ConvolutionProcessor::isBypassed() const noexcept
{
    return ! running.load() && incoming.load() == nullptr;
}

void ConvolutionProcessor::retire (Slot* s) noexcept
{
    if (s == nullptr) return;
    for (auto& r : retired)
    {
        Slot* expected = nullptr;
        if (r.compare_exchange_strong (expected, s)) return;
    }
    // unreachable: a slot is taken only once one is known free (see process())
}

void ConvolutionProcessor::process (double* const* ch, int numChannels, int n) noexcept
{
    const int nc = std::min (numChannels, (int) ptrA.size());
    if (fadeLeft == 0 && incoming.load() != nullptr)
    {
        bool free = false;
        for (auto& r : retired) free = free || r.load() == nullptr;
        if (free)
        {
            next = incoming.exchange (nullptr);
            if (isDry (current, current ? current->engine.get() : nullptr) && isDry (next, next ? next->engine.get() : nullptr))
            {
                retire (current);
                current = next;
                next = nullptr;
            }
            else fadeLeft = fadeLength;
        }
    }
    if (fadeLeft == 0)
    {
        if (current != nullptr && current->engine != nullptr) current->engine->process (ch, nc, n);
        running = current != nullptr && current->engine != nullptr;
        return;
    }
    // 30 ms from the playing engine (or the dry signal) to the new one. The new engine has no past: fed the music at
    // full level at once, its output would start with a jump (after its latency, or after the main tap of a
    // linear-phase filter). So it is fed the music faded in, and builds up smoothly whatever its delay; the old one
    // fades out at its output.
    const int len = std::min (n, maxFrames);
    const int done = fadeLength - fadeLeft;
    auto ramp = [&] (int i) { return std::min (1.0, (double) (done + i + 1) / (double) fadeLength); };
    for (int c = 0; c < nc; ++c)
    {
        std::memcpy (ptrA[(size_t) c], ch[c], (size_t) len * sizeof (double));
        for (int i = 0; i < len; ++i) ptrB[(size_t) c][i] = ch[c][i] * ramp (i);
    }
    if (current != nullptr && current->engine != nullptr) current->engine->process (ptrA.data(), nc, len);
    if (next != nullptr && next->engine != nullptr) next->engine->process (ptrB.data(), nc, len);
    for (int c = 0; c < nc; ++c)
        for (int i = 0; i < len; ++i) ch[c][i] = ptrA[(size_t) c][i] * (1.0 - ramp (i)) + ptrB[(size_t) c][i];
    fadeLeft = std::max (0, fadeLeft - len);
    if (fadeLeft == 0)
    {
        retire (current);
        current = next;
        next = nullptr;
    }
    running = true;
}

void ConvolutionProcessor::reset() noexcept
{
    // a silent point: a fade in progress ends now, and nothing of the previous music rings on
    if (next != nullptr)
    {
        retire (current);
        current = next;
        next = nullptr;
        fadeLeft = 0;
    }
    if (current != nullptr && current->engine != nullptr) current->engine->reset();
    running = current != nullptr && current->engine != nullptr;
}

} // namespace nx
