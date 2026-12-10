// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "LyricsOnline.h"
#include "../Providers/Http.h"

namespace nx::lrclib
{

namespace
{
    juce::String norm (const juce::String& s)
    {
        return s.toLowerCase().removeCharacters ("'\".,!?()[]-_&/").replace ("  ", " ").trim();
    }

    Result fromJson (const juce::var& v)
    {
        Result r;
        if (static_cast<bool> (v.getProperty ("instrumental", false)))
        {
            r.status = Status::Instrumental;
            return r;
        }
        const auto synced = v.getProperty ("syncedLyrics", {}).toString(), plain = v.getProperty ("plainLyrics", {}).toString();
        r.lrc = synced.isNotEmpty() ? synced : plain;
        r.status = r.lrc.isNotEmpty() ? Status::Found : Status::NotFound;
        return r;
    }

    void finish (Result& r)
    {
        if (r.status == Status::Found)
        {
            r.lyrics = parseLrc (r.lrc);
            r.lyrics.source = "LRCLIB";
        }
    }
}

juce::String userAgent() { return "Aura Player/" NX_VERSION " (NextDSP)"; }

juce::String cacheKey (const Query& q)
{
    return norm (q.artist) + "|" + norm (q.title) + "|" + norm (q.album) + "|" + juce::String (juce::roundToInt (q.durationSeconds));
}

Query queryFor (const TrackInfo& t)
{
    return { t.title, t.displayArtist(), t.album, t.duration };
}

std::optional<Result> cached (const Query& q, Library& lib)
{
    const auto e = lib.getLyricsCache (cacheKey (q));
    if (! e.has_value()) return std::nullopt;
    Result r;
    r.fromCache = true;
    if (e->status == 3)
    {
        if (juce::Time::currentTimeMillis() - e->fetchedMs > notFoundRetryMs) return std::nullopt;
        r.status = Status::NotFound;
        return r;
    }
    r.status = e->status == 2 ? Status::Instrumental : Status::Found;
    r.lrc = e->synced.isNotEmpty() ? e->synced : e->plain;
    finish (r);
    return r;
}

Result fetch (const Query& q, Library& lib, const juce::String& base, int timeoutMs)
{
    if (auto c = cached (q, lib)) return *c;
    Result r;
    if (q.title.isEmpty() || q.artist.isEmpty()) { r.status = Status::NotFound; return r; }

    juce::StringPairArray headers;
    headers.set ("User-Agent", userAgent());
    auto get = [&] (const juce::String& path, const juce::StringPairArray& params)
    {
        juce::URL u (base + path);
        for (int i = 0; i < params.size(); ++i) u = u.withParameter (params.getAllKeys()[i], params.getAllValues()[i]);
        return httpRequest ("GET", u, headers, {}, timeoutMs);
    };

    juce::StringPairArray p;
    p.set ("track_name", q.title);
    p.set ("artist_name", q.artist);
    if (q.album.isNotEmpty()) p.set ("album_name", q.album);
    if (q.durationSeconds > 0.0) p.set ("duration", juce::String (juce::roundToInt (q.durationSeconds)));
    const auto exact = get ("/get", p);
    if (exact.status == 200)
        r = fromJson (exact.json());
    else if (exact.status == 404)
    {
        // no exact match: a search, kept only for the same artist and a duration within 2 s
        juce::StringPairArray sp;
        sp.set ("track_name", q.title);
        sp.set ("artist_name", q.artist);
        const auto found = get ("/search", sp);
        if (found.status != 200) { r.status = found.status == 404 ? Status::NotFound : Status::Offline; }
        else
        {
            r.status = Status::NotFound;
            const auto results = found.json();                  // kept alive: getArray() points into it
            if (const auto* list = results.getArray())
                for (auto& v : *list)
                {
                    const double d = v.getProperty ("duration", 0.0);
                    if (norm (v.getProperty ("artistName", {}).toString()) == norm (q.artist)
                        && (q.durationSeconds <= 0.0 || std::abs (d - q.durationSeconds) <= 2.0))
                        if (auto m = fromJson (v); m.status != Status::NotFound) { r = m; break; }
                }
        }
    }
    else
        r.status = Status::Offline;               // no network, timeout, 5xx, rate limit: asked again next time

    if (r.status != Status::Offline)
    {
        Library::LyricsCacheEntry e;
        e.status = r.status == Status::Found ? 1 : r.status == Status::Instrumental ? 2 : 3;
        e.synced = r.lrc;
        e.fetchedMs = juce::Time::currentTimeMillis();
        lib.putLyricsCache (cacheKey (q), e);
    }
    finish (r);
    return r;
}

} // namespace nx::lrclib
