// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "GoogleDriveProvider.h"
#include "../Audio/AudioDecoder.h"
#include "../Library/Library.h"
#include "../Library/TagReader.h"
#include "../Core/Text.h"
#include "../Core/AudioLog.h"
#include <algorithm>
#include <thread>

namespace nx
{

namespace
{
    constexpr const char* service = "gdrive";
    constexpr const char* fileFields = "id,name,mimeType,size,md5Checksum,modifiedTime,parents,trashed,driveId";

    juce::String quoted (const juce::String& id) { return "'" + id.replace ("\\", "\\\\").replace ("'", "\\'") + "'"; }

    bool isRateLimit (const HttpResponse& r)
    {
        if (r.status == 429 || r.status == 0 || r.status >= 500) return true;
        if (r.status != 403) return false;
        const auto reason = r.json().getProperty ("error", {}).getProperty ("errors", {})[0].getProperty ("reason", {}).toString();
        return reason == "rateLimitExceeded" || reason == "userRateLimitExceeded";
    }
}

DriveItem DriveItem::fromJson (const juce::var& v)
{
    DriveItem d;
    d.id = v.getProperty ("id", {}).toString();
    d.name = v.getProperty ("name", {}).toString();
    d.mimeType = v.getProperty ("mimeType", {}).toString();
    d.md5 = v.getProperty ("md5Checksum", {}).toString();
    d.driveId = v.getProperty ("driveId", {}).toString();
    d.size = v.getProperty ("size", {}).toString().getLargeIntValue();        // a string in Drive's JSON
    d.modified = juce::Time::fromISO8601 (v.getProperty ("modifiedTime", {}).toString()).toMilliseconds();
    d.trashed = (bool) v.getProperty ("trashed", false);
    if (auto* p = v.getProperty ("parents", {}).getArray())
        for (auto& x : *p) d.parents.add (x.toString());
    return d;
}

GoogleDriveProvider::GoogleDriveProvider (CredentialStore& c, juce::File cacheFolder, GoogleEndpoints e)
    : creds (c), auth (c, std::move (e)),
      cache (cacheFolder, juce::jmax<juce::int64> (1ll << 30, creds.get (service, "cache_bytes").getLargeIntValue() > 0
                                                                   ? creds.get (service, "cache_bytes").getLargeIntValue() : 4ll << 30))
{
}

GoogleDriveProvider::~GoogleDriveProvider() { cancelled = true; }

void GoogleDriveProvider::setCacheBytes (juce::int64 bytes)
{
    bytes = juce::jlimit<juce::int64> (1ll << 30, 64ll << 30, bytes);
    creds.set (service, "cache_bytes", juce::String (bytes));
    cache.setMaxBytes (bytes);
}

juce::String GoogleDriveProvider::getStatusText() const
{
    if (! isConfigured()) return "identifiants à saisir"_t;
    if (! isSignedIn()) return "non connecté"_t;
    return auth.getAccount().isNotEmpty() ? auth.getAccount() : juce::String ("connecté"_t);
}

juce::String GoogleDriveProvider::getSyncError() const { std::lock_guard<std::mutex> l (stateLock); return syncError; }

bool GoogleDriveProvider::isIndexable (const juce::String& name)
{
    const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    // shortcut: .iso (SACD) and .cue need a local file; on Drive they are skipped until offline copies exist
    return ext != "iso" && ext != "cue" && name.containsChar ('.') && supportedAudioExtensions().contains (ext);
}

bool GoogleDriveProvider::isCoverName (const juce::String& name)
{
    const auto base = name.upToLastOccurrenceOf (".", false, false).toLowerCase();
    const auto ext = name.fromLastOccurrenceOf (".", false, false).toLowerCase();
    return (ext == "jpg" || ext == "jpeg" || ext == "png") && (base == "cover" || base == "folder" || base == "front" || base == "album");
}

juce::String GoogleDriveProvider::cacheKey (const juce::String& fileId, juce::int64 modified)
{
    return "gd_" + fileId + "_" + juce::String (modified);                 // a new version: a new entry
}

juce::String GoogleDriveProvider::trackUri (const DriveItem& d)
{
    return "gdrive:" + d.id + "/" + juce::String (d.size) + "/" + juce::String (d.modified);   // what openStream needs, no API call
}

std::unique_ptr<juce::InputStream> GoogleDriveProvider::openStream (const TrackInfo& track, juce::String& error)
{
    // uri: "gdrive:<id>/<size>/<modified>" (trackUri)
    const auto parts = juce::StringArray::fromTokens (track.uri.fromFirstOccurrenceOf ("gdrive:", false, false), "/", {});
    const auto id = parts[0].isNotEmpty() ? parts[0] : track.externalId;
    const auto size = parts[1].getLargeIntValue();
    if (id.isEmpty() || size <= 0) { error = "piste Google Drive à resynchroniser"_t; return nullptr; }
    if (! isSignedIn()) { error = "Google Drive : reconnectez votre compte"_t; return nullptr; }
    RangeStream::Options o;
    o.onUnauthorized = [this] { return auth.refreshNow(); };
    o.retryMs = retryMs;
    const auto tag = "[" + id.substring (0, 10) + "] ";
    o.logger = [tag] (const juce::String& line) { driveLog (tag + line); };
    o.threadName = "Aura Drive lecture";
    auto file = cache.acquire (cacheKey (id, parts[2].getLargeIntValue()), size);
    driveLog (tag + "ouverture \"" + track.title + "\" (" + id + "), " + juce::String (size) + " octets, "
              + juce::String (file->bytesPresent()) + juce::String::fromUTF8 (" déjà en cache"));
    return std::make_unique<RangeStream> (file, fetcherFor (id), o);
}

//==============================================================================
HttpResponse GoogleDriveProvider::api (const juce::String& path, const juce::StringPairArray& params)
{
    auto url = juce::URL (auth.getEndpoints().drive + path);
    for (int i = 0; i < params.size(); ++i) url = url.withParameter (params.getAllKeys()[i], params.getAllValues()[i]);
    bool refreshed = false;
    juce::Random jitter;
    for (size_t attempt = 0;; )
    {
        juce::StringPairArray h;
        h.set ("Authorization", "Bearer " + auth.accessToken());
        auto r = httpRequest ("GET", url, h, {}, 20000);
        if (! r.ok()) driveLog ("API " + path + " -> HTTP " + juce::String (r.status) + (r.status == 0 ? juce::String (" (pas de connexion)") : juce::String()));
        if (r.status == 401 && ! refreshed) { refreshed = true; if (auth.refreshNow()) continue; }
        if (! isRateLimit (r) || attempt >= retryMs.size() || cancelled.load()) return r;
        const int wait = retryMs[attempt++];
        juce::Thread::sleep (wait + jitter.nextInt (juce::jmax (1, wait / 4)));      // spread the 4 readers apart
    }
}

bool GoogleDriveProvider::download (const juce::String& fileId, juce::MemoryBlock& out)
{
    const auto url = juce::URL (auth.getEndpoints().drive + "/files/" + fileId).withParameter ("alt", "media").withParameter ("supportsAllDrives", "true");
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        int status = 0;
        auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                             .withExtraHeaders (auth.authHeader()).withConnectionTimeoutMs (20000).withStatusCode (&status));
        if (status == 401 && attempt == 0 && auth.refreshNow()) continue;
        if (in == nullptr || status != 200) return false;
        out.reset();
        in->readIntoMemoryBlock (out, 32 << 20);                    // a cover: 32 MB at most
        return out.getSize() > 0;
    }
    return false;
}

