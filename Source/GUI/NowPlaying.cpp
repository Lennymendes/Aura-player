// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "NowPlaying.h"
#include "../Ext/PluginManager.h"

namespace nx
{

//==============================================================================
SignalPathView::SignalPathView (AppContext& c, bool comp) : ctx (c), compact (comp)
{
    setInterceptsMouseClicks (false, false);
    refresh();
    startTimerHz (2);
}

int SignalPathView::getIdealHeight() const
{
    // compact: header 20 + overall 22 + 36 per stage (title and detail on two tight lines)
    return compact ? 46 + (int) path.nodes.size() * 36 : 56 + (int) path.nodes.size() * 54;
}

void SignalPathView::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    auto r = getLocalBounds().toFloat().reduced (compact ? 2.0f : 4.0f);
    const auto overall = style::qualityColour (t, path.overall);

    g.setColour (t.textDim());
    g.setFont (style::font (compact ? 10.0f : 11.5f, true));
    g.drawText ("CHEMIN DU SIGNAL"_t, r.removeFromTop (compact ? 14.0f : 18.0f), juce::Justification::centredLeft);
    if (path.nodes.empty())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (compact ? 12.0f : 13.0f));
        g.drawText ("Aucune lecture en cours"_t, r.removeFromTop (22), juce::Justification::centredLeft);
        return;
    }
    auto head = r.removeFromTop (compact ? 22.0f : 28.0f);
    g.setColour (overall);
    g.fillEllipse (head.removeFromLeft (compact ? 10.0f : 12.0f).withSizeKeepingCentre (8, 8));
    head.removeFromLeft (6);
    g.setFont (style::font (compact ? 13.0f : 15.0f, true));
    g.drawText (toString (path.overall), head, juce::Justification::centredLeft, true);
    r.removeFromTop (compact ? 2.0f : 6.0f);

    const float step = compact ? 36.0f : 54.0f;
    const float x = r.getX() + (compact ? 4.0f : 6.0f);
    const float ledSize = compact ? 7.0f : 10.0f;
    for (size_t i = 0; i < path.nodes.size(); ++i)
    {
        const auto& n = path.nodes[i];
        auto row = r.removeFromTop (step);
        const auto c = style::qualityColour (t, n.quality);
        if (i + 1 < path.nodes.size())
        {
            g.setColour (c.withAlpha (0.4f));
            g.fillRect (x - 0.75f, row.getY() + (compact ? 10.0f : 14.0f), 1.5f, step - (compact ? 4.0f : 8.0f));
        }
        // LED: diode in the colour of the stage's quality
        const auto led = juce::Rectangle<float> (ledSize, ledSize).withCentre ({ x, row.getY() + (compact ? 7.0f : 9.0f) });
        if (! compact)
        {
            g.setGradientFill (juce::ColourGradient (c.withAlpha (0.55f), led.getCentreX(), led.getCentreY(), c.withAlpha (0.0f), led.getCentreX() + 11.0f, led.getCentreY(), true));
            g.fillEllipse (led.expanded (7.0f));
        }
        g.setColour (c);
        g.fillEllipse (led);
        auto text = row.withTrimmedLeft (compact ? 16.0f : 22.0f);
        if (compact)
        {
            // line 1: STAGE (dim, small caps) then the title; line 2: the detail, one tight line
            auto line = text.removeFromTop (16);
            g.setColour (t.textDim());
            g.setFont (style::font (9.5f, true));
            const auto stage = style::upper (tr (n.stage));
            const int sw = juce::jmin (88, juce::roundToInt (style::textWidth (style::font (9.5f, true), stage)) + 8);
            g.drawText (stage, line.removeFromLeft ((float) sw), juce::Justification::centredLeft, true);
            g.setColour (t.textCol());
            g.setFont (style::font (12.0f, true));
            g.drawText (n.title, line, juce::Justification::centredLeft, true);
            g.setColour (t.textDim());
            g.setFont (style::font (10.5f));
            g.drawText (n.detail, text.removeFromTop (14), juce::Justification::centredLeft, true);
            continue;
        }
        g.setColour (t.textDim());
        g.setFont (style::font (11.0f, true));
        g.drawText (style::upper (tr (n.stage)), text.removeFromTop (14), juce::Justification::centredLeft);
        g.setColour (t.textCol());
        g.setFont (style::font (13.5f, true));
        g.drawText (n.title, text.removeFromTop (17), juce::Justification::centredLeft, true);
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawText (n.detail, text.removeFromTop (16), juce::Justification::centredLeft, true);
    }
}

