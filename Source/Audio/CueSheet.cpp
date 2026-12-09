// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "CueSheet.h"
#include "../Library/TagReader.h"
#include "../Core/Text.h"

namespace nx::cue
{

juce::String decodeText (const void* data, size_t size)
{
    const auto* p = static_cast<const uint8_t*> (data);
    if (size >= 2 && ((p[0] == 0xff && p[1] == 0xfe) || (p[0] == 0xfe && p[1] == 0xff)))
        return juce::String::createStringFromData (data, (int) size);           // UTF-16 with its BOM
    if (size >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf) { p += 3; size -= 3; }
    if (juce::CharPointer_UTF8::isValidString ((const char*) p, (int) size))
        return juce::String::fromUTF8 ((const char*) p, (int) size);
    // Windows-1252 (Latin-1 plus the 0x80-0x9f printable range EAC and old rippers write)
    static const juce::juce_wchar cp1252[32] = { 0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
                                                 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178 };
    juce::String s;
    s.preallocateBytes (size * 2);
    for (size_t i = 0; i < size; ++i)
        s += juce::String::charToString (p[i] >= 0x80 && p[i] < 0xa0 ? cp1252[p[i] - 0x80] : (juce::juce_wchar) p[i]);
    return s;
}

namespace
{
    /** "mm:ss:ff" -> CD frames, -1 if not a time. */
    juce::int64 msf (const juce::String& s)
    {
        const auto parts = juce::StringArray::fromTokens (s, ":", {});
        if (parts.size() != 3) return -1;
        for (auto& p : parts) if (p.isEmpty() || ! p.containsOnly ("0123456789")) return -1;
        return ((juce::int64) parts[0].getIntValue() * 60 + parts[1].getIntValue()) * 75 + parts[2].getIntValue();
    }

    /** Words of a line, a "quoted string" being one. */
    juce::StringArray words (const juce::String& line)
    {
        juce::StringArray w;
        juce::String cur;
        bool quoted = false, any = false;
        for (auto c : line)
        {
            if (c == '"') { quoted = ! quoted; any = true; continue; }
            if (! quoted && (c == ' ' || c == '\t')) { if (any || cur.isNotEmpty()) w.add (cur); cur.clear(); any = false; continue; }
            cur += juce::String::charToString (c);
        }
        if (any || cur.isNotEmpty()) w.add (cur);
        return w;
    }

    juce::File findAudio (const juce::File& dir, const juce::String& name)
    {
        const auto wanted = dir.getChildFile (name.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        if (wanted.existsAsFile()) return wanted;
        // another case, or the image converted since (the sheet says .wav, the file is .flac)
        const auto stem = wanted.getFileNameWithoutExtension();
        for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFiles))
        {
            const auto f = e.getFile();
            if (f.getFileName().equalsIgnoreCase (wanted.getFileName())) return f;
            if (f.getFileNameWithoutExtension().equalsIgnoreCase (stem)
                && juce::StringArray { ".flac", ".wv", ".wav", ".aif", ".aiff", ".ape" }.contains (f.getFileExtension().toLowerCase())) return f;
        }
        return {};
    }
}

