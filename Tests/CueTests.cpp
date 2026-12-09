// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Cue sheets: text in UTF-8 (BOM) and Windows-1252, directives, INDEX 00 / 01; an album image cut into tracks in the
// library without the image listed as well; gapless playback of the tracks into one DAC opening, bit-perfect to the
// image, a seek inside a track, the stop at the end of the track asked for; a sheet naming a missing file; sheets
// embedded in a WavPack (APEv2 Cuesheet) and in a FLAC (Vorbis CUESHEET text before the native block).
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/Audio/CueSheet.h"
#include "../Source/Library/Library.h"
#include "../Source/Library/LibraryScanner.h"
#include "../Source/Engine/PlaybackEngine.h"
#include "../Source/Output/CaptureBackend.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <wavpack.h>

namespace
{
    using nxtest::writeWav;
    using nxtest::randomPcm;

    // 3 tracks on a 44,1 kHz / 24-bit image of 6 s: 01 at 0, 02 at 2 s (its pregap from 1,8 s), 03 at 4 s
    const char* sheetText (const char* file)
    {
        static juce::String s;
        // fromUTF8: a juce::String built from a char* with bytes >= 0x80 does not read them as UTF-8
        s = juce::String::fromUTF8 ("REM GENRE Jazz\nREM DATE 2021\nREM DISCID 9B0A7F0C\nPERFORMER \"Nora Vale\"\nTITLE \"Lumi\xc3\xa8re d'hiver\"\nFILE \"") + file
            + juce::String::fromUTF8 ("\" WAVE\n  TRACK 01 AUDIO\n    TITLE \"Ouverture\"\n    INDEX 01 00:00:00\n"
              "  TRACK 02 AUDIO\n    TITLE \"\xc3\x89" "chos\"\n    PERFORMER \"Nora Vale & Ilan\"\n    INDEX 00 00:01:60\n    INDEX 01 00:02:00\n"
              "  TRACK 03 AUDIO\n    TITLE \"Final\"\n    INDEX 01 00:04:00\n");
        return s.toRawUTF8();
    }

    nx::PlayableItem item (const juce::String& uri)
    {
        nx::PlayableItem i;
        i.id = i.uri = uri;
        i.title = uri.fromLastOccurrenceOf ("=", false, false);
        return i;
    }

    /** The capture holds `ref` exactly, then only silence (the last device block is completed with zeros). */
    bool playedExactly (const std::vector<int32_t>& got, const std::vector<int32_t>& ref)
    {
        return got.size() >= ref.size() && got.size() < ref.size() + 2048 * 2 && std::equal (ref.begin(), ref.end(), got.begin())
               && std::all_of (got.begin() + (std::ptrdiff_t) ref.size(), got.end(), [] (int32_t v) { return v == 0; });
    }

    /** Plays the queue to its end on a virtual DAC, bit-perfect (no fades). */
    nx::CaptureBackend* play (std::unique_ptr<nx::PlaybackEngine>& engine, const std::vector<nx::PlayableItem>& queue, double seekTo = -1.0, size_t* mark = nullptr)
    {
        auto c = std::make_unique<nx::CaptureBackend>();
        auto* cap = c.get();
        engine = std::make_unique<nx::PlaybackEngine> (std::move (c));
        auto st = engine->getSettings();
        st.transitionFades = false;
        engine->setSettings (st);
        engine->setQueue (queue, 0, true);
        const auto t0 = juce::Time::getMillisecondCounter();
        int blocks = 0;
        while (juce::Time::getMillisecondCounter() - t0 < 30000)
        {
            engine->serviceMessageThread();
            if (engine->getState() == nx::PlaybackEngine::State::Stopped && blocks > 0) break;
            if (! cap->isRunning()) { juce::Thread::sleep (1); continue; }
            for (int w = 0; w < 2000 && engine->isDecoderBusy() && engine->getBufferedBytes() < (1u << 18); ++w) juce::Thread::sleep (1);
            cap->pump (1024);
            if (++blocks == 3 && seekTo >= 0.0) { engine->seek (seekTo); if (mark != nullptr) *mark = cap->capturedInt.size(); }
        }
        return cap;
    }

