// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Playlist files: M3U / M3U8 (#EXTM3U, #EXTINF) and PLS, read and written.
//  - read: absolute or relative paths (to the playlist's folder), "file://" URLs, \ or / separators; UTF-8 (BOM or
//    not; always for .m3u8), else Windows-1252 / Latin-1 (old .m3u)
//  - import: every entry matched to the library (its path), a file not indexed yet but readable is added, the rest is
//    reported by name
//  - export: .m3u8 (UTF-8, #EXTINF) or .pls, paths absolute or relative to the playlist file
#pragma once

#include "Library.h"
#include <vector>

namespace nx::playlistfile
{

struct Entry
{
    juce::String location;          // as written: path or URL
    juce::String title;             // #EXTINF / TitleN, may be empty
    double seconds = -1.0;          // #EXTINF / LengthN, -1 unknown
};

bool read (const juce::File& file, std::vector<Entry>& out, juce::String& error);
/** The entry as a file (relative paths from `base`, file:// URLs decoded); an http(s) URL gives an empty File. */
juce::File resolve (const Entry& e, const juce::File& base);

enum class Format { M3U8, PLS };
bool write (const juce::File& target, const std::vector<Entry>& entries, Format format);

struct ImportReport
{
    juce::int64 playlistId = 0;
    int found = 0;
    juce::StringArray missing;       // as written in the file
};
/** A new local playlist named after the file. */
ImportReport importInto (Library& library, const juce::File& file, juce::String& error);
/** Writes a playlist of the library; tracks that are not a file of their own (a cue sheet track, a stream) are
    left out and counted in `skipped`. */
bool exportFrom (Library& library, juce::int64 playlistId, const juce::File& target, Format format, bool relativePaths, int& skipped);

} // namespace nx::playlistfile
