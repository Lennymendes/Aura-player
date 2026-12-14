// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Unified library (SQLite): local files, NAS / UPnP servers and streaming services live in the same
// tables, each row tagged with its source. Albums and artists are derived views of the tracks.
#pragma once
#include "../DSP/HiResCheck.h"
#include "../DSP/Loudness.h"
#include "../DSP/ReplayGain.h"

#include "Sqlite.h"
#include "TagReader.h"
#include "../Core/Format.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <optional>
#include <vector>

namespace nx
{

struct TrackInfo
{
    juce::int64 id = 0;
    juce::String source = "local";   // "local", "upnp:<uuid>", "qobuz", "tidal", "spotify", "youtube"
    juce::String externalId;         // path for local files, provider id otherwise
    juce::String uri;                // file path or stream URL (may be resolved later)
    juce::String title, artist, albumArtist, album, genre, composer;
    int year = 0, trackNumber = 0, discNumber = 0;
    double duration = 0.0;
    juce::String codec;
    double sampleRate = 0.0;
    int bitsPerSample = 0, channels = 0;
    bool isDsd = false, lossy = false;
    juce::int64 fileSize = 0, modified = 0, added = 0;
    juce::String artworkKey;         // file name in the artwork cache, or an http(s) URL
    juce::String lyricsPath;         // sidecar .lrc / .txt
    juce::String credits;            // newline separated "Rôle : Nom"
    replaygain::Tags replayGain;     // the file's ReplayGain / R128 tags (stored, not read back by trackColumns)
    int playCount = 0;
    bool favourite = false;

    juce::String albumKey() const { return (albumArtist.isNotEmpty() ? albumArtist : artist) + "\x1f" + album; }
    juce::String resolutionBadge() const;     // "24/192", "DSD128", "16/44,1", "MP3"
    juce::String displayArtist() const { return artist.isNotEmpty() ? artist : albumArtist; }
};

/** Sort modes of album lists: "title", "artist", "added", "format" (DXD > DSD > Hi-Res > CD > lossy, then rate). */
struct AlbumInfo;
void sortAlbums (std::vector<AlbumInfo>& albums, const juce::String& mode);

struct AlbumInfo
{
    juce::String title, artist, artworkKey, source;
    int year = 0, trackCount = 0;
    double maxRate = 0.0;
    int maxBits = 0;
    int maxChannels = 0;               // from the file headers (2 = stereo, 6 = 5.1)
    bool hasDsd = false, lossy = false;
    double duration = 0.0;
    juce::int64 added = 0;
    juce::String nasSource;            // "upnp:<uuid>" when (part of) the album comes from a NAS / Jellyfin server
    bool favourite = false;
    juce::String genre;
    juce::String badge() const;
    bool fromNas() const { return nasSource.isNotEmpty(); }
    bool fromDrive = false;            // the album comes from Google Drive
    juce::String group;                // "local", "nas" or "gdrive": an album on two sources is two albums, never mixed
};

/** Where a track lives, as albums are grouped: "nas" (UPnP / Jellyfin), "gdrive" (Google Drive) or "local". */
inline juce::String sourceGroup (const juce::String& source)
{
    return source.startsWith ("upnp") ? juce::String ("nas") : source == "gdrive" ? juce::String ("gdrive") : juce::String ("local");
}

struct ArtistInfo { juce::String name; int albumCount = 0, trackCount = 0; juce::String artworkKey; };

/** Online artist information (photo, banner, biography), cached in the database. */
struct ArtistMeta
{
    juce::String name, imageUrl, bannerUrl, bio, bioSource, country, genre;
    juce::int64 fetched = 0;                 // ms since epoch, 0 = never
    bool found = false;
};

struct GenreInfo { juce::String name; int albumCount = 0, trackCount = 0; juce::String artworkKey; };

/** Quality filters of the library pills (Audirvana style). */
enum class QualityFilter { Any, Dxd, Dsd, HiRes, Cd };

struct PlaylistInfo { juce::int64 id = 0; juce::String name, source, externalId; int trackCount = 0; };

class Library
{
public:
    Library();
    ~Library();

