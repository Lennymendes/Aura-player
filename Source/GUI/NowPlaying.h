// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Now Playing: large artwork, time-synced lyrics, detailed signal path, plug-in slot.
#pragma once

#include "Widgets.h"
#include "../Library/Lyrics.h"

namespace nx
{

class SignalPathView : public juce::Component, private juce::Timer
{
public:
    explicit SignalPathView (AppContext& c, bool compact = false);
    void paint (juce::Graphics&) override;
    int getIdealHeight() const;
    void refresh() { path = ctx.engine().getSignalPath(); status = ctx.engine().getOutputStatus(); repaint(); }
private:
    void timerCallback() override { refresh(); }
    AppContext& ctx;
    bool compact;
    SignalPath path;
    OutputStatus status;
};

class LyricsView : public juce::Component, private juce::Timer
{
public:
    explicit LyricsView (AppContext& c);
    void setLyrics (const Lyrics& l);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool hasLyrics() const { return ! lyrics.isEmpty(); }
    juce::String statusText;   // "Recherche des paroles…", "Pas de paroles"
    double fixedTime = -1.0;   // >= 0: draw at that time instead of the playback position (previews, tests)
    juce::TextButton searchButton;   // "Rechercher des paroles en ligne" (LRCLIB), shown when there are no lyrics
private:
    void timerCallback() override;
    void layoutLines();
    double lyricsTime() const;                            // playback position + the listener's offset
    AppContext& ctx;
    Lyrics lyrics;
    std::vector<juce::Rectangle<float>> lineBounds;   // at scroll 0
    float scroll = 0.0f, targetScroll = 0.0f, manualOffset = 0.0f;
    int current = -1;
    double lastManual = 0.0;
};

class NowPlayingPage : public juce::Component
{
public:
    explicit NowPlayingPage (AppContext& c);
    void paint (juce::Graphics&) override;
    void resized() override;
    void trackChanged();
    void setLyrics (const Lyrics& l, const juce::String& status = {}) { lyricsView.statusText = status; lyricsView.setLyrics (l); resized(); }
    void refreshPlugins() { pluginSlot.refreshPlugins(); resized(); }
    bool showLyrics = true;
    void favouriteChanged();
private:
    AppContext& ctx;
public:
    IconButton favButton;                  // heart right of the title (follows the library)
    IconButton infoButton;                 // detailed metadata of the track (i), right of the heart
    IconButton studioViewButton;           // Studio View (DR, True Peak, spectrum), right of the (i)
    IconButton lyricsMenuButton;           // bottom right of the lyrics: Modifier les paroles / Synchronisation
    /** The menu of that button (1 = edit, 2 = timing); async. */
    void showLyricsMenu();
    ArtworkView& getArtwork() noexcept { return artwork; }
    bool hasLyrics() const { return lyricsView.hasLyrics(); }
private:
    void placeHeart();
    ArtworkView artwork;
    LyricsView lyricsView;
    SignalPathView signalPath;
    PluginSlot pluginSlot;
    juce::Rectangle<int> infoArea;
};

} // namespace nx
