// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// WavPack and Opus. The test files are encoded here with the same libraries' encoders (libwavpack, libopus + libogg):
// WavPack 16 / 24 / 32 bits, 32-bit float, 8 channels at DXD, hybrid with and without its .wvc, DSD64 / DSD256 bit for
// bit; Opus pre-skip and end trimming to the sample, header gain applied once, channel order, R128 tags; APEv2 and
// OpusTags metadata with the cover.
#include "TestFramework.h"
#include "../Source/Audio/AudioDecoder.h"
#include "../Source/Audio/WavPackDecoder.h"
#include "../Source/Audio/OpusFileDecoder.h"
#include "../Source/Library/TagReader.h"
#include <wavpack.h>
#include <opus.h>
#include <opus_multistream.h>
#include <ogg/ogg.h>
#include <random>

namespace
{
    struct WvOut
    {
        juce::MemoryOutputStream wv, wvc;
        static int block (void* id, void* data, int32_t n) { return static_cast<juce::MemoryOutputStream*> (id)->write (data, (size_t) n) ? 1 : 0; }
    };

    struct WvSpec
    {
        int channels = 2, bytes = 3, bits = 24, rate = 96000;
        bool isFloat = false, hybrid = false, dsd = false;
        std::vector<std::pair<juce::String, juce::String>> tags;
        juce::MemoryBlock cover;
    };

    /** Encodes right-justified samples (DSD: one byte per sample word) to <file>.wv (+ .wvc when hybrid). */
    bool writeWavPack (const juce::File& file, const std::vector<int32_t>& samples, const WvSpec& spec)
    {
        WvOut out;
        auto* ctx = WavpackOpenFileOutput (&WvOut::block, &out.wv, spec.hybrid ? &out.wvc : nullptr);
        WavpackConfig c {};
        c.num_channels = spec.channels;
        c.bytes_per_sample = spec.bytes;
        c.bits_per_sample = spec.bits;
        c.sample_rate = spec.rate;
        c.channel_mask = spec.channels == 8 ? 0x63F : spec.channels == 6 ? 0x3F : spec.channels == 1 ? 4 : 3;
        if (spec.isFloat) c.float_norm_exp = 127;
        if (spec.dsd) c.qmode = QMODE_DSD_MSB_FIRST;
        if (spec.hybrid) { c.flags |= CONFIG_HYBRID_FLAG | CONFIG_CREATE_WVC; c.bitrate = 3.0f; }
        const auto frames = (int64_t) samples.size() / spec.channels;
        bool ok = ctx != nullptr && WavpackSetConfiguration64 (ctx, &c, frames, nullptr) && WavpackPackInit (ctx);
        auto copy = samples;
        ok = ok && WavpackPackSamples (ctx, copy.data(), (uint32_t) frames) && WavpackFlushSamples (ctx);
        for (auto& [k, v] : spec.tags) ok = ok && WavpackAppendTagItem (ctx, k.toRawUTF8(), v.toRawUTF8(), (int) strlen (v.toRawUTF8()));
        if (spec.cover.getSize() > 0)
        {
            juce::MemoryBlock item ("cover.jpg", 10);
            item.append (spec.cover.getData(), spec.cover.getSize());
            ok = ok && WavpackAppendBinaryTagItem (ctx, "Cover Art (Front)", (const char*) item.getData(), (int) item.getSize());
        }
        if (! spec.tags.empty() || spec.cover.getSize() > 0) ok = ok && WavpackWriteTag (ctx);
        if (ctx != nullptr) WavpackCloseFile (ctx);
        ok = ok && file.replaceWithData (out.wv.getData(), out.wv.getDataSize());
        if (spec.hybrid) ok = ok && file.withFileExtension ("wvc").replaceWithData (out.wvc.getData(), out.wvc.getDataSize());
        return ok;
    }

