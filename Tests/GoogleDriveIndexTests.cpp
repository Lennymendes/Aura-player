// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Google Drive indexing on a fake Drive: the selected folder and its sub-folders listed page by page, tags and format
// read with Range requests (WAV 24/96 with INFO tags), cover.png fetched with the token, .cue / .iso / outside files
// skipped, supportsAllDrives + includeItemsFromAllDrives on every request, 429 survived, an unchanged library not read
// again, changes (edit, delete, new file), an expired page token -> one full resync without duplicates, a failed listing
// that removes nothing, disconnect (revoke, rows and cache gone).
#include "TestFramework.h"
#include "MockHttpServer.h"
#include "TestAudioFiles.h"
#include "../Source/Providers/GoogleDriveProvider.h"
#include "../Source/Library/Library.h"

namespace
{
    struct FakeFile { juce::String id, name, parent, mime; juce::MemoryBlock data; juce::int64 modified = 1700000000000; };

    juce::MemoryBlock wavWithInfo (const juce::File& tmp, const juce::String& title, const juce::String& artist, const juce::String& album, uint32_t seed)
    {
        nxtest::writeWavInts (tmp, nxtest::randomPcm (96000, 2, 24, seed), 2, 96000.0, 24, 24, false);
        juce::MemoryBlock mb;
        tmp.loadFileAsData (mb);
        if (title.isEmpty()) return mb;
        juce::MemoryOutputStream info;
        info.write ("INFO", 4);
        auto field = [&] (const char* id, const juce::String& v)
        {
            const auto n = (int) v.getNumBytesAsUTF8() + 1;
            info.write (id, 4);
            info.writeInt (n);
            info.write (v.toRawUTF8(), (size_t) n);
            if (n & 1) info.writeByte (0);
        };
        field ("INAM", title);
        field ("IART", artist);
        field ("IPRD", album);
        juce::MemoryOutputStream out;
        out.write (mb.getData(), mb.getSize());
        out.write ("LIST", 4);
        out.writeInt ((int) info.getDataSize());
        out.write (info.getData(), info.getDataSize());
        auto whole = out.getMemoryBlock();
        const auto riff = (uint32_t) whole.getSize() - 8;
        std::memcpy (static_cast<char*> (whole.getData()) + 4, &riff, 4);          // little-endian hosts (CI: x64 / arm64)
        return whole;
    }

    juce::String fileJson (const FakeFile& f)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", f.id);
        o->setProperty ("name", f.name);
        o->setProperty ("mimeType", f.mime);
        if (f.mime != "application/vnd.google-apps.folder") o->setProperty ("size", juce::String ((juce::int64) f.data.getSize()));
        o->setProperty ("modifiedTime", juce::Time (f.modified).toISO8601 (true));
        o->setProperty ("parents", juce::Array<juce::var> { f.parent });
        return juce::JSON::toString (juce::var (o), true);
    }
}

