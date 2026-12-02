// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Tests only: the CPU time of the calling thread, so a load measurement does not count the time a shared CI machine
// gave to other work. No JUCE here (windows.h stays out of the JUCE headers).
#if defined (_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <time.h>
#endif

namespace nxtest
{

/** Seconds of CPU used by this thread; negative where the system cannot say precisely (the caller uses the clock). */
double threadCpuSeconds()
{
   #if defined (_WIN32)
    // shortcut: GetThreadTimes counts in scheduler ticks (~16 ms), too coarse for short passes: the wall clock is used
    return -1.0;
   #else
    timespec ts {};
    if (clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return -1.0;
    return (double) ts.tv_sec + (double) ts.tv_nsec * 1e-9;
   #endif
}

} // namespace nxtest