    /** An .opus file: 20 ms frames, `gainQ8` in the header, OpusTags comments; returns the pre-skip. */
    int writeOpus (const juce::File& file, const std::vector<float>& pcm48k, int channels, int gainQ8, const juce::StringArray& comments)
    {
        int err = 0;
        const int family = channels > 2 ? 1 : 0;
        int streams = 1, coupled = channels - 1;
        unsigned char mapping[8] { 0, 1, 2, 3, 4, 5, 6, 7 };
        OpusMSEncoder* enc = family == 0 ? opus_multistream_encoder_create (48000, channels, 1, channels - 1, mapping, OPUS_APPLICATION_AUDIO, &err)
                                         : opus_multistream_surround_encoder_create (48000, channels, 1, &streams, &coupled, mapping, OPUS_APPLICATION_AUDIO, &err);
        if (enc == nullptr) return -1;
        opus_multistream_encoder_ctl (enc, OPUS_SET_BITRATE (96000 * channels));
        opus_int32 lookahead = 0;
        opus_multistream_encoder_ctl (enc, OPUS_GET_LOOKAHEAD (&lookahead));
        ogg_stream_state os;
        ogg_stream_init (&os, 1234);
        juce::MemoryOutputStream out;
        auto flush = [&] (bool force)
        {
            ogg_page pg;
            while (force ? ogg_stream_flush (&os, &pg) : ogg_stream_pageout (&os, &pg))
            {
                out.write (pg.header, (size_t) pg.header_len);
                out.write (pg.body, (size_t) pg.body_len);
            }
        };
        // OpusHead (RFC 7845)
        juce::MemoryOutputStream head;
        head.write ("OpusHead", 8); head.writeByte (1); head.writeByte ((char) channels); head.writeShort ((short) lookahead);
        head.writeInt (48000); head.writeShort ((short) gainQ8); head.writeByte ((char) family);
        if (family == 1) { head.writeByte ((char) streams); head.writeByte ((char) coupled); head.write (mapping, (size_t) channels); }
        ogg_packet p {};
        p.packet = (unsigned char*) head.getData(); p.bytes = (long) head.getDataSize(); p.b_o_s = 1; p.packetno = 0;
        ogg_stream_packetin (&os, &p);
        flush (true);
        juce::MemoryOutputStream tags;
        tags.write ("OpusTags", 8); tags.writeInt (4); tags.write ("Aura", 4); tags.writeInt (comments.size());
        for (auto& c : comments) { tags.writeInt ((int) c.getNumBytesAsUTF8()); tags.write (c.toRawUTF8(), c.getNumBytesAsUTF8()); }
        p = {}; p.packet = (unsigned char*) tags.getData(); p.bytes = (long) tags.getDataSize(); p.packetno = 1;
        ogg_stream_packetin (&os, &p);
        flush (true);
        const int frame = 960;
        const int total = (int) pcm48k.size() / channels;
        std::vector<float> buf ((size_t) frame * (size_t) channels);
        unsigned char packet[4000];
        int64_t packetNo = 2;
        for (int at = 0; at < total + lookahead; at += frame)
        {
            for (int i = 0; i < frame * channels; ++i)
            {
                const auto src = (size_t) at * (size_t) channels + (size_t) i;
                buf[(size_t) i] = src < pcm48k.size() ? pcm48k[src] : 0.0f;
            }
            const int n = opus_multistream_encode_float (enc, buf.data(), frame, packet, (opus_int32) sizeof (packet));
            const bool last = at + frame >= total + lookahead;
            p = {}; p.packet = packet; p.bytes = n; p.packetno = packetNo++;
            p.granulepos = last ? (ogg_int64_t) (lookahead + total) : (ogg_int64_t) (at + frame);    // the end trimmed exactly
            p.e_o_s = last ? 1 : 0;
            ogg_stream_packetin (&os, &p);
            flush (false);
        }
        flush (true);
        ogg_stream_clear (&os);
        opus_multistream_encoder_destroy (enc);
        return file.replaceWithData (out.getData(), out.getDataSize()) ? lookahead : -1;
    }

    std::vector<int32_t> randomInts (size_t n, int bits, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::vector<int32_t> v (n);
        const int64_t span = (int64_t) 1 << bits;
        for (auto& s : v) s = (int32_t) ((int64_t) (rng() % (uint64_t) span) - span / 2);
        return v;
    }

    std::unique_ptr<nx::AudioDecoder> open (const juce::File& f, juce::String& e) { return nx::openDecoder (f, e); }
}

