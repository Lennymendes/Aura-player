// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Cue sheets: an album stored as one image (WAV, FLAC, AIFF, WavPack...) or a few files, cut into tracks.
//  - external .cue next to the image: tracks "<sheet>.cue#track=N"
//  - embedded in the audio file (CUESHEET text tag in Vorbis comments / APEv2, else FLAC's native CUESHEET block):
//    tracks "<audio file>#cuetrack=N" (another key: never mixed up with an external sheet)
// Text: UTF-8 (with or without BOM), UTF-16 with BOM, else Windows-1252 / Latin-1. A track runs from its INDEX 01 to
// the next track's INDEX 01 in the same file (the pregap, INDEX 00, ends the previous track: gapless as on the disc);
// the first track of a later file starts at that file's beginning. Track 1 starts at its INDEX 01.
#pragma once

#include "AudioDecoder.h"
#include <vector>

namespace nx::cue
{

struct Track
{
    int number = 0;
    juce::String title, performer, songwriter, isrc;
    juce::File file;                        // the audio file it is in
    juce::int64 index00 = -1, index01 = -1; // CD frames (1/75 s), or samples when Sheet::inSamples
};

struct Sheet
{
    juce::String title, performer, date, genre, discId, catalog;
    std::vector<Track> tracks;
    bool inSamples = false;                 // FLAC's native block: positions are samples, not CD frames
};

/** UTF-8 (BOM or not), UTF-16 with a BOM, else Windows-1252. */
juce::String decodeText (const void* data, size_t size);
/** Parses the text of a sheet; FILE names are found next to `baseDir` (an extension that does not match is tried with
    flac / wv / wav / aiff, names compared without case). `embeddedIn` set: FILE lines are ignored, all in that file. */
bool parse (const juce::String& text, const juce::File& baseDir, Sheet& out, juce::String& error, const juce::File& embeddedIn = {});
bool readSheet (const juce::File& cueFile, Sheet& out, juce::String& error);
/** FLAC's CUESHEET metadata block (type 5). */
bool parseFlacBlock (const uint8_t* data, size_t size, const juce::File& audio, Sheet& out);
/** The sheet embedded in an audio file: the CUESHEET text tag first (titles, performers), the FLAC block otherwise. */
bool readEmbedded (const juce::File& audio, Sheet& out);

/** Where a track is: its file, start and end (end -1 = the end of the file), in CD frames or samples. */
struct Location
{
    juce::File audio;
    juce::int64 start = 0, end = -1;
    bool inSamples = false;
    int number = 0;
};
Location locate (const Sheet& sheet, size_t trackIndex);

juce::String externalUri (const juce::File& cueFile, int track);
juce::String embeddedUri (const juce::File& audio, int track);
bool isVirtualUri (const juce::String& uri);
/** Reads the sheet the uri points into and finds the track. */
bool resolve (const juce::String& uri, Location& out, juce::String& error);
/** The track's part of a decoder of its whole file (seek, length and end exact to the sample / DSD byte). */
std::unique_ptr<AudioDecoder> wrap (std::unique_ptr<AudioDecoder> whole, const Location& where, juce::String& error);

} // namespace nx::cue
