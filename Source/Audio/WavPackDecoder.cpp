// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "WavPackDecoder.h"
#include "../Core/Text.h"
#include <wavpack.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace nx
{

namespace
{
    // libwavpack reads through these callbacks: any seekable juce::InputStream (a file, Memory Play, a NAS download)
    struct StreamIo
    {
        juce::InputStream* in = nullptr;
        int pushed = -1;                     // a byte given back by the parser
    };

    int32_t ioRead (void* id, void* data, int32_t n)
    {
        auto& s = *static_cast<StreamIo*> (id);
        int32_t done = 0;
        auto* d = static_cast<uint8_t*> (data);
        if (s.pushed >= 0 && n > 0) { *d++ = (uint8_t) s.pushed; s.pushed = -1; ++done; --n; }
        return done + juce::jmax (0, s.in->read (d, n));
    }
    int32_t ioWrite (void*, void*, int32_t) { return 0; }
    int64_t ioPos (void* id) { auto& s = *static_cast<StreamIo*> (id); return s.in->getPosition() - (s.pushed >= 0 ? 1 : 0); }
    int ioSeekAbs (void* id, int64_t pos) { auto& s = *static_cast<StreamIo*> (id); s.pushed = -1; return s.in->setPosition (pos) ? 0 : -1; }
    int ioSeekRel (void* id, int64_t delta, int mode)
    {
        auto& s = *static_cast<StreamIo*> (id);
        const auto base = mode == SEEK_SET ? 0 : mode == SEEK_END ? s.in->getTotalLength() : ioPos (id);
        s.pushed = -1;
        return s.in->setPosition (base + delta) ? 0 : -1;
    }
    int ioPushBack (void* id, int c) { static_cast<StreamIo*> (id)->pushed = c & 0xff; return c; }
    int64_t ioLength (void* id) { return static_cast<StreamIo*> (id)->in->getTotalLength(); }
    int ioCanSeek (void*) { return 1; }
    int ioTruncate (void*) { return -1; }
    int ioClose (void*) { return 0; }

    WavpackStreamReader64 reader { ioRead, ioWrite, ioPos, ioSeekAbs, ioSeekRel, ioPushBack, ioLength, ioCanSeek, ioTruncate, ioClose };

    class WavPackDecoder final : public AudioDecoder
    {
    public:
        WavPackDecoder (std::unique_ptr<juce::InputStream> s, std::unique_ptr<juce::InputStream> correction)
            : stream (std::move (s)), wvc (std::move (correction))
        {
            io.in = stream.get();
            wvcIo.in = wvc.get();
        }

        ~WavPackDecoder() override { if (ctx != nullptr) WavpackCloseFile (ctx); }

        bool open (juce::String& error)
        {
            char err[128] {};
            // native DSD (bytes, never PCM), float normalised to +/-1, the correction file when there is one
            ctx = WavpackOpenFileInputEx64 (&reader, &io, wvc != nullptr ? &wvcIo : nullptr, err,
                                            OPEN_DSD_NATIVE | OPEN_ALT_TYPES | OPEN_NORMALIZE | (wvc != nullptr ? OPEN_WVC : 0), 0);
            if (ctx == nullptr) { error = "WavPack : "_t + juce::String (err); return false; }
            const int mode = WavpackGetMode (ctx);
            channels = WavpackGetNumChannels (ctx);
            if (channels < 1 || channels > 8) { error = "WavPack : nombre de canaux non pris en charge"_t; return false; }
            dsd = (WavpackGetQualifyMode (ctx) & QMODE_DSD_AUDIO) != 0;
            isFloat = (mode & MODE_FLOAT) != 0;
            containerBits = WavpackGetBytesPerSample (ctx) * 8;
            format.numChannels = channels;
            format.codec = "WavPack";
            // hybrid without its .wvc: what plays is lossy (the correction file is what makes it lossless)
            format.lossy = (mode & MODE_HYBRID) != 0 && (mode & MODE_WVC) == 0;
            if (dsd)
            {
                format.kind = SampleKind::Dsd;
                format.sampleRate = (double) WavpackGetNativeSampleRate (ctx);
                format.bitsPerSample = 1;
                format.codec = "DSD WavPack";
            }
            else
            {
                format.kind = isFloat ? SampleKind::PcmFloat : SampleKind::PcmInt;
                format.sampleRate = (double) WavpackGetSampleRate (ctx);
                format.bitsPerSample = isFloat ? 32 : WavpackGetBitsPerSample (ctx);
            }
            length = WavpackGetNumSamples64 (ctx);
            if (length < 0) { error = "WavPack : durée inconnue"_t; return false; }
            return true;
        }

        StreamFormat getFormat() const override { return format; }
        juce::int64 getLength() const override { return length; }
        juce::int64 getPosition() const override { return position; }

        bool seek (juce::int64 pos) override
        {
            pos = juce::jlimit ((juce::int64) 0, length, pos);
            if (! WavpackSeekSample64 (ctx, pos)) return false;
            position = pos;
            return true;
        }

        int readInt (int32_t* out, int maxFrames) override
        {
            if (format.kind != SampleKind::PcmInt) return 0;
            const int n = unpack (maxFrames);
            const int shift = 32 - containerBits;           // a 24-bit sample k becomes k << 8, as every PCM decoder here
            for (int i = 0; i < n * channels; ++i) out[i] = (int32_t) ((uint32_t) work[(size_t) i] << shift);
            return n;
        }

        int readDouble (double* out, int maxFrames) override
        {
            if (format.kind != SampleKind::PcmFloat) return 0;
            const int n = unpack (maxFrames);
            for (int i = 0; i < n * channels; ++i)
            {
                float f;
                std::memcpy (&f, &work[(size_t) i], sizeof (f));
                out[i] = (double) f;
            }
            return n;
        }

        int readDsd (uint8_t* out, int maxBytes) override
        {
            if (! dsd) return 0;
            const int n = unpack (maxBytes);                // one DSD byte (8 samples, MSB first) per word
            for (int i = 0; i < n * channels; ++i) out[i] = (uint8_t) work[(size_t) i];
            return n;
        }

    private:
        int unpack (int frames)
        {
            frames = (int) juce::jmin ((juce::int64) frames, length - position);
            if (frames <= 0) return 0;
            work.resize ((size_t) frames * (size_t) channels);
            const auto n = (int) WavpackUnpackSamples (ctx, work.data(), (uint32_t) frames);
            position += n;
            return n;
        }

        std::unique_ptr<juce::InputStream> stream, wvc;
        StreamIo io, wvcIo;
        WavpackContext* ctx = nullptr;
        StreamFormat format;
        juce::int64 length = 0, position = 0;
        int channels = 2, containerBits = 16;
        bool dsd = false, isFloat = false;
        std::vector<int32_t> work;
    };
}

std::unique_ptr<AudioDecoder> wavpack::open (std::unique_ptr<juce::InputStream>& stream, const juce::String& path, juce::String& error)
{
    std::unique_ptr<juce::InputStream> correction;
    if (juce::File::isAbsolutePath (path))
    {
        const auto wvc = juce::File (path).withFileExtension ("wvc");
        if (wvc.existsAsFile())
            if (auto f = std::make_unique<juce::FileInputStream> (wvc); f->openedOk())
                correction = std::make_unique<juce::BufferedInputStream> (f.release(), 1 << 16, true);
    }
    stream->setPosition (0);
    auto d = std::make_unique<WavPackDecoder> (std::move (stream), std::move (correction));
    if (! d->open (error)) return {};
    return d;
}

bool wavpack::readTags (juce::InputStream& in, Tags& out)
{
    StreamIo io;
    io.in = &in;
    char err[128] {};
    in.setPosition (0);
    auto* ctx = WavpackOpenFileInputEx64 (&reader, &io, nullptr, err, OPEN_TAGS | OPEN_DSD_NATIVE | OPEN_ALT_TYPES, 0);
    if (ctx == nullptr) return false;
    char key[256];
    for (int i = 0; WavpackGetTagItemIndexed (ctx, i, key, (int) sizeof (key)) > 0; ++i)
    {
        const int n = WavpackGetTagItem (ctx, key, nullptr, 0);
        if (n <= 0 || n > (1 << 20)) continue;
        juce::HeapBlock<char> v ((size_t) n + 1, true);
        WavpackGetTagItem (ctx, key, v.get(), n + 1);
        out.items.set (juce::String::fromUTF8 (key), juce::String::fromUTF8 (v.get()));
    }
    for (int i = 0; WavpackGetBinaryTagItemIndexed (ctx, i, key, (int) sizeof (key)) > 0; ++i)
    {
        if (! juce::String (key).equalsIgnoreCase ("Cover Art (Front)")) continue;
        const int n = WavpackGetBinaryTagItem (ctx, key, nullptr, 0);
        if (n <= 0 || n > (32 << 20)) continue;
        juce::HeapBlock<char> v ((size_t) n);
        WavpackGetBinaryTagItem (ctx, key, v.get(), n);
        // "<file name>\0<image bytes>"
        const auto nul = std::find (v.get(), v.get() + n, '\0');
        if (nul < v.get() + n - 1) out.cover.replaceAll (nul + 1, (size_t) (v.get() + n - nul - 1));
    }
    WavpackCloseFile (ctx);
    return true;
}

} // namespace nx