RangeFetcher GoogleDriveProvider::fetcherFor (const juce::String& fileId)
{
    const auto url = juce::URL (auth.getEndpoints().drive + "/files/" + fileId).withParameter ("alt", "media").withParameter ("supportsAllDrives", "true");
    return httpRangeFetcher (url, [this] { return auth.authHeader(); }, 20000);
}

std::vector<DriveItem> GoogleDriveProvider::listQuery (const juce::String& q, juce::String& error, const juce::String& corpora)
{
    std::vector<DriveItem> out;
    juce::String pageToken;
    do
    {
        juce::StringPairArray p;
        p.set ("q", q);
        p.set ("fields", juce::String ("nextPageToken,files(") + fileFields + ")");
        p.set ("pageSize", "1000");
        p.set ("supportsAllDrives", "true");
        p.set ("includeItemsFromAllDrives", "true");
        p.set ("corpora", corpora.isNotEmpty() ? corpora : "allDrives");
        if (pageToken.isNotEmpty()) p.set ("pageToken", pageToken);
        const auto r = api ("/files", p);
        if (! r.ok())
        {
            error = "Google Drive : HTTP "_t + juce::String (r.status);
            return {};
        }
        const auto j = r.json();
        if (auto* files = j.getProperty ("files", {}).getArray())
            for (auto& f : *files) out.push_back (DriveItem::fromJson (f));
        pageToken = j.getProperty ("nextPageToken", {}).toString();
    } while (pageToken.isNotEmpty() && ! cancelled.load());
    return out;
}

