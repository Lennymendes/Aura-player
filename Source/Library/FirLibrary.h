// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The imported convolution filters: each one copied into <data>/Convolution/<id>/ (the original may move or vanish),
// with meta.json (name, original file name, 4-channel order). A filter resampled for a chain rate is kept in
// <id>/cache/ so the next track at that rate starts at once; the cache is bounded (oldest files go first).
// Thread-safe (one lock): the UI lists / renames, background threads import and prepare.
#pragma once

#include "../DSP/FirFilter.h"

namespace nx
{

class FirLibrary
{
public:
    explicit FirLibrary (juce::File root);

    struct Entry
    {
        juce::String id, name, source;          // source: the original file name
        bool byOutputOrder = false;             // 4-channel .wav: LL, RL, LR, RR
        bool fourChannelWav = false;
        juce::String topology;                  // "Stéréo", "True Stereo 2x2"...
        juce::Array<double> rates;              // the rates it was made for
        int taps = 0;                           // longest path at its first rate
        bool missing = false;                   // its copy cannot be read any more
    };

    std::vector<Entry> list() const;
    bool find (const juce::String& id, Entry& out) const;
    /** Copies a .wav, .zip or .cfg (with the .wav it names) after checking it loads. */
    bool import (const juce::File& file, Entry& out, juce::String& error);
    bool rename (const juce::String& id, const juce::String& name);
    bool setOutputOrder (const juce::String& id, bool byOutput);
    bool remove (const juce::String& id);

    bool load (const juce::String& id, fir::Filter& out, juce::String& error) const;
    /** For a chain: from the cache when it was resampled before (fromCache), else prepared and, if resampled, cached. */
    fir::Prepared prepare (const juce::String& id, double rate, int channels, bool* fromCache = nullptr);
    /** True when prepare() needs no resampling (a variant at that rate, or a cached one): fast enough to wait for. */
    bool quick (const juce::String& id, double rate, int channels) const;

    static constexpr juce::int64 maxImportBytes = (juce::int64) 200 * 1024 * 1024;
    juce::int64 maxCacheBytes = (juce::int64) 512 * 1024 * 1024;   // tests lower it
    juce::File getRoot() const { return root; }

private:
    juce::File dirOf (const juce::String& id) const { return root.getChildFile (id); }
    juce::File cacheFile (const juce::String& id, double rate, int channels) const
    {
        return dirOf (id).getChildFile ("cache").getChildFile (juce::String (juce::roundToInt (rate)) + "_" + juce::String (channels) + ".fir");
    }
    juce::File sourceOf (const juce::String& id) const;
    Entry read (const juce::File& dir) const;
    void writeMeta (const juce::File& dir, const Entry& e) const;
    void trimCache (const juce::File& keep);

    juce::File root;
    mutable juce::CriticalSection lock;
};

} // namespace nx
