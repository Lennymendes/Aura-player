// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// ReplayGain: tags (ReplayGain 1 / 2, EBU R128 of Opus) or Aura's own BS.1770-4 measurement, all brought to the
// ReplayGain 2 reference (-18 LUFS), and the engine's single gain stage that also carries the Auto-Headroom:
//     gain = ReplayGain + preamp, then capped so that peak + gain stays under the ceiling
//     (ceiling = the Auto-Headroom one when it is on, 0 dBFS when only the ReplayGain anti-clipping is).
// ReplayGain off and Auto-Headroom off: 0 dB, nothing touches the samples (bit-perfect).
#pragma once

#include <juce_core/juce_core.h>
#include <cmath>
#include <limits>

namespace nx::replaygain
{

enum class Mode { Off = 0, Album = 1, Track = 2, Auto = 3 };

inline constexpr double none = std::numeric_limits<double>::quiet_NaN();

/** Tag values at the -18 LUFS reference: gains in dB, peaks in dBFS (NaN = absent). */
struct Tags
{
    double trackGain = none, trackPeak = none, albumGain = none, albumPeak = none;
};

/** "-6.54 dB", "+2,10 dB", "-6.54" -> dB; NaN when it is not a number. */
inline double parseGain (const juce::String& text)
{
    const auto s = text.trim().replaceCharacter (',', '.').upToFirstOccurrenceOf (" ", false, false).trim();
    if (s.isEmpty() || ! s.containsOnly ("+-.0123456789") || ! s.containsAnyOf ("0123456789")) return none;
    const double v = s.getDoubleValue();
    return std::abs (v) <= 60.0 ? v : none;
}

/** Linear peak ("0.988547") -> dBFS; NaN when absent or not positive. */
inline double parsePeak (const juce::String& text)
{
    const auto s = text.trim().replaceCharacter (',', '.');
    if (s.isEmpty() || ! s.containsOnly ("+.0123456789eE-")) return none;
    const double v = s.getDoubleValue();
    return v > 0.0 && v < 100.0 ? 20.0 * std::log10 (v) : none;
}

/** Opus R128_*_GAIN: a Q7.8 integer (RFC 7845, dB = value / 256) at -23 LUFS -> +5 dB to reach -18 LUFS.
    It is relative to the header's output gain, which libopusfile has already applied: never added twice. */
inline double parseR128 (const juce::String& text)
{
    const auto s = text.trim();
    if (s.isEmpty() || ! s.containsOnly ("+-0123456789")) return none;
    const int q78 = s.getIntValue();
    return q78 >= -32768 && q78 <= 32767 ? q78 / 256.0 + 5.0 : none;
}

/** From lowercase tag fields (ID3 TXXX, Vorbis / Opus comments, APEv2, MP4 "----"). R128 tags win when present
    (an Opus file's standard ones); the peaks then stay unknown (the measured True Peak is preferred anyway). */
inline Tags read (const juce::StringPairArray& f)
{
    Tags t;
    t.trackGain = parseR128 (f.getValue ("r128_track_gain", {}));
    t.albumGain = parseR128 (f.getValue ("r128_album_gain", {}));
    if (std::isnan (t.trackGain)) t.trackGain = parseGain (f.getValue ("replaygain_track_gain", {}));
    if (std::isnan (t.albumGain)) t.albumGain = parseGain (f.getValue ("replaygain_album_gain", {}));
    t.trackPeak = parsePeak (f.getValue ("replaygain_track_peak", {}));
    t.albumPeak = parsePeak (f.getValue ("replaygain_album_peak", {}));
    return t;
}

enum class Source { None, TagAlbum, TagTrack, MeasuredAlbum, MeasuredTrack };

struct Choice
{
    double gainDb = none;     // NaN = ReplayGain off (or a DSD source left alone)
    double peakDb = none;     // the tag's peak that goes with it (dBFS), the fallback when no True Peak is measured
    Source source = Source::None;
};

/** What one track gets. `albumContext`: Auto mode reads the album gain (Album when the play order follows an album).
    Tags first, then Aura's measurement (an album's only when all its tracks are measured), else the preamp for
    files without ReplayGain. */
inline Choice choose (Mode mode, bool albumContext, const Tags& tags, double trackLufs, double albumLufs,
                      double preampDb, double noRgPreampDb)
{
    Choice c;
    if (mode == Mode::Off) return c;
    const bool album = mode == Mode::Album || (mode == Mode::Auto && albumContext);
    if (album && std::isfinite (tags.albumGain))   c = { tags.albumGain + preampDb, tags.albumPeak, Source::TagAlbum };
    else if (album && std::isfinite (albumLufs))   c = { -18.0 - albumLufs + preampDb, none, Source::MeasuredAlbum };
    else if (std::isfinite (tags.trackGain))       c = { tags.trackGain + preampDb, tags.trackPeak, Source::TagTrack };
    else if (std::isfinite (trackLufs))            c = { -18.0 - trackLufs + preampDb, none, Source::MeasuredTrack };
    else                                           c = { noRgPreampDb, none, Source::None };
    return c;
}

/** The single gain stage (dB). `peakDb`: the measured True Peak, else the tag's peak (NaN = unknown: no cap). */
inline double stageDb (bool autoHeadroom, double ceilingDb, bool rgAntiClip, double rgDb, double peakDb) noexcept
{
    const bool rg = std::isfinite (rgDb);
    double g = rg ? rgDb : 0.0;
    if ((autoHeadroom || (rg && rgAntiClip)) && std::isfinite (peakDb))
        g = std::min (g, (autoHeadroom ? ceilingDb : 0.0) - peakDb);
    return autoHeadroom || rg ? g : 0.0;
}

inline double linear (double db) noexcept { return db == 0.0 ? 1.0 : std::pow (10.0, db / 20.0); }

} // namespace nx::replaygain
