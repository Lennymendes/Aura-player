// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Time-synced lyrics: LRC parser (multiple time tags per line, [offset:], enhanced <mm:ss.xx> word tags
// stripped), local sources only (sidecar .lrc / .txt, embedded tags): no online lyrics service.
#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace nx
{

struct TrackInfo;

struct LyricLine
{
    double time = 0.0;      // seconds
    juce::String text;
};

struct Lyrics
{
    bool synced = false;
    std::vector<LyricLine> lines;   // sorted by time when synced
    juce::String plain;
    juce::String source;            // "Fichier .lrc", "Fichier .txt", "Tags"

    bool isEmpty() const noexcept { return lines.empty() && plain.isEmpty(); }
    /** Index of the line being sung at time t (-1 before the first line). */
    int indexAt (double t) const noexcept;
};

Lyrics parseLrc (const juce::String& text);
Lyrics loadLocalLyrics (const TrackInfo& track);

//== Editing (Paroles › Modifier / Synchronisation) =========================
/** "[mm:ss.xx]" for t seconds (never negative). */
juce::String formatLrcTime (double seconds);
/** The lyrics as LRC text: one time tag per synced line, the plain lines as they are. */
juce::String toLrc (const Lyrics& l);
/** Every time tag ([mm:ss.xx] and <mm:ss.xx> word tags) moved by `seconds`, never before 0; words and other tags untouched. */
juce::String shiftLrc (const juce::String& lrc, double seconds);
/** One line with its leading time tags replaced by a single one at `seconds` (the words are kept). */
juce::String stampLrcLine (const juce::String& line, double seconds);
/** The leading time of one LRC line, or -1. */
double lrcLineTime (const juce::String& line);
/** Where Aura keeps this track's lyrics: the sidecar .lrc of the audio file (the audio file itself is never written,
    DSD / DXD / WAV included). Empty for tracks that are not local files. */
juce::File lyricsFileFor (const TrackInfo& track);
/** The text to edit: that .lrc as it is (tags kept), else the current lyrics turned into LRC. */
juce::String editableLyrics (const TrackInfo& track);
/** Writes the .lrc next to the audio file; false with the reason. */
bool saveLyrics (const TrackInfo& track, const juce::String& lrc, juce::String& error);


} // namespace nx