//==============================================================================
LyricsView::LyricsView (AppContext& c) : ctx (c)
{
    searchButton.setButtonText ("Rechercher des paroles en ligne"_t);
    searchButton.setTooltip ("LRCLIB (lrclib.net) : titre, artiste, album et durée sont envoyés ; rien n'est écrit dans vos fichiers"_t);
    searchButton.onClick = [this] { ctx.searchLyricsOnline(); };
    addChildComponent (searchButton);
    startTimerHz (60);
}

void LyricsView::resized()
{
    layoutLines();
    searchButton.setBounds (20, juce::jmin (getHeight() - 44, getHeight() / 2 + 30), juce::jmin (getWidth() - 40, 300), 34);
}

void LyricsView::setLyrics (const Lyrics& l)
{
    // the same lyrics again (a new offset): keep the place, no jump back to the top
    const bool same = l.synced == lyrics.synced && l.lines.size() == lyrics.lines.size() && l.plain == lyrics.plain
                      && (l.lines.empty() || l.lines.back().text == lyrics.lines.back().text);
    lyrics = l;
    searchButton.setVisible (l.isEmpty() && ctx.currentTrack() != nullptr && statusText != "Recherche des paroles en ligne…"_t);
    if (! same)
    {
        current = -1;
        scroll = targetScroll = manualOffset = 0.0f;
    }
    layoutLines();
    repaint();
}

double LyricsView::lyricsTime() const
{
    return (fixedTime >= 0.0 ? fixedTime : ctx.engine().getPositionSeconds()) + lyrics.offset;
}

void LyricsView::layoutLines()
{
    lineBounds.clear();
    const auto& t = ctx.theme();
    const float size = t.number ("--nx-lyrics-size", 30.0f);
    const float w = (float) getWidth() - 20.0f;
    if (w <= 0) return;
    float y = 0.0f;
    auto measure = [&] (const juce::String& text, float fontSize)
    {
        juce::AttributedString as;
        as.append (text.isEmpty() ? juce::String::fromUTF8 ("\xe2\x99\xaa") : text, style::font (fontSize, true));
        as.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl;
        tl.createLayout (as, w);
        return tl.getHeight();
    };
    if (lyrics.synced)
        for (auto& l : lyrics.lines)
        {
            const float h = measure (l.text, size) + size * 0.55f;
            lineBounds.push_back ({ 10.0f, y, w, h });
            y += h;
        }
    else if (lyrics.plain.isNotEmpty())
        lineBounds.push_back ({ 10.0f, 0.0f, w, measure (lyrics.plain, size * 0.62f) + 40.0f });
}

void LyricsView::timerCallback()
{
    perf::retune (*this, 60, 10);
    if (! isShowing() || getWidth() <= 0) return;
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    if (lyrics.synced && ! lineBounds.empty())
    {
        const int idx = lyrics.indexAt (lyricsTime() + 0.15);
        if (idx != current) current = idx;
        const int c = juce::jmax (0, current);
        if (now - lastManual > 3.0) manualOffset *= 0.9f;
        targetScroll = lineBounds[(size_t) c].getCentreY() - (float) getHeight() * 0.36f + manualOffset;
    }
    else
    {
        targetScroll = manualOffset;
    }
    const float speed = 0.16f * ctx.theme().number ("--nx-animation-speed", 1.0f);
    if (std::abs (targetScroll - scroll) > 0.3f)
    {
        scroll += (targetScroll - scroll) * juce::jlimit (0.02f, 1.0f, speed);
        repaint();
    }
    else if (lyrics.synced) repaint();
}

void LyricsView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    manualOffset -= w.deltaY * 220.0f;
    lastManual = juce::Time::getMillisecondCounterHiRes() / 1000.0;
}

