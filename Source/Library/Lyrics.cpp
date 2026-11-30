// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "Lyrics.h"
#include "Library.h"
#include "TagReader.h"
#include <algorithm>

namespace nx
{

int Lyrics::indexAt (double t) const noexcept
{
    if (! synced || lines.empty()) return -1;
    auto it = std::upper_bound (lines.begin(), lines.end(), t, [] (double v, const LyricLine& l) { return v < l.time; });
    return (int) (it - lines.begin()) - 1;
}

namespace
{
    /** "mm:ss.xx" / "mm:ss:xx" / "mm:ss" -> seconds, or -1. */
    double parseTimeTag (const juce::String& tag)
    {
        const auto mm = tag.upToFirstOccurrenceOf (":", false, false);
        auto rest = tag.fromFirstOccurrenceOf (":", false, false);
        if (mm.isEmpty() || ! mm.containsOnly ("0123456789") || rest.isEmpty()) return -1.0;
        rest = rest.replaceCharacter (':', '.');
        if (! rest.containsOnly ("0123456789.")) return -1.0;
        return mm.getIntValue() * 60.0 + rest.getDoubleValue();
    }

    juce::String stripWordTags (const juce::String& s)
    {
        juce::String out;
        int i = 0;
        while (i < s.length())
        {
            if (s[i] == '<')
            {
                const int close = s.indexOfChar (i, '>');
                if (close > i && parseTimeTag (s.substring (i + 1, close)) >= 0.0) { i = close + 1; continue; }
            }
            out << s[i];
            ++i;
        }
        return out.trim();
    }

