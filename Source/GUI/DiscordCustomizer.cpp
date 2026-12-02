// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "DiscordCustomizer.h"
#include "Artwork.h"

namespace nx
{

namespace
{
    const char* const modeIds[] = { "remaining", "elapsed", "hidden" };
    juce::String clock (double s)
    {
        const int t = juce::jmax (0, (int) s);
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }
}

DiscordCustomizer::DiscordCustomizer (AppContext& c)
    : showAlbum ("Afficher le nom de l'album"_t), onlineCovers ("Pochettes en ligne (Cover Art Archive, iTunes)"_t),
      doneButton ("Terminé"_t), closeButton (style::Icon::Close, "Fermer (Échap)"_t, c), ctx (c)
{
    setWantsKeyboardFocus (true);
    setVisible (false);
    for (auto* e : { &details, &state })
    {
        e->setFont (style::font (15.0f));
        e->onTextChange = [this] { save(); };
        addAndMakeVisible (e);
    }
    details.setTextToShowWhenEmpty ("{title}", ctx.theme().textDim());
    state.setTextToShowWhenEmpty ("{artist}", ctx.theme().textDim());
    timestamps.addItemList ({ "Temps restant"_t, "Temps écoulé"_t, "Masqué"_t }, 1);
    timestamps.onChange = [this] { save(); };
    showAlbum.onClick = [this] { save(); };
    onlineCovers.onClick = [this] { save(); };
    onlineCovers.setTooltip ("Désactivé par défaut : aucune requête. Activé : l'adresse publique de la pochette (Cover Art Archive si le fichier porte "
                             "l'identifiant MusicBrainz de l'album, sinon recherche iTunes avec l'artiste et l'album) est donnée à Discord. Sinon, le logo Aura."_t);
    doneButton.onClick = [this] { close(); };
    closeButton.onClick = [this] { close(); };
    for (auto* b : std::initializer_list<juce::Component*> { &timestamps, &showAlbum, &onlineCovers, &doneButton, &closeButton }) addAndMakeVisible (b);
}

void DiscordCustomizer::open()
{
    const auto cfg = DiscordConfig::fromVar (ctx.settings().get ("discord"));
    details.setText (cfg.details, false);
    state.setText (cfg.state, false);
    timestamps.setSelectedItemIndex (cfg.timestamps == "elapsed" ? 1 : cfg.timestamps == "hidden" ? 2 : 0, juce::dontSendNotification);
    showAlbum.setToggleState (cfg.showAlbum, juce::dontSendNotification);
    onlineCovers.setToggleState (cfg.onlineCovers, juce::dontSendNotification);
    setVisible (true);
    toFront (true);
    resized();
    startTimerHz (2);
    timerCallback();
}

void DiscordCustomizer::close()
{
    if (! isVisible()) return;
    stopTimer();
    setVisible (false);
    if (auto* p = getParentComponent()) p->grabKeyboardFocus();
}

bool DiscordCustomizer::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey) { close(); return true; }
    return false;
}

void DiscordCustomizer::save()
{
    auto v = ctx.settings().get ("discord");
    if (! v.isObject()) v = juce::var (new juce::DynamicObject());
    auto* o = v.getDynamicObject();
    o->setProperty ("details", details.getText().isNotEmpty() ? details.getText() : juce::String ("{title}"));
    o->setProperty ("state", state.getText().isNotEmpty() ? state.getText() : juce::String ("{artist}"));
    o->setProperty ("timestamps", modeIds[juce::jlimit (0, 2, timestamps.getSelectedItemIndex())]);
    o->setProperty ("showAlbum", showAlbum.getToggleState());
    o->setProperty ("onlineCovers", onlineCovers.getToggleState());
    ctx.settings().set ("discord", v);
    repaint();
}

void DiscordCustomizer::timerCallback()
{
    status = ctx.discordStatus();
    repaint();
}

juce::StringArray DiscordCustomizer::previewLines() const
{
    const auto cfg = DiscordConfig::fromVar (ctx.settings().get ("discord"));
    auto info = ctx.currentPresence();
    if (! info.hasTrack) { info.hasTrack = true; info.title = "Titre"_t; info.artist = "Artiste"_t; info.album = "Album"_t; info.format = "FLAC 24/192"; info.duration = 240.0; info.position = 75.0; info.playing = true; }
    juce::StringArray lines { "Écoute Aura"_t, expandPresenceTemplate (cfg.details, info), expandPresenceTemplate (cfg.state, info) };
    if (cfg.showAlbum && info.album.isNotEmpty()) lines.add (info.album);
    if (! info.playing) lines.add ("En pause"_t);
    else if (cfg.timestamps == "remaining" && info.duration > 0.0) lines.add (clock (info.position) + " / " + clock (info.duration));
    else if (cfg.timestamps != "hidden") lines.add (clock (info.position) + " " + "écoulé"_t);
    return lines;
}