void LyricsView::mouseUp (const juce::MouseEvent& e)
{
    if (! lyrics.synced) return;
    for (size_t i = 0; i < lineBounds.size(); ++i)
        if (lineBounds[i].translated (0, -scroll).contains (e.position))
        {
            ctx.engine().seek (lyrics.lines[i].time);
            manualOffset = 0.0f;
            return;
        }
}

void LyricsView::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    const float size = t.number ("--nx-lyrics-size", 30.0f);
    if (lyrics.isEmpty())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (18.0f, true));
        auto area = getLocalBounds().reduced (20);
        if (searchButton.isVisible()) area = area.withBottom (searchButton.getY() - 8);
        g.drawFittedText (statusText.isNotEmpty() ? statusText : "Pas de paroles pour ce morceau"_t,
                          area, searchButton.isVisible() ? juce::Justification::bottomLeft : juce::Justification::centredLeft, 3);
        return;
    }
    const auto active = t.colour ("--nx-lyrics-active", t.textCol());
    const auto inactive = t.colour ("--nx-lyrics-inactive", t.textCol().withAlpha (0.3f));

    if (! lyrics.synced)
    {
        juce::AttributedString as;
        as.append (lyrics.plain, style::font (size * 0.62f, true), active.withAlpha (0.85f));
        as.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl;
        tl.createLayout (as, (float) getWidth() - 20.0f);
        tl.draw (g, { 10.0f, 20.0f - scroll, (float) getWidth() - 20.0f, tl.getHeight() });
        return;
    }

    const int current = lyrics.indexAt (lyricsTime() + 0.15);   // the line at this very frame (the timer only scrolls)
    for (size_t i = 0; i < lineBounds.size(); ++i)
    {
        auto b = lineBounds[i].translated (0, -scroll);
        if (b.getBottom() < -50 || b.getY() > (float) getHeight() + 50) continue;
        const int dist = std::abs ((int) i - current);
        const bool isCurrent = (int) i == current;
        auto colour = isCurrent ? active : inactive.withMultipliedAlpha (juce::jmax (0.35f, 1.0f - (float) dist * 0.12f));
        const auto text = lyrics.lines[i].text.isEmpty() ? juce::String::fromUTF8 ("\xe2\x99\xaa") : lyrics.lines[i].text;
        juce::AttributedString as;
        as.append (text, style::font (size, true), colour);
        as.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout tl;
        tl.createLayout (as, b.getWidth());
        if (isCurrent)
        {
            // soft glow behind the active line
            g.setColour (t.accent().withAlpha (0.10f));
            g.fillRoundedRectangle (b.withHeight (tl.getHeight() + 12.0f).translated (-8.0f, -6.0f).withWidth (juce::jmin (b.getWidth(), tl.getWidth() + 24.0f)), 12.0f);
        }
        const double sung = isCurrent ? lyrics.sungCharacters ((int) i, lyricsTime()) : -1.0;
        if (sung < 0.0)
        {
            tl.draw (g, b.withHeight (tl.getHeight()));
            continue;
        }
        // Enhanced LRC: the line in a soft tint, the sung part in full colour up to the current point of the word
        // (clipped glyph by glyph, sub-pixel, so the fill glides instead of jumping a word at a time)
        juce::AttributedString dim;
        dim.append (text, style::font (size, true), active.withMultipliedAlpha (0.42f));
        dim.setWordWrap (juce::AttributedString::byWord);
        juce::TextLayout dimLayout;
        dimLayout.createLayout (dim, b.getWidth());
        dimLayout.draw (g, b.withHeight (tl.getHeight()));
        juce::Path clip;
        for (int li = 0; li < tl.getNumLines(); ++li)
        {
            const auto& line = tl.getLine (li);
            const float top = b.getY() + line.lineOrigin.y - line.ascent, height = line.ascent + line.descent;
            for (auto* run : line.runs)
                for (int k = 0; k < run->glyphs.size(); ++k)
                {
                    const double ch = run->stringRange.getStart() + k;
                    if (ch >= sung) break;
                    const auto& gl = run->glyphs.getReference (k);
                    const float w = (float) juce::jmin (1.0, sung - ch) * gl.width;
                    clip.addRectangle (b.getX() + line.lineOrigin.x + gl.anchor.x, top, w + 0.01f, height);
                }
        }
        juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (clip);
        tl.draw (g, b.withHeight (tl.getHeight()));
    }
}