std::vector<DriveItem> GoogleDriveProvider::listFolder (const juce::String& folderId, juce::String& error)
{
    std::vector<DriveItem> out;
    if (folderId == "drives")
    {
        juce::String pageToken;
        do
        {
            juce::StringPairArray p;
            p.set ("pageSize", "100");
            p.set ("fields", "nextPageToken,drives(id,name)");
            if (pageToken.isNotEmpty()) p.set ("pageToken", pageToken);
            const auto r = api ("/drives", p);
            if (! r.ok()) { error = "Google Drive : HTTP "_t + juce::String (r.status); return {}; }
            const auto j = r.json();
            if (auto* drives = j.getProperty ("drives", {}).getArray())
                for (auto& d : *drives)
                {
                    DriveItem item;                          // a shared drive's root folder has the drive's id
                    item.id = item.driveId = d.getProperty ("id", {}).toString();
                    item.name = d.getProperty ("name", {}).toString();
                    item.mimeType = "application/vnd.google-apps.folder";
                    out.push_back (item);
                }
            pageToken = j.getProperty ("nextPageToken", {}).toString();
        } while (pageToken.isNotEmpty());
    }
    else if (folderId == "shared") out = listQuery ("sharedWithMe = true and trashed = false", error, "user");
    else out = listQuery (quoted (folderId == "root" ? juce::String ("root") : folderId) + " in parents and trashed = false", error);
    std::stable_sort (out.begin(), out.end(), [] (const DriveItem& a, const DriveItem& b)
    {
        if (a.isFolder() != b.isFolder()) return a.isFolder();
        return a.name.compareNatural (b.name) < 0;
    });
    return out;
}

std::vector<DriveFolder> GoogleDriveProvider::getFolders() const
{
    std::vector<DriveFolder> out;
    const auto parsed = juce::JSON::parse (creds.get (service, "folders"));
    if (auto* a = parsed.getArray())
        for (auto& f : *a) out.push_back ({ f.getProperty ("id", {}).toString(), f.getProperty ("name", {}).toString() });
    return out;
}

void GoogleDriveProvider::setFolders (const std::vector<DriveFolder>& folders)
{
    juce::Array<juce::var> a;
    for (auto& f : folders)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", f.id);
        o->setProperty ("name", f.name);
        a.add (juce::var (o));
    }
    creds.set (service, "folders", juce::JSON::toString (juce::var (a), true));
    creds.set (service, "page_token", {});                       // another selection: a full sync next time
    std::lock_guard<std::mutex> l (stateLock);
    knownFolders.clear();
}

//==============================================================================
juce::String GoogleDriveProvider::coverFor (const juce::String& folderId, Library& library)
{
    // one download per folder, and no lock held during it: the other readers of that folder wait for its result
    static const juce::String pending ("\x01");
    juce::String fileId;
    {
        std::unique_lock<std::mutex> s (stateLock);
        coverReady.wait_for (s, std::chrono::seconds (30), [&] { auto it = coverKeys.find (folderId); return it == coverKeys.end() || it->second != pending; });
        if (const auto it = coverKeys.find (folderId); it != coverKeys.end()) return it->second == pending ? juce::String() : it->second;
        if (const auto it = folderCovers.find (folderId); it != folderCovers.end()) fileId = it->second;
        coverKeys[folderId] = pending;
    }
    juce::String key;
    juce::MemoryBlock mb;
    if (fileId.isNotEmpty() && download (fileId, mb))
    {
        const auto* b = static_cast<const uint8_t*> (mb.getData());
        key = library.storeArtwork (mb, mb.getSize() > 4 && b[0] == 0x89 && b[1] == 'P' ? "image/png" : "image/jpeg");
    }
    {
        std::lock_guard<std::mutex> s (stateLock);
        coverKeys[folderId] = key;
    }
    coverReady.notify_all();
    return key;
}