    /** A FLAC of the samples, with a CUESHEET block (positions) and, if given, a Vorbis comment block (text). */
    bool writeFlacWithCue (const juce::File& f, const std::vector<int32_t>& pcm16, const std::vector<juce::int64>& starts, juce::int64 total,
                           const juce::String& cueText)
    {
        juce::FlacAudioFormat flac;
        juce::MemoryBlock raw;
        {
            std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (new juce::MemoryOutputStream (raw, false), 44100.0, 2, 16, {}, 0));
            if (w == nullptr) return false;
            std::vector<int> l ((size_t) total), r ((size_t) total);
            for (juce::int64 i = 0; i < total; ++i) { l[(size_t) i] = (int) ((uint32_t) pcm16[(size_t) i * 2] << 16); r[(size_t) i] = (int) ((uint32_t) pcm16[(size_t) i * 2 + 1] << 16); }   // full 32-bit range
            const int* ch[] = { l.data(), r.data(), nullptr };
            w->write (ch, (int) total);
        }
        const auto* p = (const uint8_t*) raw.getData();
        if (raw.getSize() < 42 || std::memcmp (p, "fLaC", 4) != 0) return false;
        // STREAMINFO first (34 bytes): our blocks right after it, the rest as JUCE wrote it
        const bool streamInfoLast = (p[4] & 0x80) != 0;
        juce::MemoryOutputStream out;
        out.write ("fLaC", 4);
        out.writeByte ((char) (p[4] & 0x7f));
        out.write (p + 5, 3 + 34);
        auto block = [&] (int type, const juce::MemoryBlock& body, bool last)
        {
            out.writeByte ((char) (type | (last ? 0x80 : 0)));
            out.writeByte ((char) (body.getSize() >> 16)); out.writeByte ((char) (body.getSize() >> 8)); out.writeByte ((char) body.getSize());
            out.write (body.getData(), body.getSize());
        };
        juce::MemoryOutputStream cs;
        cs.writeRepeatedByte (0, 128 + 8 + 1 + 258);
        cs.writeByte ((char) (starts.size() + 1));
        for (size_t k = 0; k <= starts.size(); ++k)
        {
            const bool leadOut = k == starts.size();
            cs.writeInt64BigEndian (leadOut ? total : starts[k]);
            cs.writeByte ((char) (leadOut ? 170 : (int) k + 1));
            cs.writeRepeatedByte (0, 12 + 1 + 13);
            cs.writeByte ((char) (leadOut ? 0 : 1));
            if (! leadOut) { cs.writeInt64BigEndian (0); cs.writeByte (1); cs.writeRepeatedByte (0, 3); }
        }
        const bool withText = cueText.isNotEmpty();
        block (5, cs.getMemoryBlock(), streamInfoLast && ! withText);
        if (withText)
        {
            juce::MemoryOutputStream vc;
            vc.writeInt (4); vc.write ("Aura", 4); vc.writeInt (1);
            const auto entry = "CUESHEET=" + cueText;
            vc.writeInt ((int) entry.getNumBytesAsUTF8()); vc.write (entry.toRawUTF8(), entry.getNumBytesAsUTF8());
            block (4, vc.getMemoryBlock(), streamInfoLast);
        }
        out.write (p + 42, raw.getSize() - 42);
        return f.replaceWithData (out.getData(), out.getDataSize());
    }
}