    /** Opens (creates) the database. dataDir also holds the artwork cache. */
    bool open (const juce::File& dataDir, juce::String& error);
    bool openInMemory (const juce::File& artworkDir, juce::String& error);
    juce::File getArtworkDir() const { return artworkDir; }

    //== Tracks ===============================================================
    /** Insert or update by (source, externalId). Returns the row id. */
    juce::int64 upsert (TrackInfo& t);
    bool remove (const juce::String& source, const juce::String& externalId);
    int removeMissingUnder (const juce::String& folderPath, const juce::StringArray& stillPresent);
    juce::StringArray getLocalPathsInDirectory (const juce::File& dir);
    /** Local tracks whose path starts with prefix (the tracks of one SACD image: "<file>.iso#"). */
    juce::StringArray getLocalPathsWithPrefix (const juce::String& prefix);
    std::optional<TrackInfo> getTrack (juce::int64 id);
    std::optional<TrackInfo> findTrack (const juce::String& source, const juce::String& externalId);
    /** Auto-Headroom: the measured True Peak (dBTP) of a local file, kept until the file changes (size / date). */
    std::optional<double> getTruePeak (const juce::String& path);
    void setTruePeak (const juce::String& path, double truePeakDb);
    /** Smart Ear Comfort: DR and share of the 6-10 kHz energy (dB) of a local file, kept until the file changes. */
    std::optional<std::pair<int, double>> getProfile (const juce::String& path);
    void setProfile (const juce::String& path, int dr, double hfShareDb);
    /** Studio View: the "Faux Hi-Res" diagnosis of a local file (PCM >= 88,2 kHz), kept until the file changes. */
    std::optional<hires::Check> getHiRes (const juce::String& path);
    void setHiRes (const juce::String& path, const hires::Check& check);
    /** ReplayGain: the tags of a track, Aura's measured loudness (LUFS, NaN = not yet) and its album's (NaN unless every
        track of the album is measured). The measurement is kept in the library only, never written to the file. */
    struct Loudness { replaygain::Tags tags; double trackLufs = replaygain::none, albumLufs = replaygain::none; };
    Loudness getLoudness (const juce::String& source, const juce::String& externalId);
    bool hasLoudness (const juce::String& path);
    /** The listener's lyrics correction for a track (ms, + = lyrics earlier); kept here, never written to the files. */
    int getLyricsOffsetMs (const juce::String& source, const juce::String& externalId);
    /** Lyrics found online, by query key (see lrclib::cacheKey). status: 1 found, 2 instrumental, 3 not found. */
    struct LyricsCacheEntry { int status = 0; juce::String synced, plain; juce::int64 fetchedMs = 0; };
    std::optional<LyricsCacheEntry> getLyricsCache (const juce::String& key);
    void putLyricsCache (const juce::String& key, const LyricsCacheEntry& entry);
    void setLyricsOffsetMs (const juce::String& source, const juce::String& externalId, int ms);
    void setLoudness (const juce::String& path, double lufs, const loudness::Histogram& blocks);
    /** Tag & Cover Doctor: a version hidden from the library (the file stays where it is; rescans skip it). */
    bool hideTrack (const juce::String& source, const juce::String& externalId);
    bool isHidden (const juce::String& source, const juce::String& externalId);
    juce::StringArray getHiddenPaths();
    /** Shows the hidden versions again (re-read from their files). Returns how many came back. */
    int unhideAll();
    std::vector<TrackInfo> getTracks (const juce::String& orderBy = "title", int limit = 5000, const juce::String& sourceFilter = {});
    /** group: "local", "nas" or "gdrive" (AlbumInfo::group, sourceGroup): only that copy of the album. Empty: all. */
    std::vector<TrackInfo> getAlbumTracks (const juce::String& artist, const juce::String& album, const juce::String& group = {});
    std::vector<TrackInfo> getArtistTracks (const juce::String& artist);
    std::vector<TrackInfo> getRecentlyAdded (int limit = 50);
    std::vector<TrackInfo> search (const juce::String& query, int limit = 200);
    int countTracks (const juce::String& sourceFilter = {});