void DiscordCustomizer::resized()
{
    panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (900, getWidth() - 48), juce::jmin (560, getHeight() - 40));
    closeButton.setBounds (panel.getRight() - 52, panel.getY() + 14, 36, 36);
    auto r = panel.reduced (24, 20);
    r.removeFromTop (60);
    auto bottom = r.removeFromBottom (34);
    doneButton.setBounds (bottom.removeFromRight (140));
    r.removeFromBottom (12);
    auto left = r.removeFromLeft (r.getWidth() / 2 - 12);
    r.removeFromLeft (24);
    preview = r.withHeight (juce::jmin (r.getHeight(), 200));
    auto field = [&left] (int h) { left.removeFromTop (22); auto f = left.removeFromTop (h); left.removeFromTop (10); return f; };
    details.setBounds (field (32));
    state.setBounds (field (32));
    left.removeFromTop (22);                                    // variables help line
    timestamps.setBounds (field (30));
    showAlbum.setBounds (left.removeFromTop (28));
    onlineCovers.setBounds (left.removeFromTop (28));
}

void DiscordCustomizer::paint (juce::Graphics& g)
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
    g.drawText ("Personnaliser Discord"_t, panel.getX() + 24, panel.getY() + 18, panel.getWidth() - 100, 28, juce::Justification::centredLeft, true);
    g.setColour (t.textDim());
    g.setFont (style::font (13.0f));
    g.drawText (status, panel.getX() + 24, panel.getY() + 44, panel.getWidth() - 100, 18, juce::Justification::centredLeft, true);
    auto label = [&] (juce::Component& c, const juce::String& text)
    {
        g.drawText (text, c.getX(), c.getY() - 21, c.getWidth(), 18, juce::Justification::centredLeft, true);
    };
    g.setColour (t.textCol());
    label (details, "Détails (1re ligne)"_t);
    label (state, "État (2e ligne)"_t);
    label (timestamps, "Horodatage"_t);
    g.setColour (t.textDim());
    g.drawText ("Variables : {title} {artist} {album} {format} {dac}"_t, state.getX(), state.getBottom() + 4, state.getWidth(), 18, juce::Justification::centredLeft, true);
    paintPreview (g, preview);
}

void DiscordCustomizer::paintPreview (juce::Graphics& g, juce::Rectangle<int> r)
{
    // a Discord-like card, dark whatever the Aura theme
    g.setColour (juce::Colour (0xff232428));
    g.fillRoundedRectangle (r.toFloat(), 10.0f);
    const auto lines = previewLines();
    auto in = r.reduced (16);
    g.setColour (juce::Colour (0xffdbdee1));
    g.setFont (style::font (11.5f, true));
    g.drawText (lines[0].toUpperCase(), in.removeFromTop (18), juce::Justification::centredLeft);
    in.removeFromTop (8);
    auto img = in.removeFromLeft (96).withHeight (96);
    in.removeFromLeft (14);
    const auto cfg = DiscordConfig::fromVar (ctx.settings().get ("discord"));
    juce::Image art;
    if (const auto* tr = ctx.currentTrack(); tr != nullptr && cfg.onlineCovers && tr->artworkKey.isNotEmpty()) art = ctx.artwork().get (tr->artworkKey, 200);
    if (art.isValid()) g.drawImage (art, img.toFloat(), juce::RectanglePlacement::fillDestination);
    else
    {
        g.setColour (ctx.theme().accent());
        g.fillRoundedRectangle (img.toFloat(), 8.0f);
        g.setColour (juce::Colours::white);
        g.setFont (style::font (40.0f, true));
        g.drawText ("A", img, juce::Justification::centred);
    }
    g.setColour (juce::Colours::white);
    g.setFont (style::font (15.0f, true));
    g.drawText (lines[1], in.removeFromTop (22), juce::Justification::centredLeft, true);
    g.setColour (juce::Colour (0xffb5bac1));
    g.setFont (style::font (13.5f));
    for (int i = 2; i < lines.size(); ++i)
    {
        const bool progress = i == lines.size() - 1 && lines[i].contains (" / ");
        auto row = in.removeFromTop (20);
        if (progress)
        {
            in.removeFromTop (4);
            auto bar = row.withHeight (4).withY (row.getY() + 8).toFloat();
            const auto pos = lines[i].upToFirstOccurrenceOf (" / ", false, false), dur = lines[i].fromFirstOccurrenceOf (" / ", false, false);
            auto secs = [] (const juce::String& s) { return s.upToFirstOccurrenceOf (":", false, false).getIntValue() * 60 + s.fromFirstOccurrenceOf (":", false, false).getIntValue(); };
            const float frac = secs (dur) > 0 ? juce::jlimit (0.0f, 1.0f, (float) secs (pos) / (float) secs (dur)) : 0.0f;
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (juce::Colours::white);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 2.0f);
            g.setColour (juce::Colour (0xffb5bac1));
            g.setFont (style::font (11.5f));
            auto times = in.removeFromTop (16);
            g.drawText (pos, times, juce::Justification::centredLeft);
            g.drawText (dur, times, juce::Justification::centredRight);
        }
        else g.drawText (lines[i], row, juce::Justification::centredLeft, true);
    }
}

} // namespace nx
