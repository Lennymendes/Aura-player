// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Lyrics from LRCLIB (https://lrclib.net), free, open, no key or account. Asked only when there are no local lyrics
// (.lrc / .txt next to the file, embedded tags), on a background thread, never from the audio thread.
//  - GET /api/get with title, artist, album and the exact duration (the server allows +/-2 s), then GET /api/search
//    filtered here (same artist, duration within 2 s) so that a namesake is never taken.
//  - Kept in the library (lyrics_cache): found / instrumental for good, "not found" asked again after 7 days; an
//    offline network, a timeout or a server error is not kept. The audio files are never written.
#pragma once

#include "Lyrics.h"
#include "Library.h"

namespace nx::lrclib
{

struct Query
{
    juce::String title, artist, album;
    double durationSeconds = 0.0;
};

enum class Status { Found, Instrumental, NotFound, Offline };

struct Result
{
    Status status = Status::Offline;
    Lyrics lyrics;              // source "LRCLIB"
    juce::String lrc;           // the text as LRCLIB gives it (synced LRC, else plain)
    bool fromCache = false;
};

inline constexpr const char* defaultBase = "https://lrclib.net/api";
inline constexpr juce::int64 notFoundRetryMs = 7LL * 24 * 3600 * 1000;

/** "Aura Player/<version> (NextDSP)", as LRCLIB asks clients to name themselves. */
juce::String userAgent();
/** Normalised artist | title | album | whole seconds. */
juce::String cacheKey (const Query& q);
Query queryFor (const TrackInfo& t);

/** The cache only (no network): nullopt when nothing usable is kept (never asked, or "not found" too old). */
std::optional<Result> cached (const Query& q, Library& lib);
/** Cache, then the network (blocking: call it from a background thread). */
Result fetch (const Query& q, Library& lib, const juce::String& base = defaultBase, int timeoutMs = 8000);

} // namespace nx::lrclib
