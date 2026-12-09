// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "LibraryScanner.h"
#include "../Audio/AudioDecoder.h"
#include "../Audio/SacdIso.h"
#include "../Audio/CueSheet.h"
#include <algorithm>
#include <set>

namespace nx
{

LibraryScanner::LibraryScanner (Library& l) : juce::Thread ("NX library"), library (l) {}

LibraryScanner::~LibraryScanner() { stopThread (5000); }

void LibraryScanner::start (int pollMs)
{
    pollInterval = juce::jmax (500, pollMs);
    startThread (juce::Thread::Priority::low);
}

void LibraryScanner::requestFullScan()
{
    fullScanRequested = true;
    notify();
}

namespace
{
    bool isAudioFile (const juce::File& f)
    {
        const auto ext = f.getFileExtension().fromFirstOccurrenceOf (".", false, false).toLowerCase();
        return supportedAudioExtensions().contains (ext) && ! f.getFileName().startsWithChar ('.');
    }
}

bool LibraryScanner::needsUpdate (const juce::File& f)
{
    auto existing = library.findTrack ("local", f.getFullPathName());
    if (! existing.has_value() && library.isHidden ("local", f.getFullPathName())) return false;   // hidden version: not re-read
    return ! existing.has_value()
        || existing->modified != f.getLastModificationTime().toMilliseconds()
        || existing->fileSize != f.getSize();
}

int LibraryScanner::scanDirectory (const juce::File& dir, bool recursive)
{
    int changed = 0;
    juce::StringArray present;
    std::vector<juce::File> toRead, isoToRead, cues;

    for (const auto& entry : juce::RangedDirectoryIterator (dir, recursive, "*", juce::File::findFiles))
    {
        if (threadShouldExit()) return changed;
        const auto f = entry.getFile();
        if (f.hasFileExtension ("cue")) { cues.push_back (f); continue; }
        if (! isAudioFile (f)) continue;
        if (f.hasFileExtension ("flac;wv"))
        {
            // a sheet embedded in the file: its tracks "<file>#cuetrack=<n>" instead of the file itself
            const auto existing = library.getLocalPathsWithPrefix (f.getFullPathName() + "#cuetrack=");
            const auto first = existing.isEmpty() ? std::nullopt : library.findTrack ("local", existing[0]);
            if (first && first->modified == f.getLastModificationTime().toMilliseconds() && first->fileSize == f.getSize())
            {
                present.addArray (existing);
                ++progress.seen;
                continue;
            }
        }
        if (f.hasFileExtension ("iso"))
        {
            // SACD image: its tracks are stored as "<file>.iso#area=<a>&track=<n>"
            const auto existing = library.getLocalPathsWithPrefix (f.getFullPathName() + "#");
            present.addArray (existing);
            ++progress.seen;
            const auto first = existing.isEmpty() ? std::nullopt : library.findTrack ("local", existing[0]);
            if (! first || first->modified != f.getLastModificationTime().toMilliseconds() || first->fileSize != f.getSize())
                isoToRead.push_back (f);
            continue;
        }
        present.add (f.getFullPathName());
        ++progress.seen;
        if (needsUpdate (f)) toRead.push_back (f);
    }

    // External cue sheets: the image(s) they name are not tracks of their own (no 60-minute duplicate)
    std::vector<juce::File> cuesToRead;
    for (auto& c : cues)
    {
        cue::Sheet sheet;
        juce::String err;
        if (! cue::readSheet (c, sheet, err)) continue;                 // a file it names is missing: ignored, the image stays
        juce::int64 newest = c.getLastModificationTime().toMilliseconds();
        for (auto& tr : sheet.tracks)
        {
            const auto path = tr.file.getFullPathName();
            present.removeString (path);
            for (int k = present.size(); --k >= 0;)                   // its embedded sheet's tracks too: this one wins
                if (present[k].startsWith (path + "#cuetrack=")) present.remove (k);
            toRead.erase (std::remove (toRead.begin(), toRead.end(), tr.file), toRead.end());
            newest = juce::jmax (newest, tr.file.getLastModificationTime().toMilliseconds());
        }
        const auto existing = library.getLocalPathsWithPrefix (c.getFullPathName() + "#track=");
        present.addArray (existing);
        ++progress.seen;
        const auto first = existing.isEmpty() ? std::nullopt : library.findTrack ("local", existing[0]);
        if (! first || first->modified != newest) cuesToRead.push_back (c);
    }
    for (auto& c : cuesToRead)
    {
        if (threadShouldExit()) break;
        const auto tracks = readCueTracks (c, false, library);
        SqliteDb::Transaction tx (library.getDb());
        juce::StringArray uris;
        for (auto t : tracks) { library.upsert (t); uris.add (t.uri); present.add (t.uri); }
        for (auto& old : library.getLocalPathsWithPrefix (c.getFullPathName() + "#track="))
            if (! uris.contains (old)) { library.remove ("local", old); ++progress.removed; }
        tx.commit();
        changed += (int) tracks.size();
        progress.updated += (int) tracks.size();
    }

    size_t i = 0;
    while (i < toRead.size() && ! threadShouldExit())
    {
        SqliteDb::Transaction tx (library.getDb());
        for (int n = 0; n < 100 && i < toRead.size(); ++n, ++i)
        {
            if (toRead[i].hasFileExtension ("flac;wv"))
            {
                const auto embedded = readCueTracks (toRead[i], true, library);
                if (! embedded.empty())
                {
                    library.remove ("local", toRead[i].getFullPathName());
                    present.removeString (toRead[i].getFullPathName());
                    for (auto t : embedded) { library.upsert (t); present.add (t.uri); }
                    changed += (int) embedded.size();
                    progress.updated += (int) embedded.size();
                    continue;
                }
            }
            TrackInfo t;
            if (readLocalTrack (toRead[i], library, t))
            {
                library.upsert (t);
                ++changed;
                ++progress.updated;
            }
        }
        tx.commit();
    }
    for (auto& iso : isoToRead)
    {
        if (threadShouldExit()) break;
        const auto tracks = readSacdIso (iso, library);   // not a SACD image (a data DVD...): nothing indexed
        SqliteDb::Transaction tx (library.getDb());
        juce::StringArray uris;
        for (auto t : tracks) { library.upsert (t); uris.add (t.uri); present.add (t.uri); }
        for (auto& old : library.getLocalPathsWithPrefix (iso.getFullPathName() + "#"))
            if (! uris.contains (old)) { library.remove ("local", old); ++progress.removed; }
        tx.commit();
        changed += (int) tracks.size();
        progress.updated += (int) tracks.size();
    }

    // Tracks of this directory (and below, when recursive) that disappeared.
    if (recursive)
    {
        const int removed = library.removeMissingUnder (dir.getFullPathName() + juce::File::getSeparatorString(), present);
        progress.removed += removed;
        changed += removed;
    }
    else
    {
        // only the direct children of this directory
        for (auto& path : library.getLocalPathsInDirectory (dir))
            if (! present.contains (path))
            {
                library.remove ("local", path);
                ++progress.removed;
                ++changed;
            }
    }
    return changed;
}

int LibraryScanner::scanFolderNow (const juce::File& folder)
{
    std::lock_guard<std::mutex> l (scanLock);
    progress.scanning = true;
    const int n = scanDirectory (folder, true);
    // Remember the directory times so the watcher only reacts to later changes.
    dirTimes[folder.getFullPathName()] = folder.getLastModificationTime().toMilliseconds();
    for (const auto& e : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findDirectories))
        dirTimes[e.getFile().getFullPathName()] = e.getFile().getLastModificationTime().toMilliseconds();
    const int covers = library.fillMissingArtwork();
    progress.scanning = false;
    if (n > 0 || covers > 0) library.notifyChanged();
    return n;
}

