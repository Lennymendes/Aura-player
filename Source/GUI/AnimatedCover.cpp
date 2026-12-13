// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "AnimatedCover.h"
#include <webp/demux.h>
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <map>
#include <mutex>

namespace nx
{

namespace
{
    /** A frame scaled to fit maxSide (never enlarged). */
    juce::Image scaled (const juce::Image& img, int maxSide)
    {
        const int side = juce::jmax (img.getWidth(), img.getHeight());
        if (side <= maxSide) return img;
        const double k = (double) maxSide / side;
        return img.rescaled (juce::jmax (1, (int) std::lround (img.getWidth() * k)), juce::jmax (1, (int) std::lround (img.getHeight() * k)),
                             juce::Graphics::mediumResamplingQuality);
    }

    /** RGBA (straight) rows -> a JUCE ARGB image (premultiplied). */
    juce::Image fromRgba (const uint8_t* px, int w, int h)
    {
        juce::Image img (juce::Image::ARGB, w, h, false);
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto* p = px + ((size_t) y * (size_t) w + (size_t) x) * 4;
                bd.setPixelColour (x, y, juce::Colour (p[0], p[1], p[2], p[3]));
            }
        return img;
    }

    /** GIF: logical screen size and number of frames, read from the blocks without decoding anything. */
    bool gifShape (const uint8_t* d, size_t n, int& w, int& h, int& frames)
    {
        if (n < 13 || std::memcmp (d, "GIF8", 4) != 0) return false;
        w = d[6] | (d[7] << 8);
        h = d[8] | (d[9] << 8);
        size_t i = 13;
        if (d[10] & 0x80) i += 3u * (1u << ((d[10] & 7) + 1));     // global colour table
        auto skipSubBlocks = [&]
        {
            while (i < n && d[i] != 0) i += (size_t) d[i] + 1;
            ++i;
        };
        frames = 0;
        while (i < n)
        {
            const uint8_t b = d[i++];
            if (b == 0x3B) break;                                     // trailer
            if (b == 0x21) { ++i; skipSubBlocks(); continue; }        // extension: label, then its sub-blocks
            if (b != 0x2C || i + 9 > n) return false;                 // not an image descriptor: damaged
            const uint8_t packed = d[i + 8];
            i += 9;
            if (packed & 0x80) i += 3u * (1u << ((packed & 7) + 1)); // local colour table
            ++i;                                                      // LZW minimum code size
            skipSubBlocks();
            ++frames;
        }
        return w > 0 && h > 0 && frames > 0;
    }
}

struct AnimatedCover::Webp
{
    juce::MemoryBlock data;
    WebPAnimDecoder* dec = nullptr;
    int w = 0, h = 0, frames = 0, maxSide = 0;
    double frameStart = 0.0, frameEnd = 0.0, loop = 0.0;   // seconds
    juce::Image shown;
    ~Webp() { if (dec != nullptr) WebPAnimDecoderDelete (dec); }

    bool next()
    {
        uint8_t* buf = nullptr;
        int ts = 0;
        if (! WebPAnimDecoderHasMoreFrames (dec) || ! WebPAnimDecoderGetNext (dec, &buf, &ts)) return false;
        frameStart = frameEnd;
        frameEnd = ts / 1000.0;
        shown = scaled (fromRgba (buf, w, h), maxSide);
        return true;
    }
    void rewind() { WebPAnimDecoderReset (dec); frameStart = frameEnd = 0.0; }
};

struct AnimatedCover::Gif
{
    stbi_uc* pixels = nullptr;      // all frames (within the budget)
    int* delays = nullptr;          // ms
    int w = 0, h = 0, frames = 0, maxSide = 0, current = -1;
    double loop = 0.0;
    std::vector<double> starts;
    juce::Image shown;
    ~Gif() { stbi_image_free (pixels); stbi_image_free (delays); }
};

AnimatedCover::AnimatedCover() = default;
AnimatedCover::~AnimatedCover() = default;