bool parse (const juce::String& text, const juce::File& baseDir, Sheet& out, juce::String& error, const juce::File& embeddedIn)
{
    out = {};
    juce::File current = embeddedIn;
    bool fileMissing = false;
    for (auto raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();
        if (line.isEmpty()) continue;
        const auto w = words (line);
        const auto cmd = w[0].toUpperCase();
        Track* t = out.tracks.empty() ? nullptr : &out.tracks.back();
        if (cmd == "REM" && w.size() >= 3)
        {
            const auto key = w[1].toUpperCase();
            const auto value = line.fromFirstOccurrenceOf (w[1], false, false).trim().unquoted();
            if (key == "DATE") out.date = value;
            else if (key == "GENRE") out.genre = value;
            else if (key == "DISCID") out.discId = value;
        }
        else if (cmd == "CATALOG") out.catalog = w[1];
        else if (cmd == "FILE")
        {
            if (embeddedIn != juce::File()) continue;
            current = findAudio (baseDir, w[1]);
            if (current == juce::File()) { fileMissing = true; error = "fichier audio introuvable : "_t + w[1]; }
        }
        else if (cmd == "TRACK")
        {
            if (! w[2].equalsIgnoreCase ("AUDIO")) { out.tracks.push_back ({}); out.tracks.back().number = -1; continue; }   // data track
            Track nt;
            nt.number = w[1].getIntValue();
            nt.file = current;
            out.tracks.push_back (nt);
        }
        else if (cmd == "TITLE")      { if (t != nullptr) t->title = w[1]; else out.title = w[1]; }
        else if (cmd == "PERFORMER")  { if (t != nullptr) t->performer = w[1]; else out.performer = w[1]; }
        else if (cmd == "SONGWRITER") { if (t != nullptr) t->songwriter = w[1]; }
        else if (cmd == "ISRC")       { if (t != nullptr) t->isrc = w[1]; }
        else if (cmd == "INDEX" && t != nullptr)
        {
            const auto at = msf (w[2]);
            if (at < 0) continue;
            if (w[1].getIntValue() == 0) t->index00 = at;
            else if (w[1].getIntValue() == 1) t->index01 = at;
        }
    }
    // data tracks and tracks without INDEX 01 out
    out.tracks.erase (std::remove_if (out.tracks.begin(), out.tracks.end(), [] (const Track& x) { return x.number < 1 || x.index01 < 0 || x.file == juce::File(); }),
                      out.tracks.end());
    if (fileMissing) return false;
    if (out.tracks.empty()) { if (error.isEmpty()) error = "aucune piste audio"_t; return false; }
    return true;
}

bool readSheet (const juce::File& cueFile, Sheet& out, juce::String& error)
{
    juce::MemoryBlock mb;
    if (cueFile.getSize() > 1024 * 1024 || ! cueFile.loadFileAsData (mb)) { error = "feuille illisible"_t; return false; }
    return parse (decodeText (mb.getData(), mb.getSize()), cueFile.getParentDirectory(), out, error);
}

bool parseFlacBlock (const uint8_t* p, size_t n, const juce::File& audio, Sheet& out)
{
    // catalog (128), lead-in (8), CD flag + reserved (1 + 258), track count (1), then the tracks
    out = {};
    out.inSamples = true;
    if (n < 396) return false;
    out.catalog = juce::String::fromUTF8 ((const char*) p, (int) strnlen ((const char*) p, 128));
    size_t pos = 395;
    const int count = p[pos++];
    for (int i = 0; i < count && pos + 36 <= n; ++i)
    {
        const auto offset = (juce::int64) bytes::be64 (p + pos);
        const int number = p[pos + 8];
        const bool audioTrack = (p[pos + 21] & 0x80) == 0;
        const int indices = p[pos + 35];
        pos += 36;
        Track t;
        t.number = number;
        t.file = audio;
        for (int k = 0; k < indices && pos + 12 <= n; ++k, pos += 12)
        {
            const auto at = offset + (juce::int64) bytes::be64 (p + pos);
            if (p[pos + 8] == 0) t.index00 = at;
            else if (p[pos + 8] == 1) t.index01 = at;
        }
        if (number >= 1 && number <= 99 && audioTrack && t.index01 >= 0) out.tracks.push_back (t);   // 170 / 255: lead-out
    }
    return ! out.tracks.empty();
}

bool readEmbedded (const juce::File& audio, Sheet& out)
{
    TagData tags;
    if (! readTags (audio, tags)) return false;
    juce::String err;
    // the text tag carries the titles and performers: it wins over the native block (positions only)
    if (const auto text = tags.get ("cuesheet"); text.isNotEmpty() && parse (text, audio.getParentDirectory(), out, err, audio) && out.tracks.size() > 1)
        return true;
    return tags.flacCueSheet.getSize() > 0 && parseFlacBlock ((const uint8_t*) tags.flacCueSheet.getData(), tags.flacCueSheet.getSize(), audio, out)
           && out.tracks.size() > 1;
}