void LibraryScanner::pollFolder (const juce::File& root)
{
    if (! root.isDirectory()) return;
    std::vector<juce::File> dirs { root };
    for (const auto& e : juce::RangedDirectoryIterator (root, true, "*", juce::File::findDirectories))
        dirs.push_back (e.getFile());

    int changed = 0;
    std::set<juce::String> seen;
    for (auto& d : dirs)
    {
        if (threadShouldExit()) return;
        const auto key = d.getFullPathName();
        seen.insert (key);
        const auto t = d.getLastModificationTime().toMilliseconds();
        auto it = dirTimes.find (key);
        if (it == dirTimes.end() || it->second != t)
        {
            changed += scanDirectory (d, false);
            library.forgetCoverCheck (key);
            dirTimes[key] = t;
        }
    }
    // Directories that vanished (with all their files).
    for (auto it = dirTimes.begin(); it != dirTimes.end();)
    {
        if (it->first.startsWith (root.getFullPathName()) && seen.count (it->first) == 0)
        {
            changed += library.removeMissingUnder (it->first + juce::File::getSeparatorString(), {});
            it = dirTimes.erase (it);
        }
        else ++it;
    }
    changed += library.fillMissingArtwork();
    if (changed > 0) library.notifyChanged();
}

void LibraryScanner::pollNow()
{
    std::lock_guard<std::mutex> l (scanLock);
    for (auto& path : library.getFolders()) pollFolder (juce::File (path));
}

void LibraryScanner::run()
{
    while (! threadShouldExit())
    {
        const auto now = juce::Time::currentTimeMillis();
        if (fullScanRequested.exchange (false) || now - lastFullScan > 10 * 60 * 1000)
        {
            lastFullScan = now;
            for (auto& path : library.getFolders())
                if (! threadShouldExit()) scanFolderNow (juce::File (path));
        }
        else
        {
            pollNow();
        }
        wait (pollInterval);
    }
}

} // namespace nx
