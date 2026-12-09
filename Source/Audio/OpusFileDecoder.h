// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Opus (.opus) through opusfile (BSD): 48 kHz float, the pre-skip and the end trimming of the stream respected (gapless
// to the sample), the header's output gain applied by opusfile (once: Aura never adds it again), channels put in
// WAV order. Lossy: never bit-perfect by nature.
#pragma once

#include "AudioDecoder.h"
#include <vector>

namespace nx
{

namespace opus
{
    /** "OggS" with an "OpusHead" first packet. */
    bool isOpus (juce::InputStream& stream);
    std::unique_ptr<AudioDecoder> open (std::unique_ptr<juce::InputStream>& stream, juce::String& error);
    /** The OpusTags comments ("KEY=value", UTF-8), R128_TRACK_GAIN / R128_ALBUM_GAIN among them. */
    bool readComments (juce::InputStream& stream, std::vector<juce::String>& comments);
}

} // namespace nx
