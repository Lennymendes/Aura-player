// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "OpusFileDecoder.h"
#include "../Core/Text.h"
#include <opusfile.h>
#include <cstdio>

namespace nx
{

namespace
{
    int ioRead (void* s, unsigned char* p, int n) { return juce::jmax (0, static_cast<juce::InputStream*> (s)->read (p, n)); }
    int ioSeek (void* s, opus_int64 offset, int whence)
    {
        auto* in = static_cast<juce::InputStream*> (s);
        const auto base = whence == SEEK_SET ? 0 : whence == SEEK_END ? in->getTotalLength() : in->getPosition();
        const auto to = base + offset;
        return to >= 0 && to <= in->getTotalLength() && in->setPosition (to) ? 0 : -1;
    }
    opus_int64 ioTell (void* s) { return static_cast<juce::InputStream*> (s)->getPosition(); }
    const OpusFileCallbacks callbacks { ioRead, ioSeek, ioTell, nullptr };

    // Vorbis / Opus channel order (RFC 7845 family 1) -> WAV order: out[wav] = in[vorbis[wav]]
    const int* wavOrder (int channels)
    {
        static const int c3[] = { 0, 2, 1 };                         // L C R -> L R C
        static const int c5[] = { 0, 2, 1, 3, 4 };                   // L C R RL RR
        static const int c6[] = { 0, 2, 1, 5, 3, 4 };                // L C R RL RR LFE -> L R C LFE RL RR
        static const int c7[] = { 0, 2, 1, 6, 5, 3, 4 };             // L C R SL SR RC LFE -> L R C LFE RC SL SR
        static const int c8[] = { 0, 2, 1, 7, 5, 6, 3, 4 };          // L C R SL SR RL RR LFE -> L R C LFE RL RR SL SR
        switch (channels) { case 3: return c3; case 5: return c5; case 6: return c6; case 7: return c7; case 8: return c8; default: return nullptr; }
    }

    class OpusDecoder final : public AudioDecoder
    {
    public:
        explicit OpusDecoder (std::unique_ptr<juce::InputStream> s) : stream (std::move (s)) {}
        ~OpusDecoder() override { if (file != nullptr) op_free (file); }

        bool open (juce::String& error)
        {
            stream->setPosition (0);
            int err = 0;
            file = op_open_callbacks (stream.get(), &callbacks, nullptr, 0, &err);
            if (file == nullptr) { error = "Opus : flux illisible ("_t + juce::String (err) + ")"; return false; }
            channels = op_channel_count (file, -1);
            if (channels < 1 || channels > 8) { error = "Opus : nombre de canaux non pris en charge"_t; return false; }
            length = op_pcm_total (file, -1);
            if (length < 0) { error = "Opus : durée inconnue"_t; return false; }
            format.kind = SampleKind::PcmFloat;
            format.sampleRate = 48000.0;                    // Opus always decodes at 48 kHz
            format.bitsPerSample = 32;
            format.numChannels = channels;
            format.lossy = true;
            format.codec = "Opus";
            order = wavOrder (channels);
            return true;
        }

        StreamFormat getFormat() const override { return format; }
        juce::int64 getLength() const override { return length; }
        juce::int64 getPosition() const override { return position; }

        bool seek (juce::int64 pos) override
        {
            pos = juce::jlimit ((juce::int64) 0, length, pos);
            if (op_pcm_seek (file, pos) != 0) return false;
            position = pos;
            return true;
        }

        int readDouble (double* out, int maxFrames) override
        {
            int done = 0;
            work.resize ((size_t) maxFrames * (size_t) channels);
            while (done < maxFrames)
            {
                int link = 0;
                const int n = op_read_float (file, work.data(), (maxFrames - done) * channels, &link);
                if (n <= 0) break;                           // end, or a damaged page past what could be read
                if (op_channel_count (file, link) != channels) break;   // a chained stream with other channels: stops here
                for (int i = 0; i < n; ++i)
                    for (int c = 0; c < channels; ++c)
                        out[(size_t) (done + i) * channels + c] = work[(size_t) i * channels + (order != nullptr ? order[c] : c)];
                done += n;
            }
            position += done;
            return done;
        }

    private:
        std::unique_ptr<juce::InputStream> stream;
        OggOpusFile* file = nullptr;
        StreamFormat format;
        juce::int64 length = 0, position = 0;
        int channels = 2;
        const int* order = nullptr;
        std::vector<float> work;
    };
}

bool opus::isOpus (juce::InputStream& s)
{
    uint8_t h[36] {};
    const auto at = s.getPosition();
    const bool ok = s.setPosition (0) && s.read (h, 36) == 36;
    s.setPosition (at);
    return ok && std::memcmp (h, "OggS", 4) == 0 && std::memcmp (h + 28, "OpusHead", 8) == 0;
}

std::unique_ptr<AudioDecoder> opus::open (std::unique_ptr<juce::InputStream>& stream, juce::String& error)
{
    auto d = std::make_unique<OpusDecoder> (std::move (stream));
    if (! d->open (error)) return {};
    return d;
}

bool opus::readComments (juce::InputStream& s, std::vector<juce::String>& out)
{
    s.setPosition (0);
    int err = 0;
    auto* f = op_open_callbacks (&s, &callbacks, nullptr, 0, &err);
    if (f == nullptr) return false;
    if (const auto* tags = op_tags (f, -1))
        for (int i = 0; i < tags->comments; ++i)
            out.push_back (juce::String::fromUTF8 (tags->user_comments[i], tags->comment_lengths[i]));
    op_free (f);
    return true;
}

} // namespace nx