//==============================================================================
NowPlayingPage::NowPlayingPage (AppContext& c)
    : ctx (c), favButton (style::Icon::HeartOutline, "Ajouter aux favoris / retirer"_t, c),
      infoButton (style::Icon::Info, "Informations détaillées (format, étiquettes, fichier)"_t, c),
      studioViewButton (style::Icon::Meter, "Studio View : DR, True Peak, Hi-Res, spectre en direct"_t, c),
      lyricsMenuButton (style::Icon::Edit, "Paroles : modifier, synchroniser"_t, c),
      artwork (c, 1024), lyricsView (c), signalPath (c, true), pluginSlot (c, "nowplaying.side")
{
    favButton.onClick = [this] { ctx.toggleCurrentFavourite(); };
    addChildComponent (favButton);
    addChildComponent (infoButton);
    addChildComponent (studioViewButton);
    studioViewButton.onClick = [this] { ctx.showStudioView(); };
    infoButton.onClick = [this] { if (const auto* t = ctx.currentTrack()) ctx.showDetails ({ *t }); };
    artwork.setOnClick ([this]
    {
        if (const auto* t = ctx.currentTrack()) ctx.showArtwork (t->artworkKey, t->album.isNotEmpty() ? t->album : t->title, t->displayArtist());
    });
    artwork.setTooltip ("Afficher la pochette en grand"_t);
    artwork.cornerRadius = 16.0f;
    addAndMakeVisible (artwork);
    addAndMakeVisible (lyricsView);
    lyricsMenuButton.onClick = [this] { showLyricsMenu(); };
    addChildComponent (lyricsMenuButton);
    addAndMakeVisible (signalPath);
    addAndMakeVisible (pluginSlot);
    trackChanged();
}

void NowPlayingPage::trackChanged()
{
    if (const auto* t = ctx.currentTrack())
        artwork.setArtwork (t->artworkKey, t->album.isNotEmpty() ? t->album : t->title);
    else
        artwork.setArtwork ({}, "NX");
    signalPath.refresh();
    favouriteChanged();
    repaint();
}

void NowPlayingPage::favouriteChanged()
{
    syncHeart (favButton, ctx.currentTrack());
    infoButton.setVisible (ctx.currentTrack() != nullptr);
    studioViewButton.setVisible (ctx.currentTrack() != nullptr);
    lyricsMenuButton.setVisible (showLyrics && ctx.currentTrack() != nullptr);
    placeHeart();
}

void NowPlayingPage::placeHeart()
{
    // right after the centred title (same font as paint), clamped inside the info area
    const auto* t = ctx.currentTrack();
    if (t == nullptr || infoArea.isEmpty()) return;
    const int w = juce::jmin ((int) style::textWidth (style::font (24.0f, true), t->title), infoArea.getWidth() - 140);
    const int x = juce::jmin (infoArea.getCentreX() + w / 2 + 8, infoArea.getRight() - 90);
    favButton.setBounds (x, infoArea.getY() + 2, 28, 28);
    infoButton.setBounds (favButton.getRight() + 2, infoArea.getY() + 2, 28, 28);
    studioViewButton.setBounds (infoButton.getRight() + 2, infoArea.getY() + 2, 28, 28);
}

