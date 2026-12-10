// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Time-synced lyrics: LRC parser (multiple time tags per line, [offset:], Enhanced LRC <mm:ss.xx> word tags kept
// as word timings for the karaoke highlight), local sources (sidecar .lrc / .txt, embedded tags).
#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace nx
{

struct TrackInfo;

/** One word of an Enhanced LRC line: from `time`, the characters [start, start + length) of the line's text.
    A tag with no word after it (the end of the last word) is a word of length 0. */
struct LyricWord
{
    double time = 0.0;
    int start = 0, length = 0;
};

struct LyricLine
{
    double time = 0.0;      // seconds
    juce::String text;
    std::vector<LyricWord> words;   // empty: a plain LRC line (the whole line at once)
};

struct Lyrics
{
    bool synced = false;
    std::vector<LyricLine> lines;   // sorted by time when synced
    juce::String plain;
    juce::String source;            // "Fichier .lrc", "Fichier .txt", "Tags"

    double offset = 0.0;            // the listener's own correction (seconds, + = lyrics earlier), kept per track by the library

    bool isEmpty() const noexcept { return lines.empty() && plain.isEmpty(); }
    /** Index of the line being sung at time t (-1 before the first line). */
    int indexAt (double t) const noexcept;
    /** Enhanced LRC: how many characters of line `index` are sung at time t, fractional inside the current word
        (a word fills until the next word, the last one for 1 s at most, never past the next line). -1: no word timings. */
    double sungCharacters (int index, double t) const noexcept;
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
/** Why no .lrc can be written next to this track (a cue sheet / SACD image track, a NAS or streaming track, an .lrc
    already there), empty when it can. Such lyrics stay usable from Aura's cache. */
juce::String lyricsFileBlockedReason (const TrackInfo& track);
/** Writes the .lrc next to the audio file; false with the reason. */
bool saveLyrics (const TrackInfo& track, const juce::String& lrc, juce::String& error);


} // namespace nx