bool GoogleDriveProvider::readTrack (const DriveItem& item, const juce::String& folderName, const juce::String& folderId, Library& library, TrackInfo& t)
{
    auto file = cache.acquire (cacheKey (item.id, item.modified), item.size);   // the blocks read here serve the playback too
    if (file == nullptr) return false;
    RangeStream::Options o;
    o.readAheadBytes = 0;                                        // only the blocks the tag / header readers ask for
    o.onUnauthorized = [this] { return auth.refreshNow(); };
    o.retryMs = retryMs;
    o.threadName = "Aura Drive tags";
    TagData tags;
    {
        RangeStream s (file, fetcherFor (item.id), o);
        readTags (s, item.name, tags);
    }
    juce::String err;
    auto decoder = openDecoder (std::make_unique<RangeStream> (file, fetcherFor (item.id), o), item.name, err);
    if (decoder == nullptr) return false;
    const auto fmt = decoder->getFormat();
    t = {};
    t.source = service;
    t.externalId = item.id;
    t.uri = trackUri (item);
    t.codec = fmt.codec;
    t.sampleRate = fmt.sampleRate;
    t.bitsPerSample = fmt.isDsd() ? 1 : fmt.bitsPerSample;
    t.channels = fmt.numChannels;
    t.isDsd = fmt.isDsd();
    t.lossy = fmt.lossy;
    t.duration = decoder->getDurationSeconds();
    t.fileSize = item.size;
    t.modified = item.modified;
    decoder.reset();
    applyTags (tags, item.name.upToLastOccurrenceOf (".", false, false), folderName, library, t);
    if (tags.picture.getSize() == 0) t.artworkKey = coverFor (folderId, library);     // cover.jpg / folder.jpg, with the token
    return true;
}

void GoogleDriveProvider::indexFiles (Library& library, std::vector<std::pair<DriveItem, juce::String>> files)
{
    std::atomic<size_t> next { 0 };
    auto worker = [&]
    {
        juce::Thread::setCurrentThreadName ("Aura Drive index");
        for (size_t i; (i = next++) < files.size() && ! cancelled.load(); )
        {
            const auto& [item, folderId] = files[i];
            juce::String folderName;
            { std::lock_guard<std::mutex> l (stateLock); folderName = knownFolders[folderId]; }
            TrackInfo t;
            if (readTrack (item, folderName, folderId, library, t)) library.upsert (t);
            if (++progress.done % 20 == 0) library.notifyChanged();                     // tracks appear as they are read
        }
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < parallelReads; ++i) pool.emplace_back (worker);
    worker();
    for (auto& th : pool) th.join();
    library.notifyChanged();
}

juce::String GoogleDriveProvider::startPageToken()
{
    juce::StringPairArray p;
    p.set ("supportsAllDrives", "true");
    const auto r = api ("/changes/startPageToken", p);
    return r.ok() ? r.json().getProperty ("startPageToken", {}).toString() : juce::String();
}