NX_TEST_SECTION (142, "WavPack (PCM, flottant, hybride .wvc, DSD) et Opus (pre-skip, gain, R128) : décodage, tags APEv2 / OpusTags")
{
    auto dir = t.tempDir.getChildFile ("codecs142");
    dir.createDirectory();
    juce::String e;

    // 1. integer PCM, bit for bit: 16 bits / 44,1 kHz stereo, 24 bits / DXD 8 channels, 32 bits / 192 kHz
    {
        struct Case { int bits, bytes, channels, rate; } cases[] = { { 16, 2, 2, 44100 }, { 24, 3, 8, 352800 }, { 32, 4, 2, 192000 } };
        juce::String report;
        bool all = true;
        for (auto& c : cases)
        {
            const auto src = randomInts ((size_t) 20000 * c.channels, c.bits, (unsigned) c.bits);
            WvSpec spec; spec.channels = c.channels; spec.bits = c.bits; spec.bytes = c.bytes; spec.rate = c.rate;
            const auto f = dir.getChildFile ("pcm" + juce::String (c.bits) + ".wv");
            bool ok = writeWavPack (f, src, spec);
            auto d = open (f, e);
            ok = ok && d != nullptr && d->getFormat().kind == nx::SampleKind::PcmInt && d->getFormat().numChannels == c.channels
                 && d->getFormat().sampleRate == c.rate && d->getFormat().bitsPerSample == c.bits && d->getLength() == 20000 && ! d->getFormat().lossy;
            if (ok)
            {
                std::vector<int32_t> got (src.size());
                int done = 0;
                while (done < 20000) { const int n = d->readInt (got.data() + (size_t) done * c.channels, 4096); if (n <= 0) break; done += n; }
                ok = done == 20000;
                for (size_t i = 0; ok && i < src.size(); ++i) ok = got[i] == (int32_t) ((uint32_t) src[i] << (32 - c.bytes * 8));
                // a seek lands on the exact sample
                ok = ok && d->seek (12345);
                int32_t one[8];
                ok = ok && d->readInt (one, 1) == 1 && one[0] == (int32_t) ((uint32_t) src[(size_t) 12345 * c.channels] << (32 - c.bytes * 8));
            }
            report << c.bits << " bits " << c.channels << " can. " << (c.rate / 1000.0) << " kHz : " << (ok ? "OK" : "NON") << " · ";
            all = all && ok;
        }
        t.check (all, "WavPack PCM entier décodé bit à bit (int32 justifié à gauche) et recherche exacte : "_t + report + e);
    }

    // 2. 32-bit float and hybrid: lossy alone, lossless with its .wvc next to it
    {
        std::vector<int32_t> fl ((size_t) 8000 * 2);
        std::vector<float> ref (fl.size());
        for (size_t i = 0; i < fl.size(); ++i) { ref[i] = (float) (0.7 * std::sin (0.01 * (double) i)); std::memcpy (&fl[i], &ref[i], 4); }
        WvSpec fs; fs.bits = 32; fs.bytes = 4; fs.isFloat = true; fs.rate = 96000;
        const auto ff = dir.getChildFile ("float.wv");
        bool floatOk = writeWavPack (ff, fl, fs);
        auto fd = open (ff, e);
        floatOk = floatOk && fd != nullptr && fd->getFormat().kind == nx::SampleKind::PcmFloat;
        if (floatOk)
        {
            std::vector<double> got (fl.size());
            floatOk = fd->readDouble (got.data(), 8000) == 8000;
            for (size_t i = 0; floatOk && i < ref.size(); ++i) floatOk = got[i] == (double) ref[i];
        }
        const auto src = randomInts ((size_t) 30000 * 2, 16, 7);
        std::vector<int32_t> smooth (src.size());
        for (size_t i = 0; i < src.size(); ++i) smooth[i] = (int32_t) (12000.0 * std::sin (0.003 * (double) (i / 2))) + src[i] / 64;
        WvSpec hs; hs.bits = 16; hs.bytes = 2; hs.rate = 44100; hs.hybrid = true;
        const auto hf = dir.getChildFile ("hybride.wv");
        bool hybridOk = writeWavPack (hf, smooth, hs) && hf.withFileExtension ("wvc").existsAsFile();
        auto exact = [&] (nx::AudioDecoder& d)
        {
            std::vector<int32_t> got (smooth.size());
            if (d.readInt (got.data(), 30000) != 30000) return false;
            for (size_t i = 0; i < smooth.size(); ++i) if (got[i] != (int32_t) ((uint32_t) smooth[i] << 16)) return false;
            return true;
        };
        auto withWvc = open (hf, e);
        const bool lossless = hybridOk && withWvc != nullptr && ! withWvc->getFormat().lossy && exact (*withWvc);
        hf.withFileExtension ("wvc").moveFileTo (dir.getChildFile ("ailleurs.wvc"));
        auto alone = open (hf, e);
        const bool lossyAlone = alone != nullptr && alone->getFormat().lossy && ! exact (*alone);
        t.check (floatOk && lossless && lossyAlone, "WavPack flottant 32 bits exact ; hybride : sans perte avec son .wvc, avec pertes (et dit) sans lui ["_t
                     + juce::String ((int) floatOk) + juce::String ((int) lossless) + juce::String ((int) lossyAlone) + "] " + e);
    }

    // 3. DSD-in-WavPack: DSD64 stereo and DSD256 5.1 come back as the same DSD bytes (no PCM on the way)
    {
        bool ok = true;
        juce::String report;
        for (auto [multiple, channels] : { std::pair<int, int> { 64, 2 }, std::pair<int, int> { 256, 6 } })
        {
            std::mt19937 rng ((unsigned) multiple);
            std::vector<int32_t> bytes ((size_t) 40000 * channels);
            for (auto& b : bytes) b = (int32_t) (rng() & 0xff);
            WvSpec ds; ds.dsd = true; ds.bits = 8; ds.bytes = 1; ds.channels = channels; ds.rate = 44100 * multiple / 8;
            const auto f = dir.getChildFile ("dsd" + juce::String (multiple) + ".wv");
            bool one = writeWavPack (f, bytes, ds);
            auto d = open (f, e);
            one = one && d != nullptr && d->getFormat().isDsd() && d->getFormat().sampleRate == 44100.0 * multiple && d->getLength() == 40000
                  && d->getFormat().numChannels == channels;
            if (one)
            {
                std::vector<uint8_t> got (bytes.size());
                int done = 0;
                while (done < 40000) { const int n = d->readDsd (got.data() + (size_t) done * channels, 4096); if (n <= 0) break; done += n; }
                one = done == 40000;
                for (size_t i = 0; one && i < bytes.size(); ++i) one = got[i] == (uint8_t) bytes[i];
            }
            report << "DSD" << multiple << " " << channels << " can. : " << (one ? "OK" : "NON") << " · ";
            ok = ok && one;
        }
        t.check (ok, "DSD dans WavPack : octets DSD identiques au flux d'origine, sans passage par le PCM : "_t + report + e);
    }

    // 4. APEv2 tags: title, track n/total, album artist, ReplayGain, the front cover
    {
        WvSpec ts; ts.bits = 16; ts.bytes = 2; ts.rate = 44100;
        ts.tags = { { "Title", juce::String::fromUTF8 ("Lumière") }, { "Artist", "Nora Vale" }, { "Album Artist", "Nora Vale" }, { "Track", "3/12" },
                    { "Year", "2019-05-01" }, { "REPLAYGAIN_TRACK_GAIN", "-6.50 dB" }, { "REPLAYGAIN_TRACK_PEAK", "0.988" } };
        ts.cover.append ("\xff\xd8\xff\xe0JPEGDATA", 12);
        const auto f = dir.getChildFile ("tags.wv");
        const bool written = writeWavPack (f, randomInts (2000, 16, 3), ts);
        nx::TagData tags;
        nx::readTags (f, tags);
        t.check (written && tags.get ("title") == juce::String::fromUTF8 ("Lumière") && tags.getInt ("tracknumber") == 3 && tags.get ("albumartist") == "Nora Vale"
                     && tags.get ("year") == "2019" && tags.get ("replaygain_track_gain") == "-6.50 dB" && tags.picture.getSize() == 12,
                 "WavPack : tags APEv2 (titre accentué, piste 3/12, artiste de l'album, année, ReplayGain) et pochette lus"_t);
    }

    // 5. Opus: length to the sample (pre-skip and end trimming), the music where it should be, header gain applied once
    {
        const int n = 48000;                                             // 1 s
        std::vector<float> pcm ((size_t) n * 2);
        for (int i = 0; i < n; ++i) pcm[(size_t) i * 2] = pcm[(size_t) i * 2 + 1] = (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0));
        const auto f0 = dir.getChildFile ("sinus.opus"), f6 = dir.getChildFile ("sinus+6dB.opus");
        const int preskip = writeOpus (f0, pcm, 2, 0, { "TITLE=Sinus", "R128_TRACK_GAIN=-256", "R128_ALBUM_GAIN=512" });
        writeOpus (f6, pcm, 2, 6 * 256, { "TITLE=Sinus" });
        auto d0 = open (f0, e);
        auto d6 = open (f6, e);
        auto rms = [] (nx::AudioDecoder& d, double& aligned)
        {
            std::vector<double> x ((size_t) d.getLength() * 2);
            const int got = d.readDouble (x.data(), (int) d.getLength());
            double s = 0.0, dot = 0.0, ref = 0.0;
            for (int i = 4800; i < got - 4800; ++i)
            {
                const double r = 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0);
                s += x[(size_t) i * 2] * x[(size_t) i * 2];
                dot += x[(size_t) i * 2] * r;
                ref += r * r;
            }
            aligned = dot / std::sqrt (s * ref);                          // 1 = in phase: no offset left by the pre-skip
            return std::sqrt (s / (got - 9600));
        };
        double a0 = 0.0, a6 = 0.0;
        const bool opened = preskip > 0 && d0 != nullptr && d6 != nullptr && d0->getFormat().sampleRate == 48000.0 && d0->getFormat().lossy;
        const bool exactLength = opened && d0->getLength() == n && d6->getLength() == n;
        const double r0 = opened ? rms (*d0, a0) : 0.0, r6 = opened ? rms (*d6, a6) : 0.0;
        const double gainDb = 20.0 * std::log10 (r6 / juce::jmax (1e-9, r0));
        std::vector<juce::String> comments;
        juce::FileInputStream in (f0);
        nx::opus::readComments (in, comments);
        nx::TagData tags;
        nx::readTags (f0, tags);
        t.check (exactLength && a0 > 0.99 && std::abs (gainDb - 6.0) < 0.3 && tags.get ("title") == "Sinus" && tags.get ("r128_track_gain") == "-256",
                 "Opus : durée exacte à l'échantillon (pre-skip de "_t + juce::String (preskip) + " et fin retirés), musique en phase ("
                     + juce::String (a0, 4) + "), gain d'en-tête appliqué une seule fois (+" + juce::String (gainDb, 2) + " dB), OpusTags et R128 lus "
                     + juce::String ((int) comments.size()) + " " + e);
        // a seek to the sample
        bool seekOk = d0 != nullptr && d0->seek (24000);
        std::vector<double> two (4);
        seekOk = seekOk && d0->readDouble (two.data(), 2) == 2 && std::abs (two[0] - 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * 0.5)) < 0.02;
        t.check (seekOk, "Opus : recherche à l'échantillon près"_t);
    }

    // 6. Opus 5.1: channels in WAV order (L R C LFE Ls Rs) from Vorbis order
    {
        const int n = 24000;
        std::vector<float> pcm ((size_t) n * 6, 0.0f);
        // Vorbis order L C R Ls Rs LFE: a tone on C only (index 1) must come out on WAV index 2
        for (int i = 0; i < n; ++i) pcm[(size_t) i * 6 + 1] = (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 500.0 * i / 48000.0));
        const auto f = dir.getChildFile ("51.opus");
        writeOpus (f, pcm, 6, 0, {});
        auto d = open (f, e);
        std::vector<double> x ((size_t) n * 6);
        const int got = d != nullptr ? d->readDouble (x.data(), n) : 0;
        double energy[6] {};
        for (int i = 2400; i < got; ++i) for (int c = 0; c < 6; ++c) energy[c] += x[(size_t) i * 6 + c] * x[(size_t) i * 6 + c];
        int loudest = 0;
        for (int c = 1; c < 6; ++c) if (energy[c] > energy[loudest]) loudest = c;
        t.check (d != nullptr && d->getFormat().numChannels == 6 && loudest == 2, "Opus 5.1 : canaux remis dans l'ordre WAV (centre en 3e position)"_t);
    }
}