void NowPlayingPage::resized()
{
    auto r = getLocalBounds().reduced (32, 24);
    auto left = r.removeFromLeft (juce::jmin (r.getWidth() * 40 / 100, 520));
    r.removeFromLeft (40);

    // left: artwork, title block, signal path
    const int pathH = juce::jmin (signalPath.getIdealHeight(), juce::jmax (120, r.getHeight() * 45 / 100));
    const int art = juce::jmax (140, juce::jmin (left.getWidth(), left.getHeight() - 84 - pathH - 16));
    artwork.setBounds (left.removeFromTop (art).withSizeKeepingCentre (art, art));
    left.removeFromTop (10);
    infoArea = left.removeFromTop (74);
    placeHeart();
    left.removeFromTop (12);
    signalPath.setVisible (true);
    signalPath.setBounds (left.removeFromTop (juce::jmin (left.getHeight(), pathH)));

    // right: lyrics, plug-ins below
    const int ph = pluginSlot.isEmpty() ? 0 : juce::jmin (pluginSlot.getPreferredHeight(), r.getHeight() / 3);
    pluginSlot.setVisible (ph > 0);
    pluginSlot.setBounds (r.removeFromBottom (ph));
    if (ph > 0) r.removeFromBottom (16);
    lyricsView.setVisible (showLyrics);
    lyricsView.setBounds (r);
    lyricsMenuButton.setVisible (showLyrics && ctx.currentTrack() != nullptr);
    lyricsMenuButton.setBounds (r.getRight() - 44, r.getBottom() - 44, 36, 36);
    lyricsMenuButton.toFront (false);
}

void NowPlayingPage::showLyricsMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "Modifier les paroles"_t);
    m.addItem (2, "Synchronisation"_t);
    // quick correction for lyrics a little off (another pressing, a remaster): per track, the files untouched
    const int offset = ctx.getLyricsOffsetMs();
    juce::PopupMenu shift;
    shift.addItem (10, "Plus tôt de 500 ms"_t);
    shift.addItem (11, "Plus tôt de 100 ms"_t);
    shift.addItem (12, "Plus tard de 100 ms"_t);
    shift.addItem (13, "Plus tard de 500 ms"_t);
    shift.addSeparator();
    shift.addItem (14, "Aucun décalage"_t, offset != 0);
    m.addSeparator();
    m.addItem (3, "Rechercher des paroles en ligne"_t);
    if (ctx.showsOnlineLyrics())
    {
        const auto* tr = ctx.currentTrack();
        const auto why = tr != nullptr ? lyricsFileBlockedReason (*tr) : juce::String();
        m.addItem (4, why.isEmpty() ? "Enregistrer en .lrc à côté du fichier"_t : "Enregistrer en .lrc : "_t + why, why.isEmpty());
    }
    m.addSeparator();
    m.addSubMenu ("Décalage des paroles"_t + (offset != 0 ? " (" + juce::String (offset > 0 ? "+" : "") + juce::String (offset) + " ms)" : juce::String()), shift);
    juce::Component::SafePointer<NowPlayingPage> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&lyricsMenuButton), [safe] (int id)
    {
        if (safe == nullptr || id <= 0) return;
        if (id <= 2) { safe->ctx.showLyricsEditor (id == 2); return; }
        if (id == 3) { safe->ctx.searchLyricsOnline(); return; }
        if (id == 4)
        {
            juce::String error;
            if (! safe->ctx.saveOnlineLyricsBeside (error))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Paroles"_t, error);
            return;
        }
        const int steps[] = { 500, 100, -100, -500, 0 };
        if (id >= 10 && id <= 14) safe->ctx.nudgeLyricsOffset (steps[id - 10]);
    });
}

void NowPlayingPage::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    auto r = infoArea;
    if (const auto* tr = ctx.currentTrack())
    {
        g.setColour (t.textCol());
        g.setFont (style::font (24.0f, true));
        g.drawText (tr->title, r.removeFromTop (32).withSizeKeepingCentre (infoArea.getWidth() - 140, 32), juce::Justification::centred, true);
        g.setColour (t.textDim());
        g.setFont (style::font (16.0f));
        g.drawText (tr->displayArtist() + (tr->album.isNotEmpty() ? " — "_t + tr->album : juce::String()), r.removeFromTop (22), juce::Justification::centred, true);
        const auto plan = ctx.engine().getCurrentPlan();
        g.setFont (style::font (13.0f));
        g.setColour (t.accent());
        if (plan.source.sampleRate > 0) g.drawText (plan.source.describe(), r.removeFromTop (20), juce::Justification::centred, true);
    }
    else
    {
        g.setColour (t.textDim());
        g.setFont (style::font (18.0f, true));
        g.drawText ("Rien en lecture"_t, r, juce::Justification::centred);
    }
}

} // namespace nx
