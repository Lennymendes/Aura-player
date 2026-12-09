// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// WavPack (.wv) through libwavpack (BSD): integer PCM 8..32 bits delivered bit-exact (int32 left-justified), 32-bit
// float as double, up to 8 channels and DXD; a hybrid file plays lossless when its correction file (.wvc) sits next
// to it; DSD-in-WavPack delivered as DSD bytes (MSB first), never through PCM. APEv2 tags read by the tag reader.
#pragma once

#include "AudioDecoder.h"

namespace nx
{

namespace wavpack
{
    /** Opens a WavPack stream; `path` (when known) finds the .wvc correction file next to it. */
    std::unique_ptr<AudioDecoder> open (std::unique_ptr<juce::InputStream>& stream, const juce::String& path, juce::String& error);

    /** APEv2 / ID3v1 tags of a WavPack stream: (key, value) text items and the front cover (binary item). */
    struct Tags
    {
        juce::StringPairArray items;          // keys as written ("Title", "REPLAYGAIN_TRACK_GAIN", "Cuesheet"...)
        juce::MemoryBlock cover;
    };
    bool readTags (juce::InputStream& stream, Tags& out);

    /** "wvpk" at the start. */
    inline bool isWavPack (const uint8_t* magic) { return std::memcmp (magic, "wvpk", 4) == 0; }
}

} // namespace nx
