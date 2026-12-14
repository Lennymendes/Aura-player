// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google Drive (Premium): the folders the user picks in « Mon Drive », « Partagés avec moi » and the shared drives are
// indexed into the library (source "gdrive", externalId = the Drive file id); tags and audio format are read with Range
// requests through the disk cache (RangeStream), 4 files at a time, with a backoff on 429 / rate-limit 403. Later syncs
// follow the changes API; a page token Google no longer knows means one full resync (rows are keyed by file id: no
// duplicates). .cue and SACD .iso are skipped on Drive (they need a local file).
#pragma once

#include "GoogleAuth.h"
#include "Http.h"
#include "RangeStream.h"
#include <atomic>
#include <map>
#include <set>

namespace nx
{

struct DriveItem
{
    juce::String id, name, mimeType, md5, driveId;
    juce::int64 size = 0, modified = 0;
    juce::StringArray parents;
    bool trashed = false;
    bool isFolder() const { return mimeType == "application/vnd.google-apps.folder"; }
    static DriveItem fromJson (const juce::var& v);
};

struct DriveFolder
{
    juce::String id, name;
};

class GoogleDriveProvider final : public MediaProvider
{
public:
    GoogleDriveProvider (CredentialStore& credentials, juce::File cacheFolder, GoogleEndpoints endpoints = {});
    ~GoogleDriveProvider() override;

    juce::String getId() const override          { return "gdrive"; }
    juce::String getDisplayName() const override { return "Google Drive"; }
    bool isConfigured() const override           { return auth.isConfigured(); }
    bool isSignedIn() const override             { return auth.isSignedIn(); }
    juce::String getStatusText() const override;
    std::vector<TrackInfo> searchTracks (const juce::String&, int) override { return {}; }   // the rows are in the library
    /** The engine's stream (decoder thread): a RangeStream on the disk cache, 48 MB read ahead. Opened for the next track
        too (gapless preload), so that one is fetched in advance; a file open here is never evicted. */
    std::unique_ptr<juce::InputStream> openStream (const TrackInfo& track, juce::String& error) override;

    GoogleAuth& getAuth() noexcept { return auth; }
    StreamCache& getCache() noexcept { return cache; }
    /** The disk cache's limit (Réglages: 1 to 64 GB, 4 GB by default), kept in accounts.json. */
    void setCacheBytes (juce::int64 bytes);

    //== Browsing (folder picker) ===============================================
    /** "root" (Mon Drive), "shared" (Partagés avec moi), "drives" (the shared drives, as folders) or a folder id:
        its sub-folders first, then its files. Blocking. */
    std::vector<DriveItem> listFolder (const juce::String& folderId, juce::String& error);

    std::vector<DriveFolder> getFolders() const;
    void setFolders (const std::vector<DriveFolder>& folders);

    //== Sync ====================================================================
    struct Progress
    {
        std::atomic<int> phase { 0 };       // 0 idle, 1 listing, 2 reading tags, 3 done, 4 failed
        std::atomic<int> found { 0 }, done { 0 }, skipped { 0 };
    };
    const Progress& getProgress() const noexcept { return progress; }
    juce::String getSyncError() const;

    /** The first time (or after a page token Google forgot): every selected folder listed, new / changed tracks read,
        tracks gone removed; afterwards only the changes. Blocking (a background thread). Tracks appear as they are read. */
    bool sync (Library& library);
    bool fullSync (Library& library);
    void cancel() { cancelled = true; }

    /** Audio files Aura indexes on Drive (by extension; .cue / .iso: no). */
    static bool isIndexable (const juce::String& fileName);
    static bool isCoverName (const juce::String& fileName);
    static juce::String cacheKey (const juce::String& fileId, juce::int64 modified);
    /** "gdrive:<file id>/<size>/<modified ms>" */
    static juce::String trackUri (const DriveItem& item);

    /** Tracks taken out of the library by hand (menu « Retirer de la bibliothèque »): their rows go, and the syncs
        leave them out until restoreExcluded (the files stay on Drive). */
    void excludeFromLibrary (const juce::StringArray& fileIds, Library& library);
    int countExcluded() const;
    /** Puts them back: the next sync reads them again (a full one). */
    void restoreExcluded();

    /** Disconnect: revoke, forget the tokens, the folders and the Drive tracks; empty the cache when asked. */
    void disconnect (Library& library, bool purgeCache);

    // tests: short waits between attempts
    std::vector<int> retryMs { 1000, 2000, 4000, 8000, 16000, 32000 };
    int parallelReads = 4;

private:
    HttpResponse api (const juce::String& path, const juce::StringPairArray& params);
    bool download (const juce::String& fileId, juce::MemoryBlock& out);
    RangeFetcher fetcherFor (const juce::String& fileId);
    std::vector<DriveItem> listQuery (const juce::String& q, juce::String& error, const juce::String& extra = {});
    bool readTrack (const DriveItem& item, const juce::String& folderName, const juce::String& folderId, Library& library, TrackInfo& out);
    void indexFiles (Library& library, std::vector<std::pair<DriveItem, juce::String>> files);
    juce::String coverFor (const juce::String& folderId, Library& library);
    bool syncChanges (Library& library, bool& expired);
    juce::String startPageToken();
    std::set<juce::String> excludedIds() const;

    CredentialStore& creds;
    GoogleAuth auth;
    StreamCache cache;
    Progress progress;
    std::atomic<bool> cancelled { false };
    mutable std::mutex stateLock;
    juce::String syncError;
    std::map<juce::String, juce::String> knownFolders;     // folder id -> name, below the selected folders
    std::map<juce::String, juce::String> folderCovers;     // folder id -> cover file id ("" = none)
    std::map<juce::String, juce::String> coverKeys;        // folder id -> artwork key, once downloaded ("\x01": under way)
    std::condition_variable coverReady;
};

} // namespace nx