bool AnimatedCover::isAnimatedFile (const juce::File& file)
{
    juce::FileInputStream in (file);
    if (! in.openedOk()) return false;
    uint8_t h[16] {};
    if (in.read (h, 12) != 12) return false;
    if (std::memcmp (h, "RIFF", 4) == 0 && std::memcmp (h + 8, "WEBP", 4) == 0)
    {
        // RIFF chunks: an animation is a VP8X file with ANMF chunks, one per frame
        int frames = 0;
        while (frames < 2 && in.read (h, 8) == 8)
        {
            const auto size = (juce::int64) ((uint32_t) h[4] | (uint32_t) h[5] << 8 | (uint32_t) h[6] << 16 | (uint32_t) h[7] << 24);
            if (std::memcmp (h, "ANMF", 4) == 0) ++frames;
            if (size < 0 || ! in.setPosition (in.getPosition() + size + (size & 1))) break;
        }
        return frames >= 2;
    }
    if (std::memcmp (h, "GIF8", 4) != 0) return false;
    // GIF blocks: skip the colour table and the extensions / image data, count the image descriptors (2 are enough)
    in.setPosition (10);
    const int packed = in.readByte();
    in.setPosition (13 + ((packed & 0x80) ? 3 * (1 << ((packed & 7) + 1)) : 0));
    auto skipSubBlocks = [&in]
    {
        for (int len; (len = (uint8_t) in.readByte()) != 0 && ! in.isExhausted();) in.setPosition (in.getPosition() + len);
    };
    int frames = 0;
    while (frames < 2 && ! in.isExhausted())
    {
        const int b = (uint8_t) in.readByte();
        if (b == 0x3B) break;
        if (b == 0x21) { in.readByte(); skipSubBlocks(); continue; }
        if (b != 0x2C) return false;                                // damaged
        uint8_t d[9];
        if (in.read (d, 9) != 9) break;
        if (d[8] & 0x80) in.setPosition (in.getPosition() + 3 * (1 << ((d[8] & 7) + 1)));
        in.readByte();                                                // LZW code size
        skipSubBlocks();
        ++frames;
    }
    return frames >= 2;
}

std::vector<juce::File> AnimatedCover::candidatesFor (const juce::File& audioFile)
{
    const auto dir = audioFile.getParentDirectory();
    if (! dir.isDirectory()) return {};
    // per folder, until it changes (a file added / renamed changes the folder's date): the Stream Deck asks 10 x a second
    struct Entry { juce::Time modified; std::vector<juce::File> files; };
    static std::map<juce::String, Entry> cache;
    static std::mutex lock;
    const auto modified = dir.getLastModificationTime();
    {
        std::lock_guard<std::mutex> l (lock);
        if (auto it = cache.find (dir.getFullPathName()); it != cache.end() && it->second.modified == modified) return it->second.files;
    }
    std::vector<juce::File> out;
    juce::Array<juce::File> seen;
    for (auto name : { "cover.webp", "cover.gif", "Cover.webp", "Cover.gif", "folder.webp", "folder.gif" })
        if (auto f = dir.getChildFile (name); f.existsAsFile() && ! seen.contains (f))     // case-insensitive file systems: once
        {
            seen.add (f);
            if (isAnimatedFile (f)) out.push_back (f);
        }
    juce::Array<juce::File> others;
    for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*.webp;*.gif;*.WEBP;*.GIF", juce::File::findFiles))
        if (! seen.contains (e.getFile())) others.addIfNotAlreadyThere (e.getFile());
    // WebP before GIF, then by name; at most maxInspected looked at (a folder of hundreds of pictures stays instant)
    std::sort (others.begin(), others.end(), [] (const juce::File& a, const juce::File& b)
    {
        const bool wa = a.hasFileExtension ("webp"), wb = b.hasFileExtension ("webp");
        return wa != wb ? wa : a.getFileName().compareNatural (b.getFileName()) < 0;
    });
    for (int i = 0; i < juce::jmin (others.size(), maxInspected); ++i)
        if (isAnimatedFile (others[i])) out.push_back (others[i]);
    std::lock_guard<std::mutex> l (lock);
    if (cache.size() > 64) cache.clear();
    cache[dir.getFullPathName()] = { modified, out };
    return out;
}

void AnimatedCover::close() { webp.reset(); gif.reset(); }
bool AnimatedCover::isOpen() const noexcept { return webp != nullptr || gif != nullptr; }
int AnimatedCover::frameCount() const noexcept { return webp != nullptr ? webp->frames : gif != nullptr ? gif->frames : 0; }

size_t AnimatedCover::residentBytes() const noexcept
{
    auto bytes = [] (const juce::Image& i) { return i.isValid() ? (size_t) i.getWidth() * (size_t) i.getHeight() * 4u : 0u; };
    if (webp != nullptr) return (size_t) webp->w * (size_t) webp->h * 4u + bytes (webp->shown);
    if (gif != nullptr) return (size_t) gif->w * (size_t) gif->h * 4u * (size_t) gif->frames + bytes (gif->shown);
    return 0;
}