Location locate (const Sheet& s, size_t i)
{
    Location l;
    const auto& t = s.tracks[i];
    l.audio = t.file;
    l.inSamples = s.inSamples;
    l.number = t.number;
    const bool firstInFile = i == 0 || s.tracks[i - 1].file != t.file;
    // the first track of a later file takes that file from its start (its pregap with it); track 1 starts at INDEX 01
    l.start = firstInFile && i > 0 ? 0 : t.index01;
    if (i + 1 < s.tracks.size() && s.tracks[i + 1].file == t.file) l.end = s.tracks[i + 1].index01;   // INDEX 00 of the next one: ours
    return l;
}

juce::String externalUri (const juce::File& cueFile, int track) { return cueFile.getFullPathName() + "#track=" + juce::String (track); }
juce::String embeddedUri (const juce::File& audio, int track)   { return audio.getFullPathName() + "#cuetrack=" + juce::String (track); }

bool isVirtualUri (const juce::String& uri)
{
    return uri.containsIgnoreCase (".cue#track=") || uri.contains ("#cuetrack=");
}

bool resolve (const juce::String& uri, Location& out, juce::String& error)
{
    Sheet sheet;
    int number = 0;
    if (uri.contains ("#cuetrack="))
    {
        const juce::File audio (uri.upToLastOccurrenceOf ("#cuetrack=", false, false));
        number = uri.fromLastOccurrenceOf ("#cuetrack=", false, false).getIntValue();
        if (! readEmbedded (audio, sheet)) { error = "feuille CUE introuvable dans "_t + audio.getFileName(); return false; }
    }
    else if (uri.containsIgnoreCase (".cue#track="))
    {
        const juce::File cueFile (uri.upToLastOccurrenceOf ("#track=", false, false));
        number = uri.fromLastOccurrenceOf ("#track=", false, false).getIntValue();
        if (! readSheet (cueFile, sheet, error)) return false;
    }
    else return false;
    for (size_t i = 0; i < sheet.tracks.size(); ++i)
        if (sheet.tracks[i].number == number) { out = locate (sheet, i); return true; }
    error = "piste absente de la feuille CUE"_t;
    return false;
}

namespace
{
    class RangeDecoder final : public AudioDecoder
    {
    public:
        RangeDecoder (std::unique_ptr<AudioDecoder> d, juce::int64 s, juce::int64 e) : whole (std::move (d)), start (s), end (e) {}
        StreamFormat getFormat() const override { return whole->getFormat(); }
        juce::int64 getLength() const override { return end - start; }
        juce::int64 getPosition() const override { return position; }
        bool seek (juce::int64 pos) override
        {
            pos = juce::jlimit ((juce::int64) 0, end - start, pos);
            if (! whole->seek (start + pos)) return false;
            position = pos;
            return true;
        }
        int readInt (int32_t* out, int n) override     { return advance (whole->readInt (out, room (n))); }
        int readDouble (double* out, int n) override   { return advance (whole->readDouble (out, room (n))); }
        int readDsd (uint8_t* out, int n) override     { return advance (whole->readDsd (out, room (n))); }

    private:
        int room (int n) const { return (int) juce::jmin ((juce::int64) n, end - start - position); }
        int advance (int got) { position += juce::jmax (0, got); return got; }

        std::unique_ptr<AudioDecoder> whole;
        juce::int64 start, end, position = 0;
    };
}

std::unique_ptr<AudioDecoder> wrap (std::unique_ptr<AudioDecoder> whole, const Location& l, juce::String& error)
{
    if (whole == nullptr) return {};
    const auto f = whole->getFormat();
    // CD frames -> samples (PCM) or DSD bytes per channel: 44,1 kHz = 588 a frame, DSD64 = 4704 bytes
    const auto unitRate = (juce::int64) std::llround (f.isDsd() ? f.sampleRate / 8.0 : f.sampleRate);
    auto toUnits = [&] (juce::int64 v) { return l.inSamples ? (f.isDsd() ? v / 8 : v) : v * unitRate / 75; };
    const auto start = toUnits (l.start);
    const auto end = l.end < 0 ? whole->getLength() : juce::jmin (whole->getLength(), toUnits (l.end));
    if (start < 0 || start >= end) { error = "piste CUE hors du fichier audio"_t; return {}; }
    if (! whole->seek (start)) { error = "recherche impossible dans le fichier de la feuille CUE"_t; return {}; }
    auto r = std::make_unique<RangeDecoder> (std::move (whole), start, end);
    return r;
}

} // namespace nx::cue