    //== Derived views ========================================================
    std::vector<AlbumInfo> getAlbums (const juce::String& orderBy = "added", int limit = 2000, const juce::String& sourceFilter = {});
    std::vector<ArtistInfo> getArtists (int limit = 5000, const juce::String& sourceFilter = {});
    /** Albums with at least one track matching the quality filter (and the genre, if given). */
    /** sourceFilter: a source prefix ("local", "upnp", "gdrive"), as getAlbums. */
    std::vector<AlbumInfo> getAlbumsFiltered (QualityFilter q, const juce::String& genre = {}, const juce::String& orderBy = "artist", int limit = 5000,
                                              const juce::String& sourceFilter = {});
    std::vector<TrackInfo> getTracksFiltered (QualityFilter q, const juce::String& genre = {}, int limit = 20000, const juce::String& sourceFilter = {});
    int countTracksFiltered (QualityFilter q);
    std::vector<GenreInfo> getGenres (const juce::String& sourceFilter = {});
    static juce::String qualityCondition (QualityFilter q);   // SQL condition on the tracks table

    //== Favourites ===========================================================
    std::vector<TrackInfo> getFavouriteTracks();
    std::vector<AlbumInfo> getFavouriteAlbums();
    void setAlbumFavourite (const juce::String& artist, const juce::String& album, bool fav);
    bool isAlbumFavourite (const juce::String& artist, const juce::String& album);

    //== Removal (NAS clean-up) ===============================================
    /** Removes an album's tracks from the library (only those whose source starts with sourcePrefix, if given). */
    int removeAlbum (const juce::String& artist, const juce::String& album, const juce::String& sourcePrefix = {});
    /** Removes every track whose source starts with prefix ("upnp" = everything imported from NAS servers). */
    int removeSourcePrefix (const juce::String& prefix);
    /** Removes the tracks of the NAS servers ("upnp:<udn>") that are not in available. */
    int removeNasSourcesExcept (const juce::StringArray& availableSources);
    juce::StringArray getSources (const juce::String& prefix);
    int countAlbumsFromSourcePrefix (const juce::String& prefix);

    //== Artist information ===================================================
    std::optional<ArtistMeta> getArtistMeta (const juce::String& name);
    void setArtistMeta (const ArtistMeta& meta);
    /** Drops the cached artist data that came from TheAudioDB (no personal key any more). */
    void forgetAudioDbArtistMeta();

    //== Playlists ============================================================
    juce::int64 createPlaylist (const juce::String& name, const juce::String& source = "local", const juce::String& externalId = {});
    void setPlaylistTracks (juce::int64 playlistId, const std::vector<juce::int64>& trackIds);
    std::vector<PlaylistInfo> getPlaylists();
    std::vector<TrackInfo> getPlaylistTracks (juce::int64 playlistId);
    /** Appends tracks (ids) at the end of a playlist. Returns how many were added. */
    int appendToPlaylist (juce::int64 playlistId, const std::vector<juce::int64>& trackIds);
    void removeFromPlaylist (juce::int64 playlistId, int position);
    void deletePlaylist (juce::int64 playlistId);
    void renamePlaylist (juce::int64 playlistId, const juce::String& name);

    //== Folders & history ====================================================
    void addFolder (const juce::File& folder, const juce::String& kind = "local");
    void removeFolder (const juce::File& folder);
    juce::StringArray getFolders();
    void markPlayed (juce::int64 trackId);
    void setFavourite (juce::int64 trackId, bool fav);
    /** Message thread, after every setFavourite (lists, player heart, NX Remote): keeps the other copies in step. */
    std::function<void (juce::int64 trackId, bool fav)> onFavouriteChanged;