NX_TEST_SECTION (143, "Feuilles CUE : UTF-8 / Windows-1252, INDEX 00 / 01, bibliothèque sans doublon, lecture gapless bit-perfect, recherche, CUE embarqués")
{
    auto dir = t.tempDir.getChildFile ("cue143");
    dir.getChildFile ("Album").createDirectory();
    const double rate = 44100.0;
    const int total = 6 * 44100;
    const auto image = randomPcm (total, 2, 24, 143);
    writeWav (dir.getChildFile ("Album/image.wav"), &image, nullptr, 2, rate, 24, 24, false);

    // 1. text: UTF-8 with a BOM, and the same sheet in Windows-1252 (é = 0xE9, the 0x80-0x9F range too)
    {
        juce::MemoryOutputStream bom;
        bom.write ("\xef\xbb\xbf", 3);
        bom.writeString (juce::String::fromUTF8 (sheetText ("image.wav")));
        dir.getChildFile ("Album/image.cue").replaceWithData (bom.getData(), bom.getDataSize() - 1);
        nx::cue::Sheet utf;
        juce::String err;
        const bool okUtf = nx::cue::readSheet (dir.getChildFile ("Album/image.cue"), utf, err);
        const auto latin = juce::String::fromUTF8 (sheetText ("image.wav")).replace (juce::String::fromUTF8 ("Final"), juce::String::fromUTF8 ("Final \xe2\x80\x94 coda"));
        juce::MemoryOutputStream cp;
        for (auto c : latin) cp.writeByte ((char) (c == 0x2014 ? 0x97 : (int) c));      // em dash: 0x97 in Windows-1252
        nx::cue::Sheet win;
        nx::cue::parse (nx::cue::decodeText (cp.getData(), cp.getDataSize()), dir.getChildFile ("Album"), win, err);
        t.check (okUtf && utf.title == juce::String::fromUTF8 ("Lumière d'hiver") && utf.performer == "Nora Vale" && utf.date == "2021" && utf.genre == "Jazz"
                     && utf.discId == "9B0A7F0C" && utf.tracks.size() == 3 && utf.tracks[1].title == juce::String::fromUTF8 ("Échos")
                     && utf.tracks[1].index00 == 1 * 75 + 60 && utf.tracks[1].index01 == 150 && utf.tracks[1].performer == "Nora Vale & Ilan"
                     && win.tracks.size() == 3 && win.title == utf.title && win.tracks[2].title == juce::String::fromUTF8 ("Final \xe2\x80\x94 coda"),
                 "CUE : UTF-8 avec BOM et Windows-1252 (é, tiret cadratin), PERFORMER / TITLE / REM DATE / GENRE / DISCID, INDEX 00 / 01 "_t + err);
    }

    // 2. library: 3 tracks from the sheet, the image not listed as a 6-second track of its own
    {
        nx::Library lib;
        juce::String err;
        lib.openInMemory (t.tempDir.getChildFile ("cue_lib"), err);
        nx::LibraryScanner scanner (lib);
        scanner.scanFolderNow (dir);
        const auto tracks = lib.getTracks ("title", 100);
        int fromCue = 0;
        bool imageListed = false, named = false;
        double d2 = 0.0;
        for (auto& tr : tracks)
        {
            if (tr.uri.contains (".cue#track=")) ++fromCue;
            if (tr.uri.endsWith ("image.wav")) imageListed = true;
            if (tr.trackNumber == 2) { named = tr.title == juce::String::fromUTF8 ("Échos") && tr.album == juce::String::fromUTF8 ("Lumière d'hiver")
                                                && tr.albumArtist == "Nora Vale" && tr.year == 2021 && tr.genre == "Jazz"; d2 = tr.duration; }
        }
        // a second scan changes nothing (no image coming back)
        scanner.scanFolderNow (dir);
        const auto again = lib.getTracks ("title", 100);
        t.check (fromCue == 3 && ! imageListed && named && std::abs (d2 - 2.0) < 1e-6 && again.size() == tracks.size(),
                 "bibliothèque : 3 pistes depuis la feuille (titres, album, artiste, année, genre ; piste 2 de 2,000 s avec le prégap de la 3), l'image n'apparaît pas en double"_t);
    }

    // 3. playback: the 3 tracks in a row = the image bit for bit, one DAC opening (gapless)
    const auto cueFile = dir.getChildFile ("Album/image.cue");
    {
        std::unique_ptr<nx::PlaybackEngine> engine;
        auto* cap = play (engine, { item (nx::cue::externalUri (cueFile, 1)), item (nx::cue::externalUri (cueFile, 2)), item (nx::cue::externalUri (cueFile, 3)) });
        const bool same = playedExactly (cap->capturedInt, image);
        t.check (same && cap->opens == 1, "lecture des 3 pistes : enchaînement gapless identique à l'image bit à bit, DAC ouvert une seule fois ("_t
                                               + juce::String ((int) cap->capturedInt.size() / 2) + " / " + juce::String (total) + " échantillons)");
    }
    // 4. a single track: stops at its end; a seek inside it lands on the right sample
    {
        std::unique_ptr<nx::PlaybackEngine> engine;
        auto* cap = play (engine, { item (nx::cue::externalUri (cueFile, 2)) });
        const size_t start2 = (size_t) 2 * 44100 * 2, len2 = (size_t) 2 * 44100 * 2;
        const bool exact = playedExactly (cap->capturedInt, std::vector<int32_t> (image.begin() + (std::ptrdiff_t) start2, image.begin() + (std::ptrdiff_t) (start2 + len2)));
        std::unique_ptr<nx::PlaybackEngine> e2;
        size_t mark = 0;
        auto* c2 = play (e2, { item (nx::cue::externalUri (cueFile, 3)) }, 1.0, &mark);
        const size_t at = (size_t) 5 * 44100 * 2;                          // track 3 starts at 4 s: + 1 s
        const auto& got = c2->capturedInt;
        size_t from = mark;
        while (from + 1 < got.size() && got[from] == 0 && got[from + 1] == 0) from += 2;     // the silence of the seek
        bool seeked = got.size() >= from + 200;
        for (size_t i = 0; seeked && i < 200; ++i) seeked = got[from + i] == image[at + i];
        t.check (exact && seeked, "une piste seule : arrêt net à sa fin (2,000 s exactement) ; recherche à 1 s dans la piste 3 : l'échantillon de 5 s de l'image"_t);
    }

    // 5. a sheet naming a missing file: ignored, its image (none here) and nothing else broken
    {
        auto other = dir.getChildFile ("Autre");
        other.createDirectory();
        writeWav (other.getChildFile ("live.wav"), &image, nullptr, 2, rate, 24, 24, false);
        other.getChildFile ("live.cue").replaceWithText (juce::String::fromUTF8 (sheetText ("absent.flac")));
        nx::cue::Sheet s;
        juce::String err;
        const bool refused = ! nx::cue::readSheet (other.getChildFile ("live.cue"), s, err);
        nx::Library lib;
        lib.openInMemory (t.tempDir.getChildFile ("cue_lib2"), err);
        nx::LibraryScanner scanner (lib);
        scanner.scanFolderNow (other);
        const auto tracks = lib.getTracks ("title", 100);
        juce::String dummy;
        nx::cue::Location loc;
        const bool noResolve = ! nx::cue::resolve (nx::cue::externalUri (other.getChildFile ("live.cue"), 1), loc, dummy);
        t.check (refused && tracks.size() == 1 && tracks[0].uri.endsWith ("live.wav") && noResolve,
                 "feuille CUE dont le fichier est absent : ignorée (« "_t + err + " »), le WAV voisin reste une piste normale");
    }

    // 6. embedded sheets: WavPack (APEv2 "Cuesheet") and FLAC (Vorbis CUESHEET text wins over the native block);
    //    an external .cue naming the same FLAC takes over (no duplicate, distinct addresses)
    {
        auto emb = dir.getChildFile ("Embarque");
        emb.createDirectory();
        // WavPack: 16 bits, the sheet in its APEv2 tag
        std::vector<int32_t> pcm16 ((size_t) total * 2);
        for (size_t i = 0; i < pcm16.size(); ++i) pcm16[i] = image[i] >> 16;
        struct Out { juce::MemoryOutputStream wv; static int block (void* id, void* d, int32_t n) { return static_cast<juce::MemoryOutputStream*> (id)->write (d, (size_t) n) ? 1 : 0; } } o;
        auto* ctx = WavpackOpenFileOutput (&Out::block, &o.wv, nullptr);
        WavpackConfig c {};
        c.num_channels = 2; c.bytes_per_sample = 2; c.bits_per_sample = 16; c.sample_rate = 44100; c.channel_mask = 3;
        auto copy = pcm16;
        const auto sheet = juce::String::fromUTF8 (sheetText ("ignored.wav"));
        bool wvOk = WavpackSetConfiguration64 (ctx, &c, total, nullptr) && WavpackPackInit (ctx) && WavpackPackSamples (ctx, copy.data(), (uint32_t) total)
                    && WavpackFlushSamples (ctx) && WavpackAppendTagItem (ctx, "Cuesheet", sheet.toRawUTF8(), (int) sheet.getNumBytesAsUTF8()) && WavpackWriteTag (ctx);
        WavpackCloseFile (ctx);
        wvOk = wvOk && emb.getChildFile ("album.wv").replaceWithData (o.wv.getData(), o.wv.getDataSize());
        // FLAC: the native block (positions) + the text tag with other titles: the text must win
        const auto text = sheet.replace ("Ouverture", "Prologue");
        const bool flacOk = writeFlacWithCue (emb.getChildFile ("disque.flac"), pcm16, { 0, 2 * 44100, 4 * 44100 }, total, text);
        nx::cue::Sheet blockOnly;
        const bool blockOk = writeFlacWithCue (emb.getChildFile ("bloc.flac"), pcm16, { 0, 2 * 44100, 4 * 44100 }, total, {})
                             && nx::cue::readEmbedded (emb.getChildFile ("bloc.flac"), blockOnly) && blockOnly.inSamples && blockOnly.tracks.size() == 3
                             && blockOnly.tracks[2].index01 == 4 * 44100;
        nx::Library lib;
        juce::String err;
        lib.openInMemory (t.tempDir.getChildFile ("cue_lib3"), err);
        nx::LibraryScanner scanner (lib);
        scanner.scanFolderNow (emb);
        int wv = 0, fl = 0, bloc = 0, plain = 0;
        bool prologue = false;
        for (auto& tr : lib.getTracks ("title", 100))
        {
            if (tr.uri.contains ("album.wv#cuetrack=")) ++wv;
            else if (tr.uri.contains ("disque.flac#cuetrack=")) { ++fl; prologue = prologue || tr.title == "Prologue"; }
            else if (tr.uri.contains ("bloc.flac#cuetrack=")) ++bloc;
            else ++plain;
        }
        // the embedded FLAC track 2 plays its 2 s exactly (16-bit image, left-justified)
        std::unique_ptr<nx::PlaybackEngine> engine;
        auto* cap = play (engine, { item (nx::cue::embeddedUri (emb.getChildFile ("disque.flac"), 2)) });
        std::vector<int32_t> want ((size_t) 2 * 44100 * 2);
        for (size_t i = 0; i < want.size(); ++i) want[i] = (int32_t) ((uint32_t) pcm16[(size_t) 2 * 44100 * 2 + i] << 16);
        const bool exact = playedExactly (cap->capturedInt, want);
        // an external sheet for the same FLAC: it takes over, the embedded addresses go
        emb.getChildFile ("disque.cue").replaceWithText (juce::String::fromUTF8 (sheetText ("disque.flac")));
        emb.getChildFile ("disque.cue").setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5));
        scanner.scanFolderNow (emb);
        int external = 0, embeddedLeft = 0;
        for (auto& tr : lib.getTracks ("title", 100))
        {
            if (tr.uri.contains ("disque.cue#track=")) ++external;
            if (tr.uri.contains ("disque.flac#cuetrack=")) ++embeddedLeft;
        }
        t.check (wvOk && flacOk && blockOk && wv == 3 && fl == 3 && prologue && bloc == 3 && plain == 0 && exact && external == 3 && embeddedLeft == 0,
                 "CUE embarqués : WavPack (APEv2) et FLAC (texte CUESHEET prioritaire sur le bloc natif, bloc seul en repli), lecture exacte ; un .cue externe prend le relais sans doublon ["_t
                     + juce::String (wv) + juce::String (fl) + juce::String (bloc) + juce::String (plain) + juce::String ((int) prologue) + juce::String ((int) exact)
                     + juce::String (external) + juce::String (embeddedLeft) + "]");
    }
}
