// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "LyricsEditor.h"
#include "../Library/Lyrics.h"

namespace nx
{

LyricsEditor::LyricsEditor (AppContext& c)
    : stampButton ("Caler la ligne sur la lecture"_t), earlierButton ("Ligne −0,1 s"_t), laterButton ("Ligne +0,1 s"_t),
      playButton ("Lecture / Pause"_t), saveButton ("Enregistrer"_t), cancelButton ("Annuler"_t),
      closeButton (style::Icon::Close, "Fermer (Échap)"_t, c), ctx (c)
{
    setWantsKeyboardFocus (true);
    setVisible (false);
    text.setMultiLine (true, false);
    text.setReturnKeyStartsNewLine (true);
    text.setScrollbarsShown (true);
    text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 14.0f, juce::Font::plain));
    text.addKeyListener (this);
    text.onEscapeKey = [this] { close(); };
    addAndMakeVisible (text);
    for (auto* b : { &stampButton, &earlierButton, &laterButton, &playButton, &saveButton, &cancelButton }) addAndMakeVisible (b);
    addAndMakeVisible (closeButton);
    stampButton.setTooltip ("La ligne du curseur prend la position de lecture, puis le curseur passe à la ligne suivante (Cmd / Ctrl + Entrée)"_t);
    stampButton.onClick = [this] { stampCurrentLine (ctx.engine().getPositionSeconds()); };
    earlierButton.onClick = [this] { nudgeCurrentLine (-0.1); };
    laterButton.onClick = [this] { nudgeCurrentLine (0.1); };
    playButton.onClick = [this] { ctx.engine().togglePlayPause(); };
    saveButton.onClick = [this] { save(); };
    cancelButton.onClick = [this] { close(); };
    closeButton.onClick = [this] { close(); };
    offset.setSliderStyle (juce::Slider::LinearHorizontal);
    offset.setRange (-5000.0, 5000.0, 10.0);
    offset.setValue (0.0, juce::dontSendNotification);
    offset.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 24);
    offset.setTextValueSuffix (" ms");
    offset.setDoubleClickReturnValue (true, 0.0);
    offset.setTooltip ("Décalage global appliqué à toutes les lignes à l'enregistrement (négatif : les paroles arrivent plus tôt)"_t);
    addAndMakeVisible (offset);
}

LyricsEditor::~LyricsEditor() { text.removeKeyListener (this); }

void LyricsEditor::open (bool sync)
{
    const auto* t = ctx.currentTrack();
    if (t == nullptr) return;
    target = lyricsFileFor (*t);
    if (target == juce::File())
    {
        ctx.showMessage ("Paroles modifiables pour les fichiers locaux seulement"_t);
        return;
    }
    syncMode = sync;
    title = (sync ? "Synchronisation des paroles"_t : "Modifier les paroles"_t) + " — " + t->title;
    text.setText (editableLyrics (*t), false);
    offset.setValue (0.0, juce::dontSendNotification);
    setVisible (true);
    toFront (true);
    resized();
    text.grabKeyboardFocus();
    setCurrentLine (0);
    startTimerHz (10);
    timerCallback();
}

void LyricsEditor::close()
{
    if (! isVisible()) return;
    stopTimer();
    setVisible (false);
    if (auto* p = getParentComponent()) p->grabKeyboardFocus();
}

bool LyricsEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

bool LyricsEditor::keyPressed (const juce::KeyPress& k, juce::Component*)
{
    if (k.getKeyCode() == juce::KeyPress::returnKey && k.getModifiers().isCommandDown())
    {
        stampCurrentLine (ctx.engine().getPositionSeconds());
        return true;
    }
    return false;
}

void LyricsEditor::timerCallback()
{
    const auto p = formatLrcTime (ctx.engine().getPositionSeconds());
    if (p != positionText) { positionText = p; repaint (panel); }
}

int LyricsEditor::currentLine() const
{
    const auto before = text.getText().substring (0, text.getCaretPosition());
    return before.length() - before.removeCharacters ("\n").length();
}

void LyricsEditor::setCurrentLine (int line)
{
    const auto all = text.getText();
    int pos = 0;
    for (int i = 0; i < line && pos >= 0; ++i)
    {
        pos = all.indexOfChar (pos, '\n');
        if (pos >= 0) ++pos;
    }
    text.setCaretPosition (pos < 0 ? all.length() : pos);
}

