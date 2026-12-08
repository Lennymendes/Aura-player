// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Partitioned FIR convolution, 64-bit (pffft double), for room correction, linear-phase and binaural filters.
//
// Two levels of uniform partitions (overlap-save):
//  - head: blocks of B samples (B = 128 at 44,1 kHz ... 1024 at 352,8 kHz, about 3 ms), on the calling thread. The
//    latency of the whole convolver is B samples.
//  - tail: blocks of T = 16 B, from tap H = 3 T on. Threaded mode: a worker computes each tail block, which is needed
//    only 2 T + B samples after its input is complete; if the worker is late (machine overloaded), the calling thread
//    computes the block itself at the deadline, so a block is never missing. Synchronous mode (the decoder thread,
//    which runs ahead of real time): always computed by the calling thread.
// process() never allocates nor locks. prepare() does all the work: allocation, FFT of the partitions, worker start.
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>
#include <vector>

namespace nx::dsp
{

/** One impulse response from an input channel to an output channel (a stereo filter: 0->0, 1->1; True Stereo: 4). */
struct FirPath
{
    int in = 0, out = 0;
    std::vector<double> ir;
};

class Convolver
{
public:
    enum class Mode { Threaded, Synchronous };

    Convolver();
    ~Convolver();
    Convolver (const Convolver&) = delete;
    Convolver& operator= (const Convolver&) = delete;

    /** Not on the audio thread. A channel below numChannels with no path to it is passed through (delayed by the
        latency). False (and `error`) when a path is invalid. */
    bool prepare (double sampleRate, int numChannels, const std::vector<FirPath>& paths, Mode mode, juce::String* error = nullptr);
    /** In place, planar. Output = input convolved, latency() samples late. No allocation, no lock. */
    void process (double* const* channels, int numChannels, int numFrames) noexcept;
    /** Silent point: forget the past (no tail of the previous music). Same thread as process(). */
    void reset() noexcept;
    void release();

    int latency() const noexcept { return B; }
    bool isPrepared() const noexcept { return numCh > 0; }
    int headBlock() const noexcept { return B; }
    int tailBlock() const noexcept { return P1 > 0 ? T : 0; }
    static int headBlockFor (double sampleRate) noexcept;

    /** Tail blocks the worker had not finished in time (computed by the calling thread instead). */
    std::atomic<int> lateBlocks { 0 };
    /** Tests: the worker waits this long before each block (a slow machine). */
    std::atomic<int> workerDelayMs { 0 };

private:
    struct Buf
    {
        double* p = nullptr;
        size_t n = 0;
        void alloc (size_t count);
        void clear() noexcept;
        ~Buf();
        double* data() const noexcept { return p; }
    };
    struct PathData { int in, out; Buf h0, h1; };
    struct Channel { Buf inHead, inTail, fdl0, fdl1, acc; bool used = false; };
    struct Result { Buf data; std::atomic<juce::int64> done { -1 }; };
    class Worker;

    void headBlockDone() noexcept;
    void tailBlockDone() noexcept;
    void computeTail (juce::int64 job, double* const* out, double* spec, double* time, double* work, juce::int64 validFrom) noexcept;
    void addTail (juce::int64 job, const double* const* blocks) noexcept;
    void mergeTail() noexcept;
    bool prepareImpl (double sampleRate, int numChannels, const std::vector<FirPath>& paths, Mode mode, juce::String* error);
    void workerRun();

    int numCh = 0, B = 128, T = 2048, H = 6144, N0 = 256, N1 = 4096, P0 = 0, P1 = 0, R1 = 0, accMask = 0;
    Mode mode = Mode::Threaded;
    void* setup0 = nullptr;
    void* setup1 = nullptr;
    std::vector<PathData> paths;
    std::vector<Channel> ch;
    Buf spec0, time0, work0, spec1, time1, work1, wspec, wtime, wwork;
    static constexpr int numResults = 4;
    Result results[numResults];
    std::vector<double*> fallbackOut;           // per channel, into time1-sized scratch (prepared)
    Buf fallbackData;

    int fill0 = 0, fill1 = 0;
    juce::int64 headIndex = 0;                  // head blocks completed since reset
    juce::int64 tailIndex = 0;                  // tail blocks submitted since reset (+ base)
    juce::int64 emitTime = 0;                   // output samples emitted since reset
    std::atomic<juce::int64> submitted { -1 }, mergeNext { 0 }, validFrom1 { 0 };
    std::unique_ptr<Worker> worker;
};

} // namespace nx::dsp
