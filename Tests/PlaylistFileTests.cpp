// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Playlist files: M3U in Windows-1252 with relative paths and #EXTINF, M3U8 with absolute paths and file:// URLs,
// PLS; matched to the library (a file not indexed yet is added), the missing ones reported; export .m3u8 / .pls with
// relative or absolute paths and back again, accented names included.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/Library/PlaylistFiles.h"
#include "../Source/Library/LibraryScanner.h"

NX_TEST_SECTION (144, "Playlists M3U / M3U8 / PLS : import (relatif, absolu, Latin-1, UTF-8, introuvables), export aller-retour")
{
    auto root = t.tempDir.getChildFile ("pl144");
    auto music = root.getChildFile (juce::String::fromUTF8 ("Musique/Nora Vale - Lumière"));
    music.createDirectory();
    const auto pcm = nxtest::randomPcm (4410, 2, 16, 144);
    juce::StringArray names { juce::String::fromUTF8 ("01 Écho.wav"), "02 Night.wav", juce::String::fromUTF8 ("03 Déjà vu.wav") };
    for (auto& n : names) nxtest::writeWav (music.getChildFile (n), &pcm, nullptr, 2, 44100, 16, 16, false);
    nx::Library lib;
    juce::String err;
    lib.openInMemory (root.getChildFile ("art"), err);
    nx::LibraryScanner scanner (lib);
    scanner.scanFolderNow (music.getChildFile (names[0]).getParentDirectory());
    auto paths = [&] (juce::int64 id) { juce::StringArray s; for (auto& tr : lib.getPlaylistTracks (id)) s.add (juce::File (tr.uri).getFileName()); return s; };

    // 1. M3U, Windows-1252, relative paths (\ separators), #EXTINF, one missing entry, one URL
    {
        // the bytes as an old Windows tool wrote them: É = 0xC9, è = 0xE8, é = 0xE9, à = 0xE0
        const std::string text = "#EXTM3U\r\n#EXTINF:1,Nora Vale - \xc9" "cho\r\nMusique\\Nora Vale - Lumi\xe8re\\03 D\xe9j\xe0 vu.wav\r\n"
                                 "Musique/Nora Vale - Lumi\xe8re/01 \xc9" "cho.wav\r\nabsent/perdu.flac\r\nhttp://radio.example/stream\r\n";
        const auto f = root.getChildFile ("ancienne.m3u");
        f.replaceWithData (text.data(), text.size());
        const auto r = nx::playlistfile::importInto (lib, f, err);
        t.check (r.playlistId > 0 && r.found == 2 && r.missing.size() == 2 && paths (r.playlistId) == juce::StringArray { names[2], names[0] }
                     && r.missing[0] == "absent/perdu.flac",
                 "M3U en Windows-1252, chemins relatifs avec \\ : 2 morceaux retrouvés dans l'ordre, 2 introuvables signalés (fichier absent, URL) "_t + err);
    }
    // 2. M3U8 (UTF-8 BOM), absolute paths and a file:// URL; a file not in the library yet is added
    {
        auto extra = root.getChildFile (juce::String::fromUTF8 ("Hors bibliothèque.wav"));
        nxtest::writeWav (extra, &pcm, nullptr, 2, 44100, 16, 16, false);
        const auto text = juce::String ("#EXTM3U\n") + music.getChildFile (names[1]).getFullPathName() + "\n" + juce::URL (extra).toString (false) + "\n";
        juce::MemoryOutputStream o;
        o.write ("\xef\xbb\xbf", 3);
        o.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
        const auto f = root.getChildFile ("liste.m3u8");
        f.replaceWithData (o.getData(), o.getDataSize());
        const auto r = nx::playlistfile::importInto (lib, f, err);
        t.check (r.found == 2 && r.missing.isEmpty() && paths (r.playlistId) == juce::StringArray { names[1], extra.getFileName() } && lib.findTrack ("local", extra.getFullPathName()).has_value(),
                 "M3U8 UTF-8 (BOM), chemin absolu et URL file:// : retrouvés, le fichier hors bibliothèque y est ajouté"_t);
    }
    // 3. PLS
    {
        const auto f = root.getChildFile ("radio.pls");
        f.replaceWithText ("[playlist]\nFile1=" + music.getChildFile (names[0]).getFullPathName() + "\nTitle1=Echo\nLength1=1\nFile2=Musique/Nora Vale - "
                           + juce::String::fromUTF8 ("Lumière/02 Night.wav") + "\nNumberOfEntries=2\nVersion=2\n");
        const auto r = nx::playlistfile::importInto (lib, f, err);
        t.check (r.found == 2 && paths (r.playlistId) == juce::StringArray { names[0], names[1] }, "PLS : chemins absolu et relatif retrouvés"_t);
    }
    // 4. export .m3u8 / .pls, relative and absolute, then imported again: the same tracks in the same order
    {
        const auto id = lib.createPlaylist (juce::String::fromUTF8 ("Sélection"), "local");
        std::vector<juce::int64> ids;
        for (int i : { 2, 0, 1 }) ids.push_back (lib.findTrack ("local", music.getChildFile (names[i]).getFullPathName())->id);
        lib.setPlaylistTracks (id, ids);
        const juce::StringArray want { names[2], names[0], names[1] };
        bool all = true;
        juce::String report;
        auto exportDir = root.getChildFile ("Exports");
        exportDir.createDirectory();
        for (auto fmt : { nx::playlistfile::Format::M3U8, nx::playlistfile::Format::PLS })
            for (bool relative : { true, false })
            {
                const auto f = exportDir.getChildFile (juce::String::fromUTF8 ("Sélection") + (relative ? "_rel" : "_abs") + (fmt == nx::playlistfile::Format::PLS ? ".pls" : ".m3u8"));
                int skipped = 0;
                const bool written = nx::playlistfile::exportFrom (lib, id, f, fmt, relative, skipped);
                const auto text = f.loadFileAsString();
                const bool pathsAsAsked = relative ? text.contains (juce::String::fromUTF8 ("..")) && ! text.contains (root.getFullPathName())
                                                   : text.contains (music.getFullPathName());
                const auto back = nx::playlistfile::importInto (lib, f, err);
                const bool same = written && pathsAsAsked && back.found == 3 && paths (back.playlistId) == want && text.contains (juce::String::fromUTF8 ("Déjà vu"));
                report << f.getFileName() << (same ? " OK · " : " NON · ");
                all = all && same;
            }
        t.check (all, "export .m3u8 / .pls, chemins relatifs et absolus, accents : réimportés à l'identique "_t + report);
    }
}
