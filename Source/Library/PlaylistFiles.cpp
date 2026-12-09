// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "PlaylistFiles.h"
#include "../Audio/CueSheet.h"
#include "../Audio/AudioDecoder.h"
#include "../Core/Text.h"
#include <map>

namespace nx::playlistfile
{

bool read (const juce::File& file, std::vector<Entry>& out, juce::String& error)
{
    juce::MemoryBlock mb;
    if (file.getSize() > 8 * 1024 * 1024 || ! file.loadFileAsData (mb)) { error = "playlist illisible"_t; return false; }
    // .m3u8 is UTF-8 by definition; an old .m3u is UTF-8 when it is valid UTF-8, else Windows-1252
    const auto text = cue::decodeText (mb.getData(), mb.getSize());
    const auto lines = juce::StringArray::fromLines (text);
    out.clear();
    if (file.hasFileExtension ("pls") || text.trimStart().startsWithIgnoreCase ("[playlist]"))
    {
        std::map<int, Entry> byIndex;
        for (auto l : lines)
        {
            l = l.trim();
            const auto key = l.upToFirstOccurrenceOf ("=", false, false).trim();
            const auto value = l.fromFirstOccurrenceOf ("=", false, false).trim();
            auto number = [&] (const char* prefix) { return key.startsWithIgnoreCase (prefix) ? key.substring ((int) strlen (prefix)).getIntValue() : 0; };
            if (const int n = number ("File"); n > 0) byIndex[n].location = value;
            else if (const int n2 = number ("Title"); n2 > 0) byIndex[n2].title = value;
            else if (const int n3 = number ("Length"); n3 > 0) byIndex[n3].seconds = value.getDoubleValue();
        }
        for (auto& [n, e] : byIndex) if (e.location.isNotEmpty()) out.push_back (e);
    }
    else
    {
        Entry pending;
        for (auto l : lines)
        {
            l = l.trim();
            if (l.isEmpty()) continue;
            if (l.startsWithIgnoreCase ("#EXTINF:"))
            {
                const auto info = l.substring (8);
                pending.seconds = info.upToFirstOccurrenceOf (",", false, false).getDoubleValue();
                pending.title = info.fromFirstOccurrenceOf (",", false, false).trim();
                continue;
            }
            if (l.startsWithChar ('#')) continue;               // #EXTM3U and the other extensions
            pending.location = l;
            out.push_back (pending);
            pending = {};
        }
    }
    if (out.empty()) { error = "aucune entrée dans la playlist"_t; return false; }
    return true;
}

juce::File resolve (const Entry& e, const juce::File& base)
{
    auto loc = e.location.trim();
    if (loc.startsWithIgnoreCase ("file:")) return juce::URL (loc).getLocalFile();
    if (loc.containsIgnoreCase ("://")) return {};
    loc = loc.replaceCharacter ('\\', '/');
   #if JUCE_WINDOWS
    loc = loc.replaceCharacter ('/', '\\');
   #endif
    if (juce::File::isAbsolutePath (loc)) return juce::File (loc);
    return base.getChildFile (loc);
}

bool write (const juce::File& target, const std::vector<Entry>& entries, Format format)
{
    juce::String s;
    const juce::String nl = "\r\n";                     // what every player and Windows' own tools read
    if (format == Format::M3U8)
    {
        s << "#EXTM3U" << nl;
        for (auto& e : entries)
        {
            s << "#EXTINF:" << (e.seconds >= 0.0 ? juce::String (juce::roundToInt (e.seconds)) : juce::String ("-1")) << "," << e.title << nl;
            s << e.location << nl;
        }
    }
    else
    {
        s << "[playlist]" << nl;
        int n = 0;
        for (auto& e : entries)
        {
            ++n;
            s << "File" << n << "=" << e.location << nl << "Title" << n << "=" << e.title << nl
              << "Length" << n << "=" << (e.seconds >= 0.0 ? juce::roundToInt (e.seconds) : -1) << nl;
        }
        s << "NumberOfEntries=" << n << nl << "Version=2" << nl;
    }
    return target.replaceWithText (s, false, false, nullptr);     // UTF-8, no BOM
}

ImportReport importInto (Library& library, const juce::File& file, juce::String& error)
{
    ImportReport r;
    std::vector<Entry> entries;
    if (! read (file, entries, error)) return r;
    std::vector<juce::int64> ids;
    for (auto& e : entries)
    {
        const auto f = resolve (e, file.getParentDirectory());
        std::optional<TrackInfo> t;
        if (f != juce::File())
        {
            t = library.findTrack ("local", f.getFullPathName());
            if (! t && f.existsAsFile() && supportedAudioExtensions().contains (f.getFileExtension().fromFirstOccurrenceOf (".", false, false).toLowerCase()))
            {
                TrackInfo fresh;                          // a file not indexed yet: added to the library
                if (readLocalTrack (f, library, fresh)) { fresh.id = library.upsert (fresh); t = fresh; }
            }
        }
        if (t && t->id > 0) { ids.push_back (t->id); ++r.found; }
        else r.missing.add (e.location);
    }
    if (ids.empty()) { error = "aucune piste de la playlist trouvée"_t; return r; }
    r.playlistId = library.createPlaylist (file.getFileNameWithoutExtension(), "local");
    library.setPlaylistTracks (r.playlistId, ids);
    return r;
}

bool exportFrom (Library& library, juce::int64 playlistId, const juce::File& target, Format format, bool relativePaths, int& skipped)
{
    skipped = 0;
    std::vector<Entry> entries;
    const auto base = target.getParentDirectory();
    for (auto& t : library.getPlaylistTracks (playlistId))
    {
        // only real files: a cue sheet track or a stream has no path a player could open
        if (t.source != "local" || cue::isVirtualUri (t.uri) || t.uri.contains ("#") || ! juce::File::isAbsolutePath (t.uri)) { ++skipped; continue; }
        const juce::File f (t.uri);
        Entry e;
        e.location = relativePaths ? f.getRelativePathFrom (base) : f.getFullPathName();
        e.title = t.artist.isNotEmpty() ? t.artist + " - " + t.title : t.title;
        e.seconds = t.duration;
        entries.push_back (e);
    }
    return write (target, entries, format);
}

} // namespace nx::playlistfile