NX_TEST_SECTION (164, "Google Drive, indexation : dossiers et pages, tags par requêtes Range, pochette avec jeton, .cue / .iso ignorés, Drive partagés, 429, changements, jeton de page expiré, déconnexion")
{
    juce::MemoryBlock cover;
    {
        juce::MemoryOutputStream o;
        juce::Base64::convertFromBase64 (o, "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==");
        cover = o.getMemoryBlock();
    }
    const auto tmp = t.tempDir.getChildFile ("gdrive164");
    tmp.deleteRecursively();
    tmp.createDirectory();
    const juce::String folderMime = "application/vnd.google-apps.folder";

    std::mutex lock;
    std::vector<FakeFile> files {
        { "fA", "Album A", "root", folderMime, {} },
        { "fCD2", "CD2", "fA", folderMime, {} },
        { "fOut", "Ailleurs", "root", folderMime, {} },
        { "a1", "01 - Premier.wav", "fA", "audio/wav", wavWithInfo (tmp.getChildFile ("a1.wav"), "Premier", "Artiste", "Album reel", 1) },
        { "a2", "02 Sans tags.wav", "fA", "audio/wav", wavWithInfo (tmp.getChildFile ("a2.wav"), {}, {}, {}, 2) },
        { "cv", "cover.png", "fA", "image/png", cover },
        { "a3", "03 - Troisième.wav", "fCD2", "audio/wav", wavWithInfo (tmp.getChildFile ("a3.wav"), "Troisieme", "Artiste", "Album reel", 3) },
        { "cue", "disque.cue", "fCD2", "text/plain", {} },
        { "iso", "sacd.iso", "fCD2", "application/octet-stream", {} },
        { "txt", "notes.txt", "fCD2", "text/plain", {} },
        { "b1", "dehors.wav", "fOut", "audio/wav", wavWithInfo (tmp.getChildFile ("b1.wav"), "Dehors", "X", "Y", 4) },
    };
    files[7].data.append ("REM", 3);
    files[8].data.append ("SACD", 4);
    juce::String changesBody;
    std::atomic<int> missingAllDrives { 0 }, media { 0 }, coverAuth { 0 }, fail429 { 1 }, listFail { 0 };
    std::atomic<bool> expired { false };
    std::atomic<int> revoked { 0 };

    nxtest::MockHttpServer drive ([&] (const nx::RemoteServer::Request& req)
    {
        if (req.path == "/token")
            return nxtest::FakeResponse::json (200, R"({"access_token":"ya29.fresh-access-token","expires_in":3599})");
        if (req.path == "/revoke") { ++revoked; return nxtest::FakeResponse::json (200, "{}"); }
        if (! req.headers["authorization"].startsWith ("Bearer ya29.")) return nxtest::FakeResponse::json (401, "{}");
        const bool needsAll = req.path.startsWith ("/drive/v3/files") || req.path.startsWith ("/drive/v3/changes");
        if (needsAll && req.params["supportsAllDrives"] != "true") ++missingAllDrives;
        if ((req.path == "/drive/v3/files" || req.path == "/drive/v3/changes") && req.params["includeItemsFromAllDrives"] != "true") ++missingAllDrives;
        std::lock_guard<std::mutex> l (lock);
        if (req.path == "/drive/v3/files")
        {
            if (fail429.load() > 0) { --fail429; return nxtest::FakeResponse::json (429, R"({"error":{"errors":[{"reason":"rateLimitExceeded"}]}})"); }
            if (listFail.load() > 0) { --listFail; return nxtest::FakeResponse::json (500, "{}"); }
            const auto q = req.params["q"];
            const auto parent = q.fromFirstOccurrenceOf ("'", false, false).upToFirstOccurrenceOf ("'", false, false);
            juce::StringArray matching;
            for (auto& f : files) if (f.parent == parent) matching.add (fileJson (f));
            const int from = req.params["pageToken"].getIntValue(), pageSize = 2;          // small pages: paging exercised
            juce::StringArray page;
            for (int i = from; i < juce::jmin (matching.size(), from + pageSize); ++i) page.add (matching[i]);
            juce::String body = "{\"files\":[" + page.joinIntoString (",") + "]";
            if (from + pageSize < matching.size()) body << ",\"nextPageToken\":\"" << (from + pageSize) << "\"";
            return nxtest::FakeResponse::json (200, body + "}");
        }
        if (req.path == "/drive/v3/changes/startPageToken") return nxtest::FakeResponse::json (200, R"({"startPageToken":"100"})");
        if (req.path == "/drive/v3/changes")
            return expired.load() ? nxtest::FakeResponse::json (400, R"({"error":{"errors":[{"reason":"invalid","location":"pageToken"}]}})")
                                  : nxtest::FakeResponse::json (200, changesBody);
        if (req.path.startsWith ("/drive/v3/files/") && req.params["alt"] == "media")
        {
            const auto id = req.path.fromLastOccurrenceOf ("/", false, false);
            for (auto& f : files)
                if (f.id == id)
                {
                    if (id == "cv") ++coverAuth; else ++media;
                    return nxtest::rangeResponse (f.data, req.headers["range"], true);
                }
        }
        return nxtest::FakeResponse::json (404, "{}");
    });

    nx::GoogleEndpoints ep;
    ep.token = drive.base() + "/token";
    ep.revoke = drive.base() + "/revoke";
    ep.drive = drive.base() + "/drive/v3";
    nx::CredentialStore creds (tmp.getChildFile ("accounts.json"));
    creds.set ("gdrive", "client_id", "cid");
    creds.set ("gdrive", "client_secret", "GOCSPX-x");
    creds.set ("gdrive", "refresh_token", "1//r");
    creds.set ("gdrive", "access_token", "ya29.first-access-token");
    creds.set ("gdrive", "expires_at", juce::String (juce::Time::currentTimeMillis() + 3600000));
    nx::Library lib;
    juce::String err;
    lib.openInMemory (tmp.getChildFile ("lib"), err);
    nx::GoogleDriveProvider gd (creds, tmp.getChildFile ("cache"), ep);
    gd.retryMs = { 5, 10, 20, 40 };
    gd.setFolders ({ { "fA", "Album A" } });

    t.check (nx::GoogleDriveProvider::isIndexable ("x.flac") && nx::GoogleDriveProvider::isIndexable ("x.DSF") && nx::GoogleDriveProvider::isIndexable ("x.opus")
                 && ! nx::GoogleDriveProvider::isIndexable ("x.iso") && ! nx::GoogleDriveProvider::isIndexable ("x.cue") && ! nx::GoogleDriveProvider::isIndexable ("cover.jpg"),
             "formats indexés : tous les formats audio, sauf .iso SACD et .cue"_t);

    // 1. full sync
    const bool ok = gd.sync (lib);
    auto rows = lib.getTracks ("title", 100, "gdrive");
    auto find = [&] (const juce::String& id) { for (auto& r : rows) if (r.externalId == id) return std::optional<nx::TrackInfo> (r); return std::optional<nx::TrackInfo>(); };
    const auto r1 = find ("a1"), r2 = find ("a2"), r3 = find ("a3");
    t.check (ok && rows.size() == 3 && r1 && r2 && r3 && ! find ("b1"), "3 pistes indexées (sous-dossier compris), rien hors de la sélection ("_t + juce::String ((int) rows.size()) + ")");
    t.check (r1 && r1->title == "Premier" && r1->artist == "Artiste" && r1->album == "Album reel" && r1->sampleRate == 96000.0 && r1->bitsPerSample == 24
                 && std::abs (r1->duration - 1.0) < 0.01 && r1->uri.startsWith ("gdrive:a1/") && r1->source == "gdrive",
             "tags et format lus par requêtes Range (WAV 24/96, 1 s)"_t);
    t.check (r2 && r2->title == "02 Sans tags" && r2->album == "Album A" && r2->artworkKey.isNotEmpty() && coverAuth.load() == 1,
             "sans tags : titre du nom de fichier, album du dossier ; cover.png téléchargée avec le jeton, une seule fois"_t);
    t.check (missingAllDrives.load() == 0, "supportsAllDrives et includeItemsFromAllDrives sur chaque requête (Drive partagés)"_t);
    t.check (gd.getProgress().phase.load() == 3 && gd.getProgress().found.load() == 3 && gd.getProgress().done.load() == 3, "progression : 3 trouvées, 3 lues, terminé"_t);
    t.check (fail429.load() == 0, "429 du listage : nouvel essai après une pause"_t);

    // 2. a second full sync: nothing changed, no audio read
    const int mediaBefore = media.load();
    gd.fullSync (lib);
    t.check (media.load() == mediaBefore && lib.countTracks ("gdrive") == 3 && gd.getProgress().skipped.load() == 3, "resynchronisation sans changement : aucune piste relue"_t);

    // 3. changes: a2 edited, a1 deleted, a4 added in CD2, a cue sheet added (ignored)
    {
        std::lock_guard<std::mutex> l (lock);
        files[4].data = wavWithInfo (tmp.getChildFile ("a2b.wav"), "Deux corrige", "Artiste", "Album reel", 5);
        files[4].modified += 60000;
        files.push_back ({ "a4", "04.wav", "fCD2", "audio/wav", wavWithInfo (tmp.getChildFile ("a4.wav"), "Quatre", "Artiste", "Album reel", 6) });
        files.erase (files.begin() + 3);       // a1
        FakeFile cue2 { "cue2", "autre.cue", "fCD2", "text/plain", {} };
        changesBody = "{\"newStartPageToken\":\"101\",\"changes\":[{\"fileId\":\"a1\",\"removed\":true},"
                      "{\"fileId\":\"a2\",\"file\":" + fileJson (files[3]) + "},"
                      "{\"fileId\":\"a4\",\"file\":" + fileJson (files.back()) + "},"
                      "{\"fileId\":\"cue2\",\"file\":" + fileJson (cue2) + "}]}";
    }
    const bool changed = gd.sync (lib);
    rows = lib.getTracks ("title", 100, "gdrive");
    const auto c2 = find ("a2");
    t.check (changed && rows.size() == 3 && ! find ("a1") && find ("a4") && c2 && c2->title == "Deux corrige" && creds.get ("gdrive", "page_token") == "101",
             "changements : piste modifiée relue, supprimée retirée, nouvelle ajoutée, .cue ignoré, jeton de page avancé"_t);

    // 4. a page token Google forgot: one full resync, no duplicate
    expired = true;
    const bool resynced = gd.sync (lib);
    t.check (resynced && lib.countTracks ("gdrive") == 3 && creds.get ("gdrive", "page_token") == "100", "jeton de page expiré : resynchronisation complète, sans doublon"_t);

    // 5. a listing that fails: nothing removed
    listFail = 1000;
    const bool failed = ! gd.fullSync (lib);
    listFail = 0;
    t.check (failed && lib.countTracks ("gdrive") == 3 && gd.getProgress().phase.load() == 4 && gd.getSyncError().isNotEmpty(),
             "listage en échec : aucune piste retirée, erreur affichée"_t);

    // 6. taken out of the library by hand: gone, and kept out by the syncs until put back; albums carry the Drive flag
    const auto albums = lib.getAlbums ("artist", 100, "gdrive");
    const bool flagged = ! albums.empty() && std::all_of (albums.begin(), albums.end(), [] (const nx::AlbumInfo& al) { return al.fromDrive && ! al.fromNas(); })
                         && lib.getAlbumsFiltered (nx::QualityFilter::Any, {}, "artist", 100, "local").empty();
    gd.excludeFromLibrary ({ "a3" }, lib);
    const bool out = lib.countTracks ("gdrive") == 2 && gd.fullSync (lib) && lib.countTracks ("gdrive") == 2 && gd.countExcluded() == 1;
    gd.restoreExcluded();
    const bool back = gd.sync (lib) && lib.countTracks ("gdrive") == 3 && gd.countExcluded() == 0;
    t.check (flagged && out && back, "retirer de la bibliothèque : morceau exclu des synchronisations, remis sur demande ; albums marqués Google Drive"_t);

    // 7. the same album on the disk and on Drive: two albums, never mixed; artists and genres filtered by source
    {
        nx::TrackInfo local;
        local.source = "local";
        local.externalId = local.uri = tmp.getChildFile ("Album reel/01.flac").getFullPathName();
        local.title = "Premier (disque)";
        local.artist = "Artiste";
        local.album = "Album reel";
        local.genre = "Jazz";
        lib.upsert (local);
        std::vector<nx::AlbumInfo> copies;
        for (auto& al : lib.getAlbums ("artist", 100)) if (al.title == "Album reel") copies.push_back (al);
        const auto driveCopy = std::find_if (copies.begin(), copies.end(), [] (const nx::AlbumInfo& al) { return al.group == "gdrive"; });
        const auto localCopy = std::find_if (copies.begin(), copies.end(), [] (const nx::AlbumInfo& al) { return al.group == "local"; });
        bool apart = copies.size() == 2 && driveCopy != copies.end() && localCopy != copies.end() && driveCopy->fromDrive && ! localCopy->fromDrive;
        if (apart)
        {
            const auto onDrive = lib.getAlbumTracks ("Artiste", "Album reel", "gdrive");
            const auto onDisk = lib.getAlbumTracks ("Artiste", "Album reel", "local");
            apart = onDisk.size() == 1 && onDisk[0].source == "local" && ! onDrive.empty()
                    && std::all_of (onDrive.begin(), onDrive.end(), [] (const nx::TrackInfo& tr) { return tr.source == "gdrive"; });
        }
        const bool filtered = lib.getGenres ("local").size() == 1 && lib.getGenres ("gdrive").empty()
                              && lib.getArtists (100, "local").size() == 1 && lib.getArtists (100, "upnp").empty();
        t.check (apart && filtered, "même album en local et sur Drive : deux albums distincts, pistes jamais mélangées ; artistes et genres filtrés par source"_t);
        lib.remove ("local", local.externalId);
    }

    // 8. disconnect: rows gone, cache emptied
    t.check (gd.getCache().usedBytes() > 0, "cache disque rempli par l'indexation"_t);
    gd.disconnect (lib, true);
    t.check (revoked.load() == 1 && lib.countTracks ("gdrive") == 0 && gd.getCache().usedBytes() == 0 && ! gd.isSignedIn() && gd.getFolders().empty(),
             "déconnexion : jeton révoqué chez Google, pistes Drive retirées, cache vidé, jetons et dossiers oubliés"_t);
}
