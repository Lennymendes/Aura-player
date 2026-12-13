// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Animated album covers (Vue Immersive, option « Utiliser les pochettes animées »): cover.webp (animated WebP, libwebp's
// demux) or cover.gif (stb_image) in the album's folder.
// Memory stays small and bounded: at most 64 Mo of decompressed pixels per cover.
//  - WebP is decoded frame by frame as time goes (one canvas inside libwebp + the frame shown), never all frames at once.
//  - GIF frames are only all decoded when they fit in that budget (width x height x 4 x frames, counted from the file
//    before decoding); otherwise the still artwork stays.
// Frames are scaled to the size they are shown at (maxSide). A still cover gets a slow, subtle motion instead (drift).
#pragma once

#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <vector>

namespace nx
{

class AnimatedCover
{
public:
    static constexpr size_t budgetBytes = 64u * 1024u * 1024u;

    AnimatedCover();
    ~AnimatedCover();

    /** The animated covers of the album folder of `audioFile`, in the order to try: cover / Cover / folder (.webp, then
        .gif) first, then any other animated .webp, then .gif, alphabetically. Headers only (no frame decoded), at most
        maxInspected other files looked at; cached per folder (until the folder changes). Empty: none. */
    static std::vector<juce::File> candidatesFor (const juce::File& audioFile);
    static constexpr int maxInspected = 24;
    /** More than one frame, read from the file's structure only (WebP: ANMF chunks; GIF: image descriptors). */
    static bool isAnimatedFile (const juce::File& file);
    /** False: not an animated image, unreadable, or over the memory budget (the still artwork is used). */
    bool open (const juce::File& file, int maxSide);
    void close();
    bool isOpen() const noexcept;
    /** The frame shown `seconds` after the start (the animation loops). */
    juce::Image frameAt (double seconds);
    int frameCount() const noexcept;
    /** Decompressed pixels held right now (the decoder's canvas / the GIF frames + the frame shown). */
    size_t residentBytes() const noexcept;
    /** Why open() refused (tests / log). */
    juce::String lastError() const { return error; }

    /** The slow drift of a still cover: a zoom of 1.03..1.07 and an offset of 1.2 % at most, a cycle of ~24 s (t in seconds). */
    static juce::AffineTransform drift (juce::Rectangle<float> area, double t);

private:
    struct Webp;
    struct Gif;
    std::unique_ptr<Webp> webp;
    std::unique_ptr<Gif> gif;
    juce::String error;
};

} // namespace nx