    /** "v1:", "v2:" ... at the start of a line: the singer of a duet (Apple Music lyrics turned into LRC). */
    juce::String stripVoiceTag (const juce::String& s)
    {
        if (s.length() < 3 || (s[0] != 'v' && s[0] != 'V')) return s;
        int i = 1;
        while (i < s.length() && juce::CharacterFunctions::isDigit (s[i])) ++i;
        return i > 1 && i < s.length() && s[i] == ':' ? s.substring (i + 1).trimStart() : s;
    }
}

Lyrics parseLrc (const juce::String& text)
{
    Lyrics l;
    double offset = 0.0;
    juce::StringArray plainLines;

    for (auto line : juce::StringArray::fromLines (text))
    {
        line = line.trim();
        std::vector<double> times;
        while (line.startsWithChar ('['))
        {
            const int close = line.indexOfChar (']');
            if (close < 0) break;
            const auto tag = line.substring (1, close);
            const double t = parseTimeTag (tag);
            if (t >= 0.0) times.push_back (t);
            else if (tag.startsWithIgnoreCase ("offset:")) offset = tag.fromFirstOccurrenceOf (":", false, false).trim().getDoubleValue() / 1000.0;
            else if (times.empty()) { line = {}; break; }   // [ar:], [ti:]... metadata line
            line = line.substring (close + 1).trimStart();
        }
        const auto words = stripVoiceTag (stripWordTags (line));
        if (times.empty()) { if (words.isNotEmpty()) plainLines.add (words); continue; }
        for (auto t : times) l.lines.push_back ({ juce::jmax (0.0, t - offset), words });
    }

    std::stable_sort (l.lines.begin(), l.lines.end(), [] (const LyricLine& a, const LyricLine& b) { return a.time < b.time; });
    l.synced = ! l.lines.empty();
    l.plain = l.synced ? juce::String() : plainLines.joinIntoString ("\n");
    return l;
}

juce::String formatLrcTime (double seconds)
{
    const auto cs = juce::roundToInt (juce::jmax (0.0, seconds) * 100.0);     // hundredths, the LRC precision
    return "[" + juce::String (cs / 6000).paddedLeft ('0', 2) + ":" + juce::String ((cs / 100) % 60).paddedLeft ('0', 2)
         + "." + juce::String (cs % 100).paddedLeft ('0', 2) + "]";
}

juce::String toLrc (const Lyrics& l)
{
    if (! l.synced) return l.plain;
    juce::StringArray out;
    for (auto& line : l.lines) out.add (formatLrcTime (line.time) + line.text);
    return out.joinIntoString ("\n");
}

juce::String shiftLrc (const juce::String& lrc, double seconds)
{
    juce::String out;
    int i = 0;
    while (i < lrc.length())
    {
        const auto ch = lrc[i];
        if (ch == '[' || ch == '<')
        {
            const int close = lrc.indexOfChar (i, ch == '[' ? ']' : '>');
            const double t = close > i ? parseTimeTag (lrc.substring (i + 1, close)) : -1.0;
            if (t >= 0.0)
            {
                const auto tag = formatLrcTime (t + seconds);
                out << (ch == '[' ? tag : "<" + tag.substring (1, tag.length() - 1) + ">");
                i = close + 1;
                continue;
            }
        }
        out << ch;
        ++i;
    }
    return out;
}

double lrcLineTime (const juce::String& line)
{
    const auto s = line.trimStart();
    if (! s.startsWithChar ('[')) return -1.0;
    const int close = s.indexOfChar (']');
    return close > 0 ? parseTimeTag (s.substring (1, close)) : -1.0;
}

juce::String stampLrcLine (const juce::String& line, double seconds)
{
    auto words = line.trimStart();
    while (words.startsWithChar ('['))
    {
        const int close = words.indexOfChar (']');
        if (close < 0 || parseTimeTag (words.substring (1, close)) < 0.0) break;     // [ar:...] is not a time: kept
        words = words.substring (close + 1);
    }
    return formatLrcTime (seconds) + words.trimStart();
}

juce::File lyricsFileFor (const TrackInfo& track)
{
    if (track.lyricsPath.endsWithIgnoreCase (".lrc")) return juce::File (track.lyricsPath);
    if (track.source != "local" || ! juce::File::isAbsolutePath (track.externalId)) return {};
    const juce::File audio (track.externalId);
    return audio.existsAsFile() ? audio.withFileExtension ("lrc") : juce::File();
}

juce::String editableLyrics (const TrackInfo& track)
{
    const auto f = lyricsFileFor (track);
    if (f.existsAsFile()) return f.loadFileAsString();
    return toLrc (loadLocalLyrics (track));
}

bool saveLyrics (const TrackInfo& track, const juce::String& lrc, juce::String& error)
{
    const auto f = lyricsFileFor (track);
    if (f == juce::File())
    {
        error = "Paroles modifiables pour les fichiers locaux seulement"_t;
        return false;
    }
    if (f.hasFileExtension ("lrc") && f.replaceWithText (lrc.trimEnd() + "\n", false, false, "\n")) return true;
    error = "Impossible d'écrire "_t + f.getFullPathName();
    return false;
}

Lyrics loadLocalLyrics (const TrackInfo& track)
{
    // Local sources only (no network): sidecar .lrc / .txt next to the file, then the embedded lyrics tags.
    auto fromFile = [] (const juce::File& f)
    {
        auto l = parseLrc (f.loadFileAsString());
        l.source = f.hasFileExtension ("lrc") ? "Fichier .lrc"_t : "Fichier .txt"_t;
        return l;
    };
    if (const auto lrc = lyricsFileFor (track); lrc.existsAsFile())      // the editor's .lrc first (it may follow an older .txt)
        if (auto l = fromFile (lrc); ! l.isEmpty()) return l;
    if (track.lyricsPath.isNotEmpty())
        if (auto l = fromFile (juce::File (track.lyricsPath)); ! l.isEmpty()) return l;
    if (track.source != "local") return {};

    juce::File f (track.externalId);
    for (auto ext : { "lrc", "txt" })
        if (auto side = f.withFileExtension (ext); side.existsAsFile())
            if (auto l = fromFile (side); ! l.isEmpty()) return l;

    TagData tags;
    if (! readTags (f, tags)) return {};
    for (auto key : { "syncedlyrics", "lyrics" })            // ID3 SYLT first (synced), then USLT / Vorbis LYRICS / MP4 ©lyr
        if (tags.get (key).isNotEmpty())
        {
            auto l = parseLrc (tags.get (key));
            l.source = "Tags";
            return l;
        }
    return {};
}

} // namespace nx
