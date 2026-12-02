// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Réglages › Intégrations › Discord › Personnaliser: the two lines of the presence ({title} {artist} {album} {format}
// {dac}), the timestamp (remaining / elapsed / hidden), the album name, the online artwork, and a live preview of the
// card with what is playing. Every change is saved at once (settings.json › "discord") and reaches Discord in < 1 s.
#pragma once

#include "AppContext.h"
#include "Widgets.h"

namespace nx
{

class DiscordCustomizer : public juce::Component, private juce::Timer
{
public:
    explicit DiscordCustomizer (AppContext& c);
    void open();
    void close();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override { if (! panel.contains (e.getPosition())) close(); }
    bool keyPressed (const juce::KeyPress& k) override;
    /** The preview as drawn (tests). */
    juce::StringArray previewLines() const;

    juce::TextEditor details, state;
    juce::ComboBox timestamps;
    juce::ToggleButton showAlbum, onlineCovers;
    juce::TextButton doneButton;
    IconButton closeButton;

private:
    void timerCallback() override;
    void save();
    void paintPreview (juce::Graphics& g, juce::Rectangle<int> r);
    AppContext& ctx;
    juce::Rectangle<int> panel, preview;
    juce::String status;
};

} // namespace nx