bool AnimatedCover::open (const juce::File& file, int maxSide)
{
    close();
    error = {};
    juce::MemoryBlock data;
    if (file.getSize() > 64 * 1024 * 1024 || ! file.loadFileAsData (data) || data.getSize() < 16) { error = "unreadable"; return false; }
    const auto* d = static_cast<const uint8_t*> (data.getData());
    maxSide = juce::jlimit (64, 2048, maxSide);

    if (std::memcmp (d, "RIFF", 4) == 0 && std::memcmp (d + 8, "WEBP", 4) == 0)
    {
        auto w = std::make_unique<Webp>();
        w->data = std::move (data);
        WebPData wd { static_cast<const uint8_t*> (w->data.getData()), w->data.getSize() };
        WebPAnimDecoderOptions opt;
        if (! WebPAnimDecoderOptionsInit (&opt)) { error = "libwebp"; return false; }
        opt.color_mode = MODE_RGBA;
        opt.use_threads = 0;
        w->dec = WebPAnimDecoderNew (&wd, &opt);
        WebPAnimInfo info {};
        if (w->dec == nullptr || ! WebPAnimDecoderGetInfo (w->dec, &info)) { error = "not a WebP"; return false; }
        if (info.frame_count < 2) { error = "still image"; return false; }
        if ((size_t) info.canvas_width * info.canvas_height * 4u > budgetBytes) { error = "over budget"; return false; }
        w->w = (int) info.canvas_width;
        w->h = (int) info.canvas_height;
        w->frames = (int) info.frame_count;
        w->maxSide = maxSide;
        if (! w->next()) { error = "no frame"; return false; }
        webp = std::move (w);
        return true;
    }
    int gw = 0, gh = 0, frames = 0;
    if (gifShape (d, data.getSize(), gw, gh, frames))
    {
        if (frames < 2) { error = "still image"; return false; }
        if ((size_t) gw * (size_t) gh * 4u * (size_t) frames > budgetBytes) { error = "over budget"; return false; }   // before decoding
        auto g = std::make_unique<Gif>();
        int comp = 0, z = 0;
        g->pixels = stbi_load_gif_from_memory (d, (int) data.getSize(), &g->delays, &g->w, &g->h, &z, &comp, 4);
        if (g->pixels == nullptr || z < 2) { error = "GIF"; return false; }
        g->frames = z;
        g->maxSide = maxSide;
        double t = 0.0;
        for (int i = 0; i < z; ++i)
        {
            g->starts.push_back (t);
            const int ms = g->delays != nullptr ? g->delays[i] : 100;
            t += (ms >= 20 ? ms : 100) / 1000.0;                       // 0 / 10 ms: browsers play them at 100 ms
        }
        g->loop = t;
        gif = std::move (g);
        frameAt (0.0);
        return true;
    }
    error = "not animated";
    return false;
}

juce::Image AnimatedCover::frameAt (double seconds)
{
    if (gif != nullptr)
    {
        const double t = std::fmod (juce::jmax (0.0, seconds), gif->loop);
        int i = (int) (std::upper_bound (gif->starts.begin(), gif->starts.end(), t) - gif->starts.begin()) - 1;
        i = juce::jlimit (0, gif->frames - 1, i);
        if (i != gif->current)
        {
            gif->current = i;
            gif->shown = scaled (fromRgba (gif->pixels + (size_t) i * (size_t) gif->w * (size_t) gif->h * 4u, gif->w, gif->h), gif->maxSide);
        }
        return gif->shown;
    }
    if (webp != nullptr)
    {
        auto& w = *webp;
        double t = juce::jmax (0.0, seconds);
        if (w.loop > 0.0) t = std::fmod (t, w.loop);
        if (t < w.frameStart) { w.rewind(); w.next(); }                  // looped: from the first frame again
        int guard = w.frames + 1;
        while (t >= w.frameEnd && guard-- > 0)
        {
            if (w.next()) continue;
            w.loop = w.frameEnd > 0.0 ? w.frameEnd : 1.0;                    // the end of the first pass: the loop length
            t = std::fmod (t, w.loop);
            w.rewind();
            w.next();
        }
        return w.shown;
    }
    return {};
}

juce::AffineTransform AnimatedCover::drift (juce::Rectangle<float> r, double t)
{
    // a slow breath: zoom 1.03..1.07 and at most 1.2 % of travel; the smallest zoom leaves 1.5 % of margin on each side,
    // more than the travel, so no edge of the picture ever shows in the frame
    const float z = 1.05f + 0.02f * (float) std::sin (t * juce::MathConstants<double>::twoPi / 24.0);
    const float dx = r.getWidth() * 0.012f * (float) std::sin (t * juce::MathConstants<double>::twoPi / 31.0);
    const float dy = r.getHeight() * 0.012f * (float) std::cos (t * juce::MathConstants<double>::twoPi / 37.0);
    return juce::AffineTransform::scale (z, z, r.getCentreX(), r.getCentreY()).translated (dx, dy);
}

} // namespace nx
