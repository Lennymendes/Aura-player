// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "FirLibrary.h"
#include "../Core/Text.h"

namespace nx
{

namespace
{
    constexpr const char* metaName = "meta.json";
    const juce::int64 cacheMagic = 0x3152494641525541LL;    // "AURAFIR1"

    /** A file a .cfg names: relative to the .cfg, or (Windows paths, other folders) its bare name next to it. */
    juce::File cfgReference (const juce::File& cfg, const juce::String& name)
    {
        const auto n = name.unquoted().replaceCharacter ('\\', '/');
        const auto rel = juce::File::isAbsolutePath (n) ? juce::File() : cfg.getParentDirectory().getChildFile (n);
        if (rel.existsAsFile()) return rel;
        return cfg.getParentDirectory().getChildFile (n.fromLastOccurrenceOf ("/", false, false));
    }
}

FirLibrary::FirLibrary (juce::File r) : root (std::move (r)) {}

juce::File FirLibrary::sourceOf (const juce::String& id) const
{
    const auto meta = juce::JSON::parse (dirOf (id).getChildFile (metaName));
    return dirOf (id).getChildFile (meta.getProperty ("file", {}).toString());
}

FirLibrary::Entry FirLibrary::read (const juce::File& dir) const
{
    const auto m = juce::JSON::parse (dir.getChildFile (metaName));
    Entry e;
    e.id = dir.getFileName();
    e.name = m.getProperty ("name", e.id).toString();
    e.source = m.getProperty ("source", {}).toString();
    e.byOutputOrder = (bool) m.getProperty ("byOutputOrder", false);
    e.fourChannelWav = (bool) m.getProperty ("fourChannelWav", false);
    e.topology = m.getProperty ("topology", {}).toString();
    e.taps = (int) m.getProperty ("taps", 0);
    if (auto* r = m.getProperty ("rates", {}).getArray()) for (auto& v : *r) e.rates.add ((double) v);
    const auto file = m.getProperty ("file", {}).toString();
    e.missing = file.isEmpty() || ! dir.getChildFile (file).existsAsFile();
    return e;
}

void FirLibrary::writeMeta (const juce::File& dir, const Entry& e) const
{
    auto* o = new juce::DynamicObject();
    const auto old = juce::JSON::parse (dir.getChildFile (metaName));
    o->setProperty ("file", old.getProperty ("file", {}));
    o->setProperty ("name", e.name);
    o->setProperty ("source", e.source);
    o->setProperty ("byOutputOrder", e.byOutputOrder);
    o->setProperty ("fourChannelWav", e.fourChannelWav);
    o->setProperty ("topology", e.topology);
    o->setProperty ("taps", e.taps);
    juce::Array<juce::var> rates;
    for (double r : e.rates) rates.add (r);
    o->setProperty ("rates", rates);
    dir.getChildFile (metaName).replaceWithText (juce::JSON::toString (juce::var (o)));
}

std::vector<FirLibrary::Entry> FirLibrary::list() const
{
    const juce::ScopedLock l (lock);
    std::vector<Entry> out;
    for (auto& d : root.findChildFiles (juce::File::findDirectories, false))
        if (d.getChildFile (metaName).existsAsFile()) out.push_back (read (d));
    std::sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });
    return out;
}

bool FirLibrary::find (const juce::String& id, Entry& out) const
{
    const juce::ScopedLock l (lock);
    if (id.isEmpty() || ! dirOf (id).getChildFile (metaName).existsAsFile()) return false;
    out = read (dirOf (id));
    return true;
}

