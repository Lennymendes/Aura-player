// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Paroles › Modifier / Synchronisation: the lyrics of the track being played as LRC text, a global offset (ms) and a
// line-by-line timing ("Caler la ligne" stamps the line under the cursor with the playback position, then goes to the
// next line; ±0,1 s nudges it). Saved as an .lrc next to the audio file: the audio file is never written.
#pragma once

#include "AppContext.h"
#include "Widgets.h"

namespace nx
{

class LyricsEditor : public juce::Component, private juce::Timer, private juce::KeyListener
{
public:
    explicit LyricsEditor (AppContext& c);
    ~LyricsEditor() override;
    /** sync: opens on the timing tools, the cursor on the first line. */
    void open (bool sync);
    void close();
    bool isSyncMode() const noexcept { return syncMode; }
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override { if (! panel.contains (e.getPosition())) close(); }
    bool keyPressed (const juce::KeyPress& k) override;

    //== actions (the buttons; public for the tests) ==========================
    /** The line under the cursor gets the playback position (or `seconds`), the cursor goes to the next line. */
    void stampCurrentLine (double seconds);
    void nudgeCurrentLine (double seconds);
    void setOffsetMs (int ms) { offset.setValue (ms, juce::sendNotificationSync); }
    /** Writes the .lrc (global offset applied) and reloads the lyrics; false with a message. */
    bool save();
    int currentLine() const;
    void setCurrentLine (int line);
    juce::String getText() const { return text.getText(); }
    void setText (const juce::String& t) { text.setText (t, false); }
    juce::File getTargetFile() const { return target; }

    juce::TextEditor text;
    juce::TextButton stampButton, earlierButton, laterButton, playButton, saveButton, cancelButton;
    juce::Slider offset;
    IconButton closeButton;

private:
    using juce::Component::keyPressed;
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override;
    void timerCallback() override;
    void replaceLine (int line, const juce::String& newText, bool moveToNext);
    AppContext& ctx;
    juce::Rectangle<int> panel;
    juce::String title, positionText;
    juce::File target;
    bool syncMode = false;
};

} // namespace nx