bool GoogleDriveProvider::fullSync (Library& library)
{
    cancelled = false;
    progress.phase = 1;
    progress.found = progress.done = progress.skipped = 0;
    { std::lock_guard<std::mutex> l (stateLock); syncError.clear(); knownFolders.clear(); folderCovers.clear(); coverKeys.clear(); }
    driveLog (juce::String::fromUTF8 ("synchronisation complète : début"));
    const auto token = startPageToken();               // before listing: what changes meanwhile comes with the next sync

    std::vector<std::pair<DriveItem, juce::String>> audio;
    std::vector<juce::String> queue;
    for (auto& f : getFolders()) { std::lock_guard<std::mutex> l (stateLock); knownFolders[f.id] = f.name; queue.push_back (f.id); }
    std::set<juce::String> visited;
    const auto excluded = excludedIds();
    while (! queue.empty() && ! cancelled.load())
    {
        const auto folderId = queue.back();
        queue.pop_back();
        if (! visited.insert (folderId).second) continue;          // a folder reachable twice (shortcuts, two picks)
        juce::String error;
        const auto children = listQuery (quoted (folderId) + " in parents and trashed = false", error);
        if (error.isNotEmpty())
        {
            // an incomplete listing removes nothing: the rows already there stay until a sync completes
            std::lock_guard<std::mutex> l (stateLock);
            syncError = error;
            driveLog (juce::String::fromUTF8 ("synchronisation interrompue (rien n'est retiré) : ") + error);
            progress.phase = 4;
            return false;
        }
        for (auto& c : children)
        {
            if (c.isFolder()) { std::lock_guard<std::mutex> l (stateLock); knownFolders[c.id] = c.name; queue.push_back (c.id); }
            else if (isCoverName (c.name))
            {
                std::lock_guard<std::mutex> l (stateLock);
                auto& slot = folderCovers[folderId];
                if (slot.isEmpty() || c.name.startsWithIgnoreCase ("cover")) slot = c.id;
            }
            else if (isIndexable (c.name) && excluded.count (c.id) == 0) { audio.push_back ({ c, folderId }); ++progress.found; }
        }
    }
    if (cancelled.load()) { progress.phase = 0; return false; }

    // gone from Drive (or from the selection): removed; unchanged (same version and size): not read again
    std::set<juce::String> present;
    for (auto& [item, folder] : audio) present.insert (item.id);
    std::map<juce::String, std::pair<juce::int64, juce::int64>> indexed;
    for (auto& t : library.getTracks ("title", 10000000, service))
    {
        if (present.count (t.externalId) == 0) library.remove (service, t.externalId);
        else indexed[t.externalId] = { t.modified, t.fileSize };
    }
    std::vector<std::pair<DriveItem, juce::String>> todo;
    for (auto& f : audio)
    {
        const auto it = indexed.find (f.first.id);
        if (it != indexed.end() && it->second == std::make_pair (f.first.modified, f.first.size)) { ++progress.skipped; ++progress.done; }
        else todo.push_back (f);
    }
    library.notifyChanged();
    progress.phase = 2;
    indexFiles (library, std::move (todo));
    if (cancelled.load()) { progress.phase = 0; return false; }
    creds.set (service, "page_token", token);
    progress.phase = 3;
    driveLog (juce::String::fromUTF8 ("synchronisation complète, ") + juce::String (progress.found.load()) + " fichier(s) audio, "
              + juce::String (progress.found.load() - progress.skipped.load()) + " lu(s)");
    return true;
}