bool FirLibrary::import (const juce::File& file, Entry& out, juce::String& error)
{
    if (! file.existsAsFile()) { error = "fichier introuvable"_t; return false; }
    // what to copy: the file, and for a .cfg the .wav it names
    juce::Array<juce::File> files { file };
    if (file.hasFileExtension ("cfg"))
        for (auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
            if (const auto s = line.upToFirstOccurrenceOf ("#", false, false).trim(); s.endsWithIgnoreCase (".wav"))
                files.addIfNotAlreadyThere (cfgReference (file, s));
    juce::int64 bytes = 0;
    for (auto& f : files) bytes += f.getSize();
    if (bytes > maxImportBytes) { error = "filtre trop volumineux (200 Mo au maximum)"_t; return false; }

    fir::Filter filter;
    if (! fir::load (file, false, filter, error)) return false;

    const juce::ScopedLock l (lock);
    const auto id = juce::Uuid().toString().substring (0, 12);
    const auto dir = dirOf (id);
    if (! dir.createDirectory()) { error = "impossible de créer le dossier des filtres"_t; return false; }
    for (auto& f : files)
        if (! f.copyFileTo (dir.getChildFile (f.getFileName())))
        {
            dir.deleteRecursively();
            error = "copie impossible : "_t + f.getFileName();
            return false;
        }
    auto* o = new juce::DynamicObject();
    o->setProperty ("file", file.getFileName());
    dir.getChildFile (metaName).replaceWithText (juce::JSON::toString (juce::var (o)));
    Entry e;
    e.id = id;
    e.name = file.getFileNameWithoutExtension();
    e.source = file.getFileName();
    e.fourChannelWav = filter.fourChannelWav;
    e.topology = fir::topologyName (filter);
    e.taps = (int) filter.variants[0].paths[0].ir.size();
    for (auto& p : filter.variants[0].paths) e.taps = std::max (e.taps, (int) p.ir.size());
    for (auto& v : filter.variants) e.rates.add (v.rate);
    writeMeta (dir, e);
    out = read (dir);
    return true;
}

bool FirLibrary::rename (const juce::String& id, const juce::String& name)
{
    const juce::ScopedLock l (lock);
    Entry e;
    if (name.trim().isEmpty() || ! dirOf (id).getChildFile (metaName).existsAsFile()) return false;
    e = read (dirOf (id));
    e.name = name.trim().substring (0, 120);
    writeMeta (dirOf (id), e);
    return true;
}

bool FirLibrary::setOutputOrder (const juce::String& id, bool byOutput)
{
    const juce::ScopedLock l (lock);
    if (! dirOf (id).getChildFile (metaName).existsAsFile()) return false;
    auto e = read (dirOf (id));
    e.byOutputOrder = byOutput;
    writeMeta (dirOf (id), e);
    dirOf (id).getChildFile ("cache").deleteRecursively();     // prepared with the other order
    return true;
}

bool FirLibrary::remove (const juce::String& id)
{
    const juce::ScopedLock l (lock);
    if (id.isEmpty() || ! dirOf (id).getChildFile (metaName).existsAsFile()) return false;
    return dirOf (id).deleteRecursively();
}

bool FirLibrary::load (const juce::String& id, fir::Filter& out, juce::String& error) const
{
    Entry e;
    if (! find (id, e)) { error = "filtre inconnu"_t; return false; }
    if (e.missing) { error = "fichier du filtre manquant : "_t + e.source; return false; }
    // its .cfg names files by any path: they were copied next to it under their own names
    return fir::load (sourceOf (id), e.byOutputOrder, out, error);
}

fir::Prepared FirLibrary::prepare (const juce::String& id, double rate, int channels, bool* fromCache)
{
    if (fromCache != nullptr) *fromCache = false;
    const auto cache = cacheFile (id, rate, channels);
    {
        const juce::ScopedLock l (lock);
        if (juce::FileInputStream in (cache); in.openedOk() && in.readInt64() == cacheMagic)
        {
            fir::Prepared p;
            p.rate = in.readDouble();
            p.sourceRate = in.readDouble();
            p.peakDb = in.readDouble();
            p.resampled = true;
            const int n = in.readInt();
            bool ok = n > 0 && n <= 64 && p.rate == rate;
            for (int i = 0; ok && i < n; ++i)
            {
                dsp::FirPath q;
                q.in = in.readInt();
                q.out = in.readInt();
                const int len = in.readInt();
                ok = len > 0 && len <= fir::maxTaps && q.in >= 0 && q.out >= 0 && q.in < channels && q.out < channels;
                if (! ok) break;
                q.ir.resize ((size_t) len);
                ok = in.read (q.ir.data(), len * (int) sizeof (double)) == len * (int) sizeof (double);
                p.taps = std::max (p.taps, len);
                p.paths.push_back (std::move (q));
            }
            if (ok)
            {
                cache.setLastModificationTime (juce::Time::getCurrentTime());     // recently used: kept longest
                if (fromCache != nullptr) *fromCache = true;
                return p;
            }
        }
    }
    fir::Filter f;
    fir::Prepared p;
    if (! load (id, f, p.error)) return p;
    p = fir::prepare (f, rate, channels);
    if (p.ok() && p.resampled)
    {
        const juce::ScopedLock l (lock);
        cache.getParentDirectory().createDirectory();
        cache.deleteFile();
        juce::FileOutputStream out (cache);
        if (out.openedOk())
        {
            out.writeInt64 (cacheMagic);
            out.writeDouble (p.rate);
            out.writeDouble (p.sourceRate);
            out.writeDouble (p.peakDb);
            out.writeInt ((int) p.paths.size());
            for (auto& q : p.paths)
            {
                out.writeInt (q.in);
                out.writeInt (q.out);
                out.writeInt ((int) q.ir.size());
                out.write (q.ir.data(), q.ir.size() * sizeof (double));
            }
            out.flush();
        }
        trimCache (cache);
    }
    return p;
}

bool FirLibrary::quick (const juce::String& id, double rate, int channels) const
{
    Entry e;
    return find (id, e) && ! e.missing && (e.rates.contains (rate) || cacheFile (id, rate, channels).existsAsFile());
}

void FirLibrary::trimCache (const juce::File& keep)
{
    // oldest first; the one just written is never the one to go (file times are whole seconds on some systems: ties)
    auto files = root.findChildFiles (juce::File::findFiles, true, "*.fir");
    files.removeFirstMatchingValue (keep);
    juce::int64 total = keep.getSize();
    for (auto& f : files) total += f.getSize();
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() < b.getLastModificationTime(); });
    for (auto& f : files)
    {
        if (total <= maxCacheBytes) break;
        total -= f.getSize();
        f.deleteFile();
    }
}

} // namespace nx