void LyricsEditor::replaceLine (int line, const juce::String& newText, bool moveToNext)
{
    auto lines = juce::StringArray::fromLines (text.getText());
    if (line < 0 || line >= lines.size()) return;
    lines.set (line, newText);
    text.setText (lines.joinIntoString ("\n"), false);
    // the next line that holds words (blank lines and [ar:] tags are skipped)
    int next = line;
    if (moveToNext)
        for (int i = line + 1; i < lines.size(); ++i)
            if (const auto s = lines[i].trim(); s.isNotEmpty() && (lrcLineTime (s) >= 0.0 || ! s.startsWithChar ('['))) { next = i; break; }
    setCurrentLine (next);
}

void LyricsEditor::stampCurrentLine (double seconds)
{
    const int line = currentLine();
    replaceLine (line, stampLrcLine (juce::StringArray::fromLines (text.getText())[line], seconds), true);
}

void LyricsEditor::nudgeCurrentLine (double seconds)
{
    const int line = currentLine();
    const auto s = juce::StringArray::fromLines (text.getText())[line];
    if (const double t = lrcLineTime (s); t >= 0.0) replaceLine (line, stampLrcLine (s, t + seconds), false);
}

bool LyricsEditor::save()
{
    const auto* t = ctx.currentTrack();
    juce::String error;
    const auto lrc = offset.getValue() != 0.0 ? shiftLrc (text.getText(), offset.getValue() / 1000.0) : text.getText();
    if (t == nullptr || ! saveLyrics (*t, lrc, error))
    {
        ctx.showMessage (error.isNotEmpty() ? error : juce::String ("Aucun morceau en cours"_t));
        return false;
    }
    ctx.reloadLyrics();
    ctx.showMessage ("Paroles enregistrées : "_t + target.getFileName());
    close();
    return true;
}

void LyricsEditor::resized()
{
    panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (860, getWidth() - 48), juce::jmin (720, getHeight() - 40));
    closeButton.setBounds (panel.getRight() - 52, panel.getY() + 14, 36, 36);
    auto r = panel.reduced (24, 20);
    r.removeFromTop (70);
    auto bottom = r.removeFromBottom (34);
    saveButton.setBounds (bottom.removeFromRight (140));
    bottom.removeFromRight (8);
    cancelButton.setBounds (bottom.removeFromRight (110));
    playButton.setBounds (bottom.removeFromLeft (140));
    r.removeFromBottom (12);
    auto sync = r.removeFromBottom (34);
    stampButton.setBounds (sync.removeFromLeft (250));
    sync.removeFromLeft (8);
    earlierButton.setBounds (sync.removeFromLeft (110));
    sync.removeFromLeft (6);
    laterButton.setBounds (sync.removeFromLeft (110));
    sync.removeFromLeft (16);
    offset.setBounds (sync.withTrimmedLeft (130));
    r.removeFromBottom (12);
    text.setBounds (r);
}

void LyricsEditor::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    juce::Path p;
    p.addRoundedRectangle (panel.toFloat(), 14.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.5f), 28, { 0, 10 }).drawForPath (g, p);
    g.setColour (t.surface());
    g.fillPath (p);
    g.setColour (t.border());
    g.strokePath (p, juce::PathStrokeType (1.0f));
    g.setColour (t.textCol());
    g.setFont (style::font (20.0f, true));
    g.drawText (title, panel.getX() + 24, panel.getY() + 16, panel.getWidth() - 220, 28, juce::Justification::centredLeft, true);
    g.setColour (t.accent());
    g.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::bold));
    g.drawText (positionText.removeCharacters ("[]"), panel.getRight() - 170, panel.getY() + 16, 110, 28, juce::Justification::centredRight);
    g.setColour (t.textDim());
    g.setFont (style::font (13.0f));
    g.drawText (syncMode ? "Lancez la lecture puis « Caler la ligne » (Cmd / Ctrl + Entrée) à chaque début de ligne. Enregistré dans un .lrc à côté du fichier audio, qui n'est jamais modifié."_t
                         : "Une ligne par vers ; [mm:ss.xx] en tête de ligne pour la synchroniser. Enregistré dans un .lrc à côté du fichier audio, qui n'est jamais modifié."_t,
                panel.getX() + 24, panel.getY() + 46, panel.getWidth() - 48, 20, juce::Justification::centredLeft, true);
    const auto sync = offset.getBounds();
    g.setColour (t.textCol());
    g.drawText ("Décalage global"_t, sync.getX() - 126, sync.getY(), 122, sync.getHeight(), juce::Justification::centredRight);
}

} // namespace nx