bool GoogleDriveProvider::syncChanges (Library& library, bool& expired)
{
    expired = false;
    auto token = creds.get (service, "page_token");
    std::vector<std::pair<DriveItem, juce::String>> todo;
    bool folderChanged = false;
    const auto excluded = excludedIds();
    progress.phase = 1;
    progress.found = progress.done = progress.skipped = 0;
    while (token.isNotEmpty() && ! cancelled.load())
    {
        juce::StringPairArray p;
        p.set ("pageToken", token);
        p.set ("pageSize", "1000");
        p.set ("supportsAllDrives", "true");
        p.set ("includeItemsFromAllDrives", "true");
        p.set ("includeRemoved", "true");
        p.set ("fields", juce::String ("nextPageToken,newStartPageToken,changes(fileId,removed,file(") + fileFields + "))");
        const auto r = api ("/changes", p);
        if (r.status == 400 || r.status == 404 || r.status == 410)                                     // a token Google forgot
        {
            driveLog (juce::String::fromUTF8 ("jeton de page expiré : resynchronisation complète"));
            expired = true;
            return false;
        }
        if (! r.ok())
        {
            std::lock_guard<std::mutex> l (stateLock);
            syncError = "Google Drive : HTTP "_t + juce::String (r.status);
            driveLog ("changements : HTTP " + juce::String (r.status));
            progress.phase = 4;
            return false;
        }
        const auto j = r.json();
        if (auto* changes = j.getProperty ("changes", {}).getArray())
            for (auto& c : *changes)
            {
                const auto id = c.getProperty ("fileId", {}).toString();
                const auto item = DriveItem::fromJson (c.getProperty ("file", {}));
                const bool gone = (bool) c.getProperty ("removed", false) || item.trashed;
                juce::String parent;
                bool knownFolder;
                {
                    std::lock_guard<std::mutex> l (stateLock);            // the state only: the library is called outside it
                    for (auto& pid : item.parents) if (knownFolders.count (pid) > 0) parent = pid;
                    knownFolder = knownFolders.count (id) > 0;
                    if (! item.isFolder() && ! knownFolder && ! gone && parent.isNotEmpty() && isCoverName (item.name))
                    {
                        folderCovers[parent] = item.id;
                        coverKeys.erase (parent);
                        continue;
                    }
                }
                if (item.isFolder() || knownFolder)
                {
                    folderChanged = folderChanged || knownFolder || parent.isNotEmpty();
                    continue;
                }
                if (gone || parent.isEmpty()) { library.remove (service, id); continue; }   // deleted, trashed, moved away
                if (! isIndexable (item.name) || excluded.count (id) > 0) continue;
                const auto existing = library.findTrack (service, id);
                if (existing && existing->modified == item.modified && existing->fileSize == item.size) continue;
                todo.push_back ({ item, parent });
                ++progress.found;
            }
        token = j.getProperty ("nextPageToken", {}).toString();
        if (const auto fresh = j.getProperty ("newStartPageToken", {}).toString(); fresh.isNotEmpty())
        {
            creds.set (service, "page_token", fresh);
            break;
        }
    }
    if (folderChanged) { expired = true; return false; }          // a folder added / moved / removed: list again
    progress.phase = 2;
    driveLog ("changements : " + juce::String ((int) todo.size()) + " fichier(s) à lire");
    indexFiles (library, std::move (todo));
    progress.phase = 3;
    return true;
}

bool GoogleDriveProvider::sync (Library& library)
{
    if (! isSignedIn() || getFolders().empty()) return false;
    bool known;
    { std::lock_guard<std::mutex> l (stateLock); known = ! knownFolders.empty(); }
    if (! known || creds.get (service, "page_token").isEmpty()) return fullSync (library);
    cancelled = false;
    bool expired = false;
    if (syncChanges (library, expired)) return true;
    return expired ? fullSync (library) : false;
}

std::set<juce::String> GoogleDriveProvider::excludedIds() const
{
    std::set<juce::String> out;
    for (auto& id : juce::StringArray::fromTokens (creds.get (service, "excluded"), ",", {})) out.insert (id);
    return out;
}

void GoogleDriveProvider::excludeFromLibrary (const juce::StringArray& fileIds, Library& library)
{
    auto ids = excludedIds();
    for (auto& id : fileIds)
    {
        if (id.isEmpty()) continue;
        ids.insert (id);
        library.remove (service, id);
    }
    juce::StringArray list;
    for (auto& id : ids) list.add (id);
    creds.set (service, "excluded", list.joinIntoString (","));      // Drive ids: letters, digits, - and _ only
    library.notifyChanged();
}

int GoogleDriveProvider::countExcluded() const { return (int) excludedIds().size(); }

void GoogleDriveProvider::restoreExcluded()
{
    creds.set (service, "excluded", {});
    creds.set (service, "page_token", {});                           // the next sync lists everything again
}

void GoogleDriveProvider::disconnect (Library& library, bool purgeCache)
{
    cancelled = true;
    auth.signOut (true);
    creds.set (service, "folders", {});
    creds.set (service, "page_token", {});
    creds.set (service, "excluded", {});
    {
        std::lock_guard<std::mutex> l (stateLock);
        knownFolders.clear();
        folderCovers.clear();
        coverKeys.clear();
    }
    library.removeSourcePrefix (service);
    library.notifyChanged();
    if (purgeCache) cache.clear();
}

} // namespace nx
