// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#pragma once

#include "Widgets.h"

namespace nx
{

/** Player bar chip: miniature of the DAC (Merging Anubis, RME ADI-2, generic) + its active profile; click = profile menu. */
class DeviceChip : public juce::Component
{
public:
    explicit DeviceChip (AppContext& c) : ctx (c) { setRepaintsOnMouseActivity (true); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics&) override;
    float uiScale = 1.0f;                     // wide screens: PlayerBar::setUiScale
    void mouseUp (const juce::MouseEvent&) override { showMenu(); }
    void showMenu();
    /** The profile entries of the menu (tests): name + whether it is the active one. */
    std::vector<std::pair<juce::String, bool>> menuEntries() const;
    void selectEntry (int index);
private:
    AppContext& ctx;
};

class PlayerBar : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit PlayerBar (AppContext& c);
    ~PlayerBar() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { setMouseCursor (juce::MouseCursor::NormalCursor); }
    void trackChanged();
    void stateChanged();
    /** Shuffle / repeat buttons follow the engine (also changed by a "shuffle the collection" or the phone). */
    void syncTransportButtons();
    void refreshPlugins() { pluginSlot.refreshPlugins(); resized(); }
    /** Refresh period of the clock / seek bar (tests: never throttled). */
    int getClockIntervalMs() const { return getTimerInterval(); }

    // A-B loop (button, keys I / O / L, markers on the seek bar)
    /** Keyboard shortcuts: volume ± (slider position, 0..1). Mute: AppContext::toggleMute. */
    void stepVolume (double delta);
    /** The controller's volume (0..1) on the slider and the speaker icon, without sending it back. */
    void showVolume (double v);
    double getVolumePosition() const { return volume.getValue(); }
    juce::Rectangle<int> getVolumeBounds() const { return volume.getBounds(); }
    juce::Rectangle<int> getTextBounds() const { return textArea; }
    bool isShowingDeviceOpening() const noexcept { return openingShown; }
    /** The loop button and the seek-bar markers from the controller's A-B state. */
    void refreshLoop();

    /** Volume slider position 0..1 (Aura Remote, keyboard). */
    void setVolumeLevel (double v);
    /** Waveform instead of the progress line (button left of the elapsed time; saved in the settings). */
    void setWaveformShown (bool on);

    std::function<void()> onToggleLyrics, onToggleQueue, onShowSignalPath, onOpenNowPlaying, onImmersive;
    bool shuffle = false, repeat = false;

    /** Wide screens: 1.0 up to 1600 px, then up to 104 / 84 (MainComponent::playerScale): spacing, texts and icons follow the bar. */
    void setUiScale (float s);
    float getUiScale() const noexcept { return uiScale; }
    ArtworkView& getArtwork() noexcept { return artwork; }

    // the 4 main buttons (with their active indicator) and "•••": sleep timer, Studio View, floating player
    IconButton lyricsButton, queueButton, studioButton, studioViewButton, immersiveButton, sleepButton, moreButton;
    enum MoreItem { moreSleep = 1, moreStudioView = 2, moreMiniPlayer = 3 };
    void showMoreMenu();
    /** What a click on an item of "•••" does (tests reach it without the popup). */
    void runMoreItem (int item);
    DeviceChip deviceChip;
    IconButton favButton;                     // heart of the track being played (follows the library: syncTransportButtons)
    IconButton shuffleButton, repeatButton;   // follow the engine's shuffle / repeat state (syncTransportButtons)

private:
    bool openingShown = false;            // "Ouverture du DAC…" in the badge
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // analysis finished
    AppContext& ctx;
    ArtworkView artwork;
    IconButton prevButton, playButton, nextButton, miniButton, volumeButton, waveButton;
    SeekBar seek;
    LoopButton loopButton;
    float uiScale = 1.0f;
    void syncLoop();
    QualityBadge badge;
    juce::Slider volume;
    juce::Label volumeLock;              // "Volume Fixe / DoP" over the greyed slider
    PluginSlot pluginSlot;
    juce::Rectangle<int> textArea;
    juce::String title, subtitle, artistText, albumText;
    juce::Rectangle<int> artistRect;     // clickable artist name (opens the artist page)
};

} // namespace nx
