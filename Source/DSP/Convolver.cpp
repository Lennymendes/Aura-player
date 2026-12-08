// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "Convolver.h"
#include <pffft_double.h>
#include <cmath>
#include <cstring>
#include <new>

namespace nx::dsp
{

namespace
{
    PFFFTD_Setup* S (void* p) noexcept { return static_cast<PFFFTD_Setup*> (p); }
    int nextPow2 (int n) noexcept { int p = 1; while (p < n) p <<= 1; return p; }
}

//==============================================================================
void Convolver::Buf::alloc (size_t count)
{
    if (p != nullptr) pffftd_aligned_free (p);
    n = count;
    p = count > 0 ? static_cast<double*> (pffftd_aligned_malloc (count * sizeof (double))) : nullptr;
    if (count > 0 && p == nullptr) throw std::bad_alloc();
    clear();
}

void Convolver::Buf::clear() noexcept { if (p != nullptr) std::memset (p, 0, n * sizeof (double)); }

Convolver::Buf::~Buf() { if (p != nullptr) pffftd_aligned_free (p); }

//==============================================================================
class Convolver::Worker : public juce::Thread
{
public:
    explicit Worker (Convolver& c) : juce::Thread ("Aura FIR tail"), owner (c) {}
    void run() override { owner.workerRun(); }
    Convolver& owner;
};

Convolver::Convolver() = default;
Convolver::~Convolver() { release(); }

int Convolver::headBlockFor (double sampleRate) noexcept
{
    // about 3 ms whatever the rate: 128 at 44,1 / 48 kHz, 256 at 88,2 / 96, 512 at 176,4 / 192, 1024 at 352,8 / 384
    int b = 128;
    while (b < 1024 && sampleRate > 44100.0 * (b / 128) * 1.5) b <<= 1;
    return b;
}

void Convolver::release()
{
    if (worker != nullptr) { worker->stopThread (4000); worker.reset(); }
    if (setup0 != nullptr) { pffftd_destroy_setup (S (setup0)); setup0 = nullptr; }
    if (setup1 != nullptr) { pffftd_destroy_setup (S (setup1)); setup1 = nullptr; }
    paths.clear();
    ch.clear();
    numCh = 0;
    P0 = P1 = 0;
}

bool Convolver::prepare (double sampleRate, int numChannels, const std::vector<FirPath>& in, Mode m, juce::String* error)
{
    try { return prepareImpl (sampleRate, numChannels, in, m, error); }
    catch (const std::bad_alloc&)
    {
        release();
        if (error != nullptr) *error = juce::String::fromUTF8 ("mémoire insuffisante pour ce filtre");
        return false;
    }
}

bool Convolver::prepareImpl (double sampleRate, int numChannels, const std::vector<FirPath>& in, Mode m, juce::String* error)
{
    release();
    auto fail = [error] (const char* e) { if (error != nullptr) *error = juce::String::fromUTF8 (e); return false; };
    if (numChannels < 1 || numChannels > 32 || sampleRate <= 0.0) return fail ("format de flux invalide");
    size_t longest = 1;
    for (auto& p : in)
    {
        if (p.in < 0 || p.out < 0 || p.in >= numChannels || p.out >= numChannels) return fail ("chemin de filtre hors des canaux du flux");
        if (p.ir.empty()) return fail ("réponse impulsionnelle vide");
        for (double v : p.ir) if (! std::isfinite (v)) return fail ("réponse impulsionnelle non finie (NaN / infini)");
        longest = std::max (longest, p.ir.size());
    }
    mode = m;
    B = headBlockFor (sampleRate);
    T = 16 * B;
    H = 3 * T;
    N0 = 2 * B;
    N1 = 2 * T;
    P0 = (int) ((std::min (longest, (size_t) H) + (size_t) B - 1) / (size_t) B);
    P1 = longest > (size_t) H ? (int) ((longest - (size_t) H + (size_t) T - 1) / (size_t) T) : 0;
    R1 = P1 + 8;
    numCh = numChannels;

    // every channel without a path: passed through (a unit impulse), so all channels keep the same latency
    std::vector<const FirPath*> all;
    for (auto& p : in) all.push_back (&p);
    std::vector<FirPath> dry;
    dry.reserve ((size_t) numChannels);
    for (int c = 0; c < numChannels; ++c)
    {
        bool has = false;
        for (auto& p : in) has = has || p.out == c;
        if (! has) dry.push_back ({ c, c, { 1.0 } });
    }
    for (auto& p : dry) all.push_back (&p);

    setup0 = pffftd_new_setup (N0, PFFFT_REAL);
    if (P1 > 0) setup1 = pffftd_new_setup (N1, PFFFT_REAL);
    if (setup0 == nullptr || (P1 > 0 && setup1 == nullptr)) { release(); return fail ("taille de FFT non prise en charge"); }

    for (auto* b : { &spec0, &time0, &work0 }) b->alloc ((size_t) N0);
    if (P1 > 0) for (auto* b : { &spec1, &time1, &work1, &wspec, &wtime, &wwork }) b->alloc ((size_t) N1);

    // the IR partitions, transformed once; 1/N folded in (the inverse FFT is not scaled)
    paths.resize (all.size());
    for (size_t i = 0; i < all.size(); ++i)
    {
        auto& d = paths[i];
        const auto& ir = all[i]->ir;
        d.in = all[i]->in;
        d.out = all[i]->out;
        d.h0.alloc ((size_t) P0 * (size_t) N0);
        for (int p = 0; p < P0; ++p)
        {
            time0.clear();
            for (int k = 0; k < B; ++k)
                if (const size_t at = (size_t) p * (size_t) B + (size_t) k; at < ir.size() && at < (size_t) H) time0.p[k] = ir[at] / N0;
            pffftd_transform (S (setup0), time0.p, d.h0.p + (size_t) p * (size_t) N0, work0.p, PFFFT_FORWARD);
        }
        if (P1 > 0)
        {
            d.h1.alloc ((size_t) P1 * (size_t) N1);
            for (int p = 0; p < P1; ++p)
            {
                time1.clear();
                for (int k = 0; k < T; ++k)
                    if (const size_t at = (size_t) H + (size_t) p * (size_t) T + (size_t) k; at < ir.size()) time1.p[k] = ir[at] / N1;
                pffftd_transform (S (setup1), time1.p, d.h1.p + (size_t) p * (size_t) N1, work1.p, PFFFT_FORWARD);
            }
        }
    }

    // the output accumulator holds what is due up to H + 2 T ahead
    const int accSize = nextPow2 (H + 4 * T + 4 * B);
    accMask = accSize - 1;
    ch.clear();
    ch.resize ((size_t) numChannels);
    for (auto& p : paths) ch[(size_t) p.in].used = true;
    for (int c = 0; c < numChannels; ++c)
    {
        auto& k = ch[(size_t) c];
        k.acc.alloc ((size_t) accSize);
        if (! k.used) continue;
        k.inHead.alloc ((size_t) N0);
        k.fdl0.alloc ((size_t) P0 * (size_t) N0);
        if (P1 > 0) { k.inTail.alloc ((size_t) N1); k.fdl1.alloc ((size_t) R1 * (size_t) N1); }
    }
    if (P1 > 0)
    {
        for (auto& r : results) { r.data.alloc ((size_t) numChannels * (size_t) T); r.done = -1; }
        fallbackData.alloc ((size_t) numChannels * (size_t) T);
        fallbackOut.assign ((size_t) numChannels, nullptr);
        for (int c = 0; c < numChannels; ++c) fallbackOut[(size_t) c] = fallbackData.p + (size_t) c * (size_t) T;
    }
    submitted = -1;
    mergeNext = 0;
    validFrom1 = 0;
    tailIndex = 0;
    reset();
    if (P1 > 0 && mode == Mode::Threaded)
    {
        worker = std::make_unique<Worker> (*this);
        worker->startThread (juce::Thread::Priority::high);
    }
    return true;
}

void Convolver::reset() noexcept
{
    fill0 = fill1 = 0;
    headIndex = 0;
    emitTime = 0;
    for (auto& k : ch)
    {
        k.acc.clear();
        k.inHead.clear();
        k.fdl0.clear();
        k.inTail.clear();
        // fdl1 is read by the worker: not cleared, its blocks from before the reset are ignored instead
    }
    // tail jobs keep a global number: what was submitted before is dropped (worker results included)
    validFrom1 = tailIndex;
    mergeNext = tailIndex;
}

//==============================================================================
void Convolver::process (double* const* io, int numChannels, int n) noexcept
{
    if (numCh == 0) return;
    const int nc = std::min (numChannels, numCh);
    int done = 0;
    while (done < n)
    {
        const int chunk = std::min (n - done, B - fill0);
        for (int c = 0; c < nc; ++c)
        {
            auto& k = ch[(size_t) c];
            double* x = io[c] + done;
            if (k.used)
            {
                std::memcpy (k.inHead.p + B + fill0, x, (size_t) chunk * sizeof (double));
                if (P1 > 0) std::memcpy (k.inTail.p + T + fill1, x, (size_t) chunk * sizeof (double));
            }
            // output: what is due B samples ago (zero before the first block: the latency)
            for (int i = 0; i < chunk; ++i)
            {
                auto& a = k.acc.p[(emitTime + i - B) & accMask];
                x[i] = emitTime + i >= B ? a : 0.0;
                if (emitTime + i >= B) a = 0.0;
            }
        }
        emitTime += chunk;
        fill0 += chunk;
        if (P1 > 0) fill1 += chunk;
        done += chunk;
        if (P1 > 0 && fill1 == T) tailBlockDone();       // before the head: a synchronous tail is merged at once
        if (fill0 == B) headBlockDone();
    }
}

void Convolver::headBlockDone() noexcept
{
    fill0 = 0;
    const int slot = (int) (headIndex % P0);
    for (auto& k : ch)
    {
        if (! k.used) continue;
        pffftd_transform (S (setup0), k.inHead.p, k.fdl0.p + (size_t) slot * (size_t) N0, work0.p, PFFFT_FORWARD);
        std::memmove (k.inHead.p, k.inHead.p + B, (size_t) B * sizeof (double));   // overlap-save: keep the last block
    }
    const juce::int64 origin = headIndex * B;
    for (int o = 0; o < numCh; ++o)
    {
        bool any = false;
        spec0.clear();
        for (auto& d : paths)
        {
            if (d.out != o) continue;
            any = true;
            const auto& fdl = ch[(size_t) d.in].fdl0;
            for (int p = 0; p < P0 && p <= headIndex; ++p)
                pffftd_zconvolve_accumulate (S (setup0), fdl.p + (size_t) ((headIndex - p) % P0) * (size_t) N0, d.h0.p + (size_t) p * (size_t) N0, spec0.p, 1.0);
        }
        if (! any) continue;
        pffftd_transform (S (setup0), spec0.p, time0.p, work0.p, PFFFT_BACKWARD);
        auto* acc = ch[(size_t) o].acc.p;
        for (int i = 0; i < B; ++i) acc[(origin + i) & accMask] += time0.p[B + i];
    }
    ++headIndex;
    if (P1 > 0) mergeTail();
}

void Convolver::tailBlockDone() noexcept
{
    fill1 = 0;
    const juce::int64 job = tailIndex++;
    const int slot = (int) (job % R1);
    for (auto& k : ch)
    {
        if (! k.used) continue;
        pffftd_transform (S (setup1), k.inTail.p, k.fdl1.p + (size_t) slot * (size_t) N1, work1.p, PFFFT_FORWARD);
        std::memmove (k.inTail.p, k.inTail.p + T, (size_t) T * sizeof (double));
    }
    if (mode == Mode::Synchronous)
    {
        computeTail (job, fallbackOut.data(), spec1.p, time1.p, work1.p, validFrom1.load());
        addTail (job, fallbackOut.data());
        mergeNext = job + 1;
        return;
    }
    submitted.store (job, std::memory_order_release);      // the worker polls every ms: no lock taken here
}

void Convolver::computeTail (juce::int64 job, double* const* out, double* spec, double* time, double* work, juce::int64 validFrom) noexcept
{
    for (int o = 0; o < numCh; ++o)
    {
        std::memset (spec, 0, (size_t) N1 * sizeof (double));
        bool any = false;
        for (auto& d : paths)
        {
            if (d.out != o || d.h1.p == nullptr) continue;
            any = true;
            const auto& fdl = ch[(size_t) d.in].fdl1;
            for (int p = 0; p < P1 && job - p >= validFrom; ++p)
                pffftd_zconvolve_accumulate (S (setup1), fdl.p + (size_t) ((job - p) % R1) * (size_t) N1, d.h1.p + (size_t) p * (size_t) N1, spec, 1.0);
        }
        if (! any) { std::memset (out[o], 0, (size_t) T * sizeof (double)); continue; }
        pffftd_transform (S (setup1), spec, time, work, PFFFT_BACKWARD);
        std::memcpy (out[o], time + T, (size_t) T * sizeof (double));
    }
}

void Convolver::addTail (juce::int64 job, const double* const* blocks) noexcept
{
    // job j (counted from the last reset) is the tail's output for times [j T + H, (j + 1) T + H)
    const juce::int64 origin = (job - validFrom1.load()) * T + H;
    for (int o = 0; o < numCh; ++o)
    {
        auto* acc = ch[(size_t) o].acc.p;
        for (int i = 0; i < T; ++i) acc[(origin + i) & accMask] += blocks[o][i];
    }
}

void Convolver::mergeTail() noexcept
{
    // every head block: take the worker's finished tail blocks; one due now and not finished: computed here
    for (;;)
    {
        const juce::int64 j = mergeNext.load();
        if (j >= tailIndex) return;
        auto& r = results[j % numResults];
        if (r.done.load (std::memory_order_acquire) == j)
        {
            const double* blocks[32];
            for (int o = 0; o < numCh; ++o) blocks[o] = r.data.p + (size_t) o * (size_t) T;
            addTail (j, blocks);
        }
        else
        {
            // due: its first sample is emitted with the head block that starts at j T + H
            const juce::int64 due = ((j - validFrom1.load()) * T + H) / B;
            if (headIndex < due) return;
            lateBlocks.fetch_add (1, std::memory_order_relaxed);
            computeTail (j, fallbackOut.data(), spec1.p, time1.p, work1.p, validFrom1.load());
            addTail (j, fallbackOut.data());
        }
        mergeNext = j + 1;
    }
}

void Convolver::workerRun()
{
    juce::int64 next = 0;
    double* out[32];
    while (! worker->threadShouldExit())
    {
        const juce::int64 last = submitted.load (std::memory_order_acquire);
        if (next > last) { worker->wait (1); continue; }
        next = std::max (next, mergeNext.load());           // merged / taken over / before a reset: skipped
        if (next > last) continue;
        if (const int d = workerDelayMs.load(); d > 0) juce::Thread::sleep (d);
        auto& r = results[next % numResults];
        for (int o = 0; o < numCh; ++o) out[o] = r.data.p + (size_t) o * (size_t) T;
        // shortcut: a worker later than R1 - P1 blocks reads tail spectra already overwritten; its result is then
        // dropped (mergeNext has moved past it), so only wasted work, never wrong audio
        computeTail (next, out, wspec.p, wtime.p, wwork.p, validFrom1.load());
        r.done.store (next, std::memory_order_release);
        ++next;
    }
}

} // namespace nx::dsp
