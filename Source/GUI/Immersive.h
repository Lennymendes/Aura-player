// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Immersive view (full screen Now Playing): an animated background made of the artwork's
// colours, the HD artwork, large synced lyrics, a waveform progress bar and clean controls.
//
// Modular / community: what is shown and where comes from an ImmersiveConfig merged from
//   1. defaults   2. the theme (theme folder immersive.json, or CSS --nx-immersive-* variables)
//   3. the user's settings (Réglages › Interface, or the view's own menu)   4. plug-ins (nx.ui.setLayout({ immersive: {...} }))
// and UI plug-ins can draw in the "immersive.overlay" slot.
#pragma once

#include "NowPlaying.h"
#include "Waveform.h"
#include "AnimatedCover.h"

namespace nx
{

struct ImmersiveConfig
{
    // styles: split (Classique) | centered (Sonoma) | minimal (Minimaliste) | solarium | deck (Spectrum Deck) — the last two
    // are Premium (Aura Free shows Classique instead); a window taller than wide stacks the artwork over the lyrics (portrait)
    juce::String layout = "split";
    bool lyrics = true, waveform = true, vu = false, spectrum = false, tech = true, controls = true;
    float artworkScale = 1.0f;         // relative size of the artwork
    float motion = 1.0f;               // background animation speed (0 = still)
    float blur = 1.0f;                 // 0..1: how much of the blurred artwork shows through the colour field
    // mesh (moving field of the artwork colours) | gradient (still gradient of the artwork colours) | blur (blurred artwork) |
    // solid (dark dominant colour) | image (the user's picture, <data>/Backgrounds) | black (#000000, OLED)
    juce::String background = "mesh";
    // cover.webp / cover.gif animated next to the album, and a slow drift of still covers; off by default (CPU), and
    // always still in Streamer mode
    bool animatedCovers = false;
    float brightness = 1.0f;           // 0.1..1: maximum brightness of the background only (artwork, lyrics and controls are not dimmed)
    juce::String source;               // where the last values came from (tests / debug): "défaut", "thème", "réglages", "plug-in"

    /** Applies the keys of a JSON object ({ "layout": "centered", "lyrics": false, ... }). */
    void apply (const juce::var& json, const juce::String& origin);
    /** Applies the theme's CSS variables (--nx-immersive-layout, --nx-immersive-lyrics: off, ...). */
    void applyTheme (const Theme& t);
    juce::var toVar() const;
    static ImmersiveConfig resolve (AppContext& ctx);
    static bool isPremiumStyle (const juce::String& layout) { return layout == "solarium" || layout == "deck"; }
    static juce::StringArray styleIds() { return { "split", "centered", "minimal", "solarium", "deck" }; }
    static juce::StringArray backgroundIds() { return { "mesh", "gradient", "blur", "solid", "image", "black" }; }
    /** The user's background picture (copied there by importBackground). */
    static juce::File backgroundFile (AppContext&);
    static bool importBackground (AppContext&, const juce::File& image, juce::String& error);
};

/** Réglages › Immersive & Paroles: preview cards of the styles or of the backgrounds, drawn from the theme's colours. */
class ImmersivePicker : public juce::Component
{
public:
    enum class Kind { Style, Background };
    ImmersivePicker (AppContext&, Kind);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    static int idealHeight (Kind) { return 150; }
    juce::Rectangle<int> cardBounds (int i) const;
    /** What a click on card i does (tests). */
    void choose (int i);
    std::function<void()> onChange;
private:
    AppContext& ctx;
    Kind kind;
    std::unique_ptr<juce::FileChooser> chooser;
};

/** Names shown for the styles (Classique, Sonoma, Minimaliste, Solarium, Spectrum Deck) and the backgrounds. */
juce::String immersiveStyleName (const juce::String& id);
juce::String immersiveBackgroundName (const juce::String& id);

/** Dominant colours of an image (k-means on a 48 × 48 thumbnail, saturated colours favoured). */
std::vector<juce::Colour> extractPalette (const juce::Image& image, int count = 4);

class WaveformBar : public juce::Component
{
public:
    explicit WaveformBar (AppContext& c) : ctx (c) {}
    void setAnalysis (std::shared_ptr<const TrackAnalysis> a) { analysis = std::move (a); repaint(); }
    void setPosition (double pos, double len) { position = pos; length = len; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    std::function<void (double)> onSeek;
    bool hasPeaks() const { return analysis != nullptr; }
private:
    AppContext& ctx;
    std::shared_ptr<const TrackAnalysis> analysis;
    WaveformPainter painter;
    double position = 0, length = 0, dragTime = -1;
};

class ImmersiveView : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit ImmersiveView (AppContext& c);
    ~ImmersiveView() override;
    void open();
    void close();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void trackChanged();
    void setLyrics (const Lyrics& l, const juce::String& status) { lyricsView.statusText = status; lyricsView.setLyrics (l); }
    void refreshConfig();
    const ImmersiveConfig& getConfig() const { return config; }
    const std::vector<juce::Colour>& getPalette() const { return palette; }
    /** What the background was computed from (tests): "art:<key>", "animated:<file>" or "none:<album>". */
    const juce::String& getBackgroundSource() const { return paletteKey; }
    juce::Rectangle<int> getArtworkBounds() const { return artwork.getBounds(); }
    bool hasWaveform() const { return waveform.hasPeaks(); }
    /** The animated cover playing (tests): frames, memory held. */
    const AnimatedCover& getAnimatedCover() const noexcept { return animated; }
    /** An animated cover in the current local album's folder (known even with the option off). */
    bool isAnimatedCoverAvailable() const noexcept { return coverAvailable; }
    /** The button beside the menu: on / off at once (immersive.animatedCovers), a dot when the album has one (tests). */
    IconButton& getAnimatedCoverButton() noexcept { return animButton; }
    bool isArtworkMoving() const noexcept { return ! artwork.motion.isIdentity() || artwork.overrideImage.isValid(); }
    std::function<void()> onClose;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster* b) override;
    void updatePalette();
    void renderField();
    void showMenu();
    void paintMeters (juce::Graphics&, juce::Rectangle<float>);
    void paintSpectrum (juce::Graphics&, juce::Rectangle<float>);

    AppContext& ctx;
    ImmersiveConfig config;
    ArtworkView artwork;
    LyricsView lyricsView;
    WaveformBar waveform;
    PluginSlot overlaySlot;
    IconButton closeButton, menuButton, animButton, prevButton, playButton, nextButton;
    bool coverAvailable = false;
    void syncAnimatedButton();
public:
    IconButton favButton;                  // heart next to the title (follows the library)
    void favouriteChanged();
private:
    void placeHeart();
    std::vector<juce::Colour> palette;
    juce::String paletteKey;
    juce::Image field, blurredArt, userBackground;
    juce::Time userBackgroundTime;
    AnimatedCover animated;
    juce::File animatedFile;
    juce::Image animatedFirst;              // its first frame: the background's source when the track has no still cover
    void openAnimatedCover();
    double phase = 0.0, lastMouse = 0.0;
    juce::Rectangle<int> infoArea, metersArea, techArea;
};

} // namespace nx