    //== Offline copies (tracks downloaded from a NAS / Jellyfin server) ====
    void markOffline (const juce::String& localPath, const TrackInfo& origin);
    /** A local track that was downloaded from a server ("hors-ligne" badge). */
    bool isOfflineCopy (const TrackInfo& localTrack) const;
    /** Path of the local copy of a remote track, empty if it was not downloaded (or the file is gone). */
    juce::String getOfflineCopy (const TrackInfo& remoteTrack) const;

    /** Stores artwork bytes in the cache (content-addressed) and returns its key. */
    juce::String storeArtwork (const juce::MemoryBlock& image, const juce::String& mime);
    /** The cover next to a track (.jpg .jpeg .png .webp, any case). In order: cover / folder / front / albumart / album,
        "Cover (front)"-like names, the album's own name, the only image of the folder; then the Scans / Artwork / Covers
        subfolders; then, for a disc folder (CD1, Disc 2...), the album folder above. Empty file when none. */
    static juce::File findFolderCover (const juce::File& trackFolder, const juce::String& albumName = {});
    /** Play time / Aura Remote: a local track still without artwork gets its embedded picture or folder cover, saved
        for its folder in the library. Returns the key (empty when there is really none). */
    juce::String resolveMissingArtwork (const TrackInfo& t);
    /** Gives every local track without artwork the cover found in its folder. Returns the number of tracks updated. */
    /** Metadata editor, one track: title, artist, number (the files are not touched; a rescan keeps the values). */
    int updateTrack (juce::int64 id, const juce::String& title, const juce::String& artist, int trackNumber);
    int fillMissingArtwork();
    /** Edits an album in the library (tracks of (artist, album)): new name, artist, year (0 = keep) and cover file (optional).
        Returns the number of tracks updated. The audio files and their tags are not touched. */
    int updateAlbum (const juce::String& artist, const juce::String& album, const juce::String& newAlbum,
                     const juce::String& newArtist, int newYear, const juce::File& coverFile);
    void forgetCoverCheck (const juce::String& folder) { coverChecked.erase (folder); }   // scanner thread only
    juce::File getArtworkFile (const juce::String& key) const;

    /** Message-thread notification after scans / imports change the tables. */
    std::function<void()> onChanged;
    void notifyChanged();

    SqliteDb& getDb() noexcept { return db; }

private:
    bool createSchema (juce::String& error);
    void loadOfflineIndex();
    mutable std::mutex offlineLock;
    std::set<juce::String> offlinePaths;
    std::map<juce::String, juce::String> offlineOrigins;   // "source|id" and "uri|url" -> local path
    static TrackInfo rowToTrack (SqliteStatement& s);
    static const char* trackColumns();

    SqliteDb db;
    juce::File artworkDir;
    std::set<juce::String> coverChecked;                       // folders already searched for a cover (this session)
    std::shared_ptr<int> alive = std::make_shared<int> (0);   // async notifications check it
    bool hasFts = false;
};

/** Fills a TrackInfo from a local file: format from the decoder, tags, artwork (embedded or folder.jpg). */
bool readLocalTrack (const juce::File& file, Library& library, TrackInfo& out);
/** The tag part of readLocalTrack (also used for Google Drive files): title / artist / album... with fallbacks,
    credits, ReplayGain and the embedded picture (stored). */
void applyTags (const TagData& tags, const juce::String& fallbackTitle, const juce::String& fallbackAlbum, Library& library, TrackInfo& out);
/** Every track of a SACD image (.iso): one entry per area (2ch / multichannel) and track, virtual paths
    "<file>.iso#area=<a>&track=<n>". Empty when the file is not a SACD image. */
std::vector<TrackInfo> readSacdIso (const juce::File& iso, Library& library);
/** The tracks of a cue sheet: an external .cue ("<sheet>.cue#track=N"), or the one embedded in an audio file
    ("<file>#cuetrack=N"). Empty when it is not valid (a file it names is missing...). */
std::vector<TrackInfo> readCueTracks (const juce::File& sheetOrAudio, bool embedded, Library& library);

} // namespace nx
