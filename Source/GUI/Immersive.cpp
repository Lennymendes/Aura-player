// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "Immersive.h"
#include "../Ext/AudioAnalyzer.h"
#include "../Engine/DeviceProfiles.h"
#include "../Audio/AudioDecoder.h"
#include "../Core/ImageDecode.h"

namespace nx
{

//==============================================================================
void ImmersiveConfig::apply (const juce::var& json, const juce::String& origin)
{
    auto* o = json.getDynamicObject();
    if (o == nullptr) return;
    bool any = false;
    auto boolKey = [&] (const char* key, bool& field)
    {
        if (o->hasProperty (key)) { field = (bool) o->getProperty (key); any = true; }
    };
    if (o->hasProperty ("layout"))
    {
        const auto l = o->getProperty ("layout").toString();
        if (styleIds().contains (l)) { layout = l; any = true; }
    }
    boolKey ("lyrics", lyrics);
    boolKey ("waveform", waveform);
    boolKey ("vu", vu);
    boolKey ("spectrum", spectrum);
    boolKey ("tech", tech);
    boolKey ("controls", controls);
    boolKey ("animatedCovers", animatedCovers);
    if (o->hasProperty ("artworkScale")) { artworkScale = juce::jlimit (0.5f, 1.4f, (float) o->getProperty ("artworkScale")); any = true; }
    if (o->hasProperty ("motion")) { motion = juce::jlimit (0.0f, 3.0f, (float) o->getProperty ("motion")); any = true; }
    if (o->hasProperty ("blur")) { blur = juce::jlimit (0.0f, 1.0f, (float) o->getProperty ("blur")); any = true; }
    if (o->hasProperty ("background"))
    {
        const auto b = o->getProperty ("background").toString();
        if (backgroundIds().contains (b)) { background = b; any = true; }
    }
    if (o->hasProperty ("brightness")) { brightness = juce::jlimit (0.1f, 1.0f, (float) o->getProperty ("brightness")); any = true; }
    if (any) source = origin;
}

void ImmersiveConfig::applyTheme (const Theme& t)
{
    auto* o = new juce::DynamicObject();
    juce::var v (o);
    auto flag = [&] (const char* css, const char* key)
    {
        const auto s = t.text (css).trim().toLowerCase();
        if (s.isEmpty()) return;
        o->setProperty (key, ! (s == "off" || s == "none" || s == "0" || s == "false" || s == "hidden"));
    };
    if (auto l = t.text ("--nx-immersive-layout").trim(); l.isNotEmpty()) o->setProperty ("layout", l);
    flag ("--nx-immersive-lyrics", "lyrics");
    flag ("--nx-immersive-waveform", "waveform");
    flag ("--nx-immersive-vu", "vu");
    flag ("--nx-immersive-spectrum", "spectrum");
    flag ("--nx-immersive-tech", "tech");
    if (t.text ("--nx-immersive-artwork-scale").isNotEmpty()) o->setProperty ("artworkScale", t.number ("--nx-immersive-artwork-scale", 1.0f));
    if (t.text ("--nx-immersive-motion").isNotEmpty()) o->setProperty ("motion", t.number ("--nx-immersive-motion", 1.0f));
    if (t.text ("--nx-immersive-blur").isNotEmpty()) o->setProperty ("blur", t.number ("--nx-immersive-blur", 1.0f));
    apply (v, juce::String ("thème"_t));
    // a theme can also ship immersive.json next to its theme.css
    if (t.folder.isDirectory())
        if (auto f = t.folder.getChildFile ("immersive.json"); f.existsAsFile())
            apply (juce::JSON::parse (f), juce::String ("thème"_t));
}

juce::var ImmersiveConfig::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("layout", layout);
    o->setProperty ("lyrics", lyrics);
    o->setProperty ("waveform", waveform);
    o->setProperty ("vu", vu);
    o->setProperty ("spectrum", spectrum);
    o->setProperty ("tech", tech);
    o->setProperty ("controls", controls);
    o->setProperty ("animatedCovers", animatedCovers);
    o->setProperty ("artworkScale", artworkScale);
    o->setProperty ("motion", motion);
    o->setProperty ("blur", blur);
    o->setProperty ("background", background);
    o->setProperty ("brightness", brightness);
    return juce::var (o);
}

ImmersiveConfig ImmersiveConfig::resolve (AppContext& ctx)
{
    ImmersiveConfig c;
    c.source = "défaut"_t;
    c.applyTheme (ctx.theme());
    c.apply (ctx.settings().get ("immersive"), "réglages"_t);
    c.apply (ctx.layout.getProperty ("immersive", {}), "plug-in");
    if (isPremiumStyle (c.layout) && ! ctx.isPremium()) c.layout = "split";          // Aura Free: Classique (the choice is kept)
    if (c.background == "image" && ! backgroundFile (ctx).existsAsFile()) c.background = "mesh";
    return c;
}

juce::File ImmersiveConfig::backgroundFile (AppContext& ctx) { return ctx.userDataDirectory().getChildFile ("Backgrounds").getChildFile ("immersive.png"); }

bool ImmersiveConfig::importBackground (AppContext& ctx, const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile() || file.getSize() > 80 * 1024 * 1024) { error = "Image introuvable ou trop lourde (80 Mo au plus)"_t; return false; }
    auto img = imagedec::decode (file);
    if (! img.isValid()) { error = "Ce fichier n'est pas une image PNG, JPG ou WebP lisible"_t; return false; }
    // kept at 2560 px at most: the background is drawn under a vignette, never larger than the screen
    if (juce::jmax (img.getWidth(), img.getHeight()) > 2560)
    {
        const double k = 2560.0 / juce::jmax (img.getWidth(), img.getHeight());
        img = img.rescaled (juce::roundToInt (img.getWidth() * k), juce::roundToInt (img.getHeight() * k), juce::Graphics::highResamplingQuality);
    }
    auto dest = backgroundFile (ctx);
    dest.getParentDirectory().createDirectory();
    juce::MemoryOutputStream png;
    if (! juce::PNGImageFormat().writeImageToStream (img, png) || ! dest.replaceWithData (png.getData(), png.getDataSize()))
    {
        error = "Impossible d'enregistrer l'image dans le dossier Aura"_t;
        return false;
    }
    return true;
}

juce::String immersiveStyleName (const juce::String& id)
{
    if (id == "centered") return "Sonoma";
    if (id == "minimal") return "Minimaliste"_t;
    if (id == "solarium") return "Solarium";
    if (id == "deck") return "Spectrum Deck";
    return "Classique"_t;
}

juce::String immersiveBackgroundName (const juce::String& id)
{
    if (id == "gradient") return "Dégradé pochette"_t;
    if (id == "blur") return "Pochette floutée"_t;
    if (id == "solid") return "Couleur unie"_t;
    if (id == "image") return "Image personnalisée"_t;
    if (id == "black") return "Noir pur (Vide)"_t;
    return "Par défaut : maillage dynamique"_t;
}

//==============================================================================
ImmersivePicker::ImmersivePicker (AppContext& c, Kind k) : ctx (c), kind (k) {}

juce::Rectangle<int> ImmersivePicker::cardBounds (int i) const
{
    const int n = kind == Kind::Style ? ImmersiveConfig::styleIds().size() : ImmersiveConfig::backgroundIds().size();
    const int gap = 12, w = juce::jmax (80, (getWidth() - gap * (n - 1)) / n);
    return { i * (w + gap), 0, w, getHeight() };
}

void ImmersivePicker::choose (int i)
{
    const auto ids = kind == Kind::Style ? ImmersiveConfig::styleIds() : ImmersiveConfig::backgroundIds();
    if (i < 0 || i >= ids.size()) return;
    const auto id = ids[i];
    auto store = [this] (const char* key, const juce::String& value)
    {
        auto o = ctx.settings().get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        o.getDynamicObject()->setProperty (key, value);
        ctx.settings().set ("immersive", o);
        repaint();
        if (onChange) onChange();
    };
    if (kind == Kind::Style)
    {
        if (ImmersiveConfig::isPremiumStyle (id) && ! ctx.isPremium()) { ctx.showUpsell (UpsellReason::ImmersiveStyle); return; }
        store ("layout", id);
        return;
    }
    if (id == "image")
    {
        // the user's picture: copied into the Aura folder (the original may move), then chosen
        chooser = std::make_unique<juce::FileChooser> ("Image d'arrière-plan"_t, juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.webp");
        juce::Component::SafePointer<ImmersivePicker> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, store] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
            juce::String error;
            if (ImmersiveConfig::importBackground (safe->ctx, fc.getResult(), error)) store ("background", "image");
            else safe->ctx.showMessage (error);
        });
        return;
    }
    store ("background", id);
}

void ImmersivePicker::mouseUp (const juce::MouseEvent& e)
{
    const int n = kind == Kind::Style ? ImmersiveConfig::styleIds().size() : ImmersiveConfig::backgroundIds().size();
    for (int i = 0; i < n; ++i)
        if (cardBounds (i).contains (e.getPosition())) { choose (i); return; }
}

void ImmersivePicker::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    const auto cfg = ImmersiveConfig::resolve (ctx);
    const auto chosenLayout = ctx.settings().get ("immersive").getProperty ("layout", "split").toString();
    const auto mouse = getMouseXYRelative();
    const auto ids = kind == Kind::Style ? ImmersiveConfig::styleIds() : ImmersiveConfig::backgroundIds();
    const juce::Colour a = t.accent(), b = t.accent2();
    for (int i = 0; i < ids.size(); ++i)
    {
        const auto card = cardBounds (i).toFloat();
        const auto id = ids[i];
        const bool on = kind == Kind::Style ? chosenLayout == id : cfg.background == id;
        const bool hot = card.contains (mouse.toFloat());
        auto preview = card.withHeight (card.getHeight() - 30.0f).reduced (6.0f);
        // the miniature: its background...
        {
            juce::Graphics::ScopedSaveState keep (g);
            juce::Path clip;
            clip.addRoundedRectangle (preview, 10.0f);
            g.reduceClipRegion (clip);
            const auto bgId = kind == Kind::Background ? id : juce::String ("mesh");
            if (bgId == "black") g.fillAll (juce::Colours::black);
            else if (bgId == "solid") { g.setColour (a.darker (0.85f)); g.fillRect (preview); }
            else if (bgId == "gradient") { g.setGradientFill (juce::ColourGradient (a, preview.getX(), preview.getY(), b.darker (0.5f), preview.getRight(), preview.getBottom(), false)); g.fillRect (preview); }
            else if (bgId == "blur") { g.setGradientFill (juce::ColourGradient (b.darker (0.3f), preview.getCentreX(), preview.getCentreY(), a.darker (0.8f), preview.getX(), preview.getY(), true)); g.fillRect (preview); }
            else if (bgId == "image")
            {
                g.setColour (t.bg());
                g.fillRect (preview);
                style::drawIcon (g, style::Icon::FolderPlus, preview.withSizeKeepingCentre (28, 28), t.textDim());
            }
            else
            {
                g.setColour (a.darker (0.9f));
                g.fillRect (preview);
                for (int k = 0; k < 3; ++k)
                {
                    const auto c = k == 1 ? b : a;
                    const juce::Point<float> p (preview.getX() + preview.getWidth() * (0.25f + 0.25f * (float) k), preview.getY() + preview.getHeight() * (k == 1 ? 0.35f : 0.65f));
                    g.setGradientFill (juce::ColourGradient (c.withAlpha (0.6f), p.x, p.y, c.withAlpha (0.0f), p.x + preview.getHeight() * 0.6f, p.y, true));
                    g.fillRect (preview);
                }
            }
            // ... and for a style, where the artwork, titles, lyrics and meters go
            if (kind == Kind::Style)
            {
                const auto w = preview.getWidth(), h = preview.getHeight();
                auto art = [&] (juce::Rectangle<float> r) { g.setGradientFill (juce::ColourGradient (b, r.getX(), r.getY(), a, r.getRight(), r.getBottom(), false)); g.fillRoundedRectangle (r, 3.0f); };
                auto lines = [&] (juce::Rectangle<float> r, int n, bool centred)
                {
                    for (int k = 0; k < n; ++k)
                    {
                        const float lw = r.getWidth() * (k == n / 2 ? 0.9f : 0.6f + 0.1f * (float) (k % 3));
                        g.setColour (juce::Colours::white.withAlpha (k == n / 2 ? 0.9f : 0.35f));
                        g.fillRoundedRectangle (centred ? r.getCentreX() - lw / 2 : r.getX(), r.getY() + (float) k * r.getHeight() / (float) n, lw, 3.0f, 1.5f);
                    }
                };
                const auto p = preview.reduced (w * 0.08f, h * 0.1f);
                if (id == "split") { art (p.withWidth (p.getHeight() * 0.7f).withHeight (p.getHeight() * 0.7f)); lines (p.withTrimmedLeft (p.getWidth() * 0.55f), 6, false); }
                else if (id == "centered") { art (p.withSizeKeepingCentre (p.getHeight() * 0.62f, p.getHeight() * 0.62f).translated (0, -p.getHeight() * 0.1f)); lines (p.withTop (p.getBottom() - 8.0f), 1, true); }
                else if (id == "minimal") art (p.withSizeKeepingCentre (p.getHeight() * 0.5f, p.getHeight() * 0.5f));
                else if (id == "solarium")
                {
                    const auto c = p.withSizeKeepingCentre (p.getHeight() * 0.6f, p.getHeight() * 0.6f).withY (p.getY());
                    g.setGradientFill (juce::ColourGradient (a.withAlpha (0.7f), c.getCentreX(), c.getCentreY(), a.withAlpha (0.0f), c.getCentreX() + c.getWidth(), c.getCentreY(), true));
                    g.fillEllipse (c.expanded (c.getWidth() * 0.6f));
                    art (c);
                    lines (p.withTop (p.getBottom() - p.getHeight() * 0.3f), 3, true);
                }
                else
                {
                    art (p.withWidth (p.getHeight() * 0.55f).withHeight (p.getHeight() * 0.55f));
                    auto deck = p.withTrimmedLeft (p.getWidth() * 0.45f);
                    for (int k = 0; k < 10; ++k)
                    {
                        const float bh = deck.getHeight() * (0.25f + 0.7f * std::abs (std::sin ((float) k * 1.3f)));
                        g.setColour (k % 2 == 0 ? a : b);
                        g.fillRect (deck.getX() + (float) k * deck.getWidth() / 10.0f, deck.getBottom() - bh, deck.getWidth() / 14.0f, bh);
                    }
                }
            }
        }
        g.setColour (on ? a : t.border().withMultipliedAlpha (hot ? 2.0f : 1.0f));
        g.drawRoundedRectangle (preview.expanded (2.0f), 11.0f, on ? 2.2f : 1.0f);
        const bool pro = kind == Kind::Style && ImmersiveConfig::isPremiumStyle (id) && ! ctx.isPremium();
        g.setColour (on ? t.textCol() : t.textDim());
        g.setFont (style::font (12.5f, on));
        auto label = card.withTop (card.getBottom() - 26.0f);
        g.drawText (kind == Kind::Style ? immersiveStyleName (id) : immersiveBackgroundName (id), label, juce::Justification::centred, true);
        if (pro) style::drawProBadge (g, { preview.getRight() - 4.0f, preview.getY() - 4.0f }, a, t.bg());
    }
}

//==============================================================================
std::vector<juce::Colour> extractPalette (const juce::Image& image, int count)
{
    std::vector<juce::Colour> out;
    if (! image.isValid()) return out;
    const auto small = image.rescaled (48, 48, juce::Graphics::mediumResamplingQuality);
    struct P { float r, g, b, w; };
    std::vector<P> px;
    juce::Image::BitmapData bd (small, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < bd.height; ++y)
        for (int x = 0; x < bd.width; ++x)
        {
            const auto c = bd.getPixelColour (x, y);
            const float sat = c.getSaturation(), bri = c.getBrightness();
            px.push_back ({ c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), 0.25f + sat * 1.5f + (bri > 0.15f && bri < 0.95f ? 0.5f : 0.0f) });
        }
    // k-means, seeds spread over the brightness order
    std::sort (px.begin(), px.end(), [] (const P& a, const P& b) { return a.r + a.g + a.b < b.r + b.g + b.b; });
    std::vector<P> centres;
    for (int k = 0; k < count; ++k) centres.push_back (px[(size_t) ((k * 2 + 1) * (int) px.size() / (2 * count))]);
    std::vector<int> owner (px.size(), 0);
    for (int iter = 0; iter < 8; ++iter)
    {
        for (size_t i = 0; i < px.size(); ++i)
        {
            float best = 1e9f;
            for (int k = 0; k < count; ++k)
            {
                const float d = (px[i].r - centres[(size_t) k].r) * (px[i].r - centres[(size_t) k].r) + (px[i].g - centres[(size_t) k].g) * (px[i].g - centres[(size_t) k].g)
                              + (px[i].b - centres[(size_t) k].b) * (px[i].b - centres[(size_t) k].b);
                if (d < best) { best = d; owner[i] = k; }
            }
        }
        std::vector<P> sum ((size_t) count, P { 0, 0, 0, 0 });
        for (size_t i = 0; i < px.size(); ++i)
        {
            auto& s = sum[(size_t) owner[i]];
            s.r += px[i].r * px[i].w; s.g += px[i].g * px[i].w; s.b += px[i].b * px[i].w; s.w += px[i].w;
        }
        for (int k = 0; k < count; ++k)
            if (sum[(size_t) k].w > 0) centres[(size_t) k] = { sum[(size_t) k].r / sum[(size_t) k].w, sum[(size_t) k].g / sum[(size_t) k].w, sum[(size_t) k].b / sum[(size_t) k].w, sum[(size_t) k].w };
            else centres[(size_t) k].w = 0;
    }
    std::sort (centres.begin(), centres.end(), [] (const P& a, const P& b) { return a.w > b.w; });
    for (auto& c : centres) out.push_back (juce::Colour::fromFloatRGBA (c.r, c.g, c.b, 1.0f));
    return out;
}

//==============================================================================
void WaveformBar::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    auto r = getLocalBounds().toFloat();
    const auto times = r.removeFromBottom (18.0f);
    const double shown = dragTime >= 0 ? dragTime : position;
    const float progress = length > 0 ? (float) juce::jlimit (0.0, 1.0, shown / length) : 0.0f;
    // A-B loop zone
    auto& e = ctx.engine();
    if (e.isLoopActive() && length > 0)
    {
        const float a = r.getX() + r.getWidth() * (float) (e.getLoopA() / length), b = r.getX() + r.getWidth() * (float) (e.getLoopB() / length);
        g.setColour (t.accent().withAlpha (0.14f));
        g.fillRoundedRectangle (a, r.getY(), b - a, r.getHeight(), 4.0f);
    }
    if (analysis == nullptr)
    {
        auto bar = r.withSizeKeepingCentre (r.getWidth(), 5.0f);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (t.textCol());
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * progress), 2.5f);
    }
    else
        painter.paint (g, r, *analysis, progress, t.textCol(), juce::Colours::white.withAlpha (0.3f));
    g.setColour (t.textCol().withAlpha (0.75f));
    g.setFont (style::font (12.0f, true));
    g.drawText (style::formatTime (shown), times, juce::Justification::centredLeft);
    g.drawText ("-" + style::formatTime (juce::jmax (0.0, length - shown)), times, juce::Justification::centredRight);
}

void WaveformBar::mouseDrag (const juce::MouseEvent& e)
{
    if (length <= 0) return;
    dragTime = length * juce::jlimit (0.0, 1.0, (double) e.position.x / juce::jmax (1.0, (double) getWidth()));
    repaint();
}

void WaveformBar::mouseUp (const juce::MouseEvent& e)
{
    mouseDrag (e);
    if (dragTime >= 0 && onSeek) onSeek (dragTime);
    dragTime = -1;
}

//==============================================================================
ImmersiveView::ImmersiveView (AppContext& c)
    : ctx (c), artwork (c, 1600), lyricsView (c), waveform (c), overlaySlot (c, "immersive.overlay"),
      closeButton (style::Icon::Close, "Quitter la vue immersive (Échap)"_t, c),
      menuButton (style::Icon::Grid, "Widgets de la vue immersive"_t, c),
      animButton (style::Icon::Album, "Pochette animée"_t, c),
      prevButton (style::Icon::Previous, "Précédent"_t, c), playButton (style::Icon::Play, "Lecture / pause"_t, c), nextButton (style::Icon::Next, "Suivant"_t, c),
      favButton (style::Icon::HeartOutline, "Ajouter aux favoris / retirer"_t, c)
{
    favButton.onClick = [this] { ctx.toggleCurrentFavourite(); };
    addChildComponent (favButton);
    artwork.cornerRadius = 18.0f;
    for (auto* comp : std::initializer_list<juce::Component*> { &artwork, &lyricsView, &waveform, &overlaySlot, &closeButton, &menuButton, &animButton,
                                                                &prevButton, &playButton, &nextButton })
        addAndMakeVisible (comp);
    // the same setting as Réglages › Immersive & Paroles and the Stream Deck (immersive.animatedCovers)
    animButton.onClick = [this]
    {
        if (ctx.isStreamerMode()) return;
        auto o = ctx.settings().get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        o.getDynamicObject()->setProperty ("animatedCovers", ! (bool) o.getProperty ("animatedCovers", false));
        ctx.settings().set ("immersive", o);
        refreshConfig();
    };
    playButton.primary = true;
    closeButton.onClick = [this] { close(); };
    menuButton.onClick = [this] { showMenu(); };
    prevButton.onClick = [this] { ctx.engine().previous(); };
    nextButton.onClick = [this] { ctx.engine().next(); };
    playButton.onClick = [this] { ctx.engine().togglePlayPause(); };
    waveform.onSeek = [this] (double s) { ctx.engine().seek (s); };
    ctx.artwork().addChangeListener (this);
    ctx.trackAnalyzer().addChangeListener (this);
    setWantsKeyboardFocus (false);
}

ImmersiveView::~ImmersiveView()
{
    ctx.artwork().removeChangeListener (this);
    ctx.trackAnalyzer().removeChangeListener (this);
}

void ImmersiveView::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &ctx.trackAnalyzer()) { waveform.setAnalysis (ctx.currentAnalysis()); repaint(); }
    else updatePalette();
}

void ImmersiveView::open()
{
    refreshConfig();
    setVisible (true);
    toFront (false);
    trackChanged();
    lastMouse = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    startTimerHz (30);
}

void ImmersiveView::close()
{
    stopTimer();
    setVisible (false);
    if (onClose) onClose();
}

void ImmersiveView::refreshConfig()
{
    config = ImmersiveConfig::resolve (ctx);
    overlaySlot.refreshPlugins();
    openAnimatedCover();
    updatePalette();
    resized();
    repaint();
}

void ImmersiveView::trackChanged()
{
    const auto* t = ctx.currentTrack();
    artwork.setArtwork (t != nullptr ? t->artworkKey : juce::String(), t != nullptr ? (t->album.isNotEmpty() ? t->album : t->title) : juce::String ("NX"));
    waveform.setAnalysis (ctx.currentAnalysis());   // the scan itself is requested by the controller
    openAnimatedCover();
    updatePalette();
    favouriteChanged();
    repaint();
}

void ImmersiveView::openAnimatedCover()
{
    // local albums only: the folder's animated covers (headers only, cached), known even with the option off (the button
    // shows that one is there)
    const auto* t = ctx.currentTrack();
    std::vector<juce::File> files;
    if (t != nullptr && t->source == "local" && juce::File::isAbsolutePath (t->uri)) files = AnimatedCover::candidatesFor (juce::File (t->uri));
    coverAvailable = ! files.empty();
    syncAnimatedButton();
    const bool on = config.animatedCovers && ! ctx.isStreamerMode();
    const auto wanted = on && coverAvailable ? files.front() : juce::File();
    if (wanted == animatedFile) return;                 // the settings change often (sliders): reopen only for another album
    animatedFile = wanted;
    animated.close();
    animatedFirst = {};
    artwork.overrideImage = {};
    artwork.motion = {};
    if (! on) return;
    const int side = juce::jmax (512, juce::jmax (artwork.getWidth(), artwork.getHeight()));
    for (auto& f : files)                               // too large (GIF over 64 Mo) or damaged: the next one, else the still cover
        if (animated.open (f, side)) { animatedFirst = animated.frameAt (0.0); break; }
}

void ImmersiveView::syncAnimatedButton()
{
    const bool streamer = ctx.isStreamerMode();
    animButton.active = config.animatedCovers && ! streamer;
    animButton.dot = coverAvailable && ! streamer;
    animButton.setEnabled (! streamer);
    animButton.setTooltip (streamer ? "Pochettes animées : coupées en mode Streamer"_t
                                    : (animButton.active ? "Pochette animée : activée"_t : "Pochette animée : coupée"_t)
                                        + (coverAvailable ? "  ·  pochette animée dans le dossier de l'album"_t : juce::String()));
    animButton.repaint();
}

void ImmersiveView::favouriteChanged()
{
    syncHeart (favButton, ctx.currentTrack());
    placeHeart();
}

void ImmersiveView::placeHeart()
{
    // next to the title line of paint(): after its end when centred, after the text when left-aligned
    const auto* t = ctx.currentTrack();
    if (t == nullptr || infoArea.isEmpty()) return;
    const bool centred = (config.layout != "split" && config.layout != "deck") || ! config.lyrics || getHeight() > getWidth();
    const int w = juce::jmin ((int) style::textWidth (style::font (30.0f, true), t->title), infoArea.getWidth() - 80);
    const int x = centred ? infoArea.getCentreX() + w / 2 + 10 : infoArea.getX() + w + 10;
    favButton.setBounds (juce::jmin (x, infoArea.getRight() - 34), infoArea.getY() + 3, 34, 34);
}

void ImmersiveView::updatePalette()
{
    // The background follows what the artwork shows: the cover once loaded (the cache loads it asynchronously, so the
    // first call usually gets nothing), else the first frame of an animated cover, else the album's placeholder.
    // paletteKey names that source: a cover arriving later changes it and the field is computed again.
    const auto* t = ctx.currentTrack();
    const auto key = t != nullptr ? t->artworkKey : juce::String();
    auto img = ctx.artwork().get (key, 320);
    juce::String source = "art:" + key;
    if (! img.isValid() && animatedFirst.isValid()) { img = animatedFirst; source = "animated:" + animatedFile.getFullPathName(); }
    if (! img.isValid())
    {
        const auto name = t != nullptr ? (t->album.isNotEmpty() ? t->album : t->title) : juce::String ("NX");
        img = imaging::placeholder (name, 128, ctx.theme().accent(), ctx.theme().accent2());
        source = "none:" + name;
    }
    if (source == paletteKey && ! palette.empty() && blurredArt.isValid()) return;
    paletteKey = source;
    palette = extractPalette (img, 4);
    blurredArt = img.rescaled (96, 96, juce::Graphics::mediumResamplingQuality).convertedToFormat (juce::Image::ARGB);
    imaging::blur (blurredArt, 10);
    repaint();
}

void ImmersiveView::renderField()
{
    // The colour field is rendered small (192 × 120) and scaled up: smooth, cheap, naturally blurred.
    if (! field.isValid()) field = juce::Image (juce::Image::ARGB, 192, 120, true);
    juce::Graphics g (field);
    const auto& t = ctx.theme();
    const auto base = palette.empty() ? t.bg() : palette.front().darker (0.85f);
    g.fillAll (base);
    if (config.background == "solid") return;
    if (config.background == "gradient")
    {
        // the artwork's colours, still: a diagonal gradient through its palette
        juce::ColourGradient grad (palette.empty() ? t.accent() : palette.front(), 0.0f, 0.0f,
                                   palette.size() > 1 ? palette.back().darker (0.4f) : t.bg(), 192.0f, 120.0f, false);
        for (size_t k = 1; k + 1 < palette.size(); ++k) grad.addColour ((double) k / (double) (palette.size() - 1), palette[k].withMultipliedSaturation (1.15f));
        g.setGradientFill (grad);
        g.fillAll();
        return;
    }
    if (config.background == "image")
    {
        const auto f = ImmersiveConfig::backgroundFile (ctx);
        if (f.getLastModificationTime() != userBackgroundTime)
        {
            userBackgroundTime = f.getLastModificationTime();
            const auto img = imagedec::decode (f);
            userBackground = img.isValid() ? img.rescaled (384, juce::jmax (1, 384 * img.getHeight() / juce::jmax (1, img.getWidth())), juce::Graphics::highResamplingQuality)
                                           : juce::Image();
        }
        if (userBackground.isValid()) g.drawImage (userBackground, field.getBounds().toFloat(), juce::RectanglePlacement::fillDestination);
        return;
    }
    if (config.background == "blur")
    {
        if (blurredArt.isValid()) g.drawImage (blurredArt, field.getBounds().toFloat(), juce::RectanglePlacement::fillDestination);
        return;
    }
    if (blurredArt.isValid())
    {
        g.setOpacity (0.55f * config.blur);
        g.drawImage (blurredArt, field.getBounds().toFloat(), juce::RectanglePlacement::fillDestination);
        g.setOpacity (1.0f);
    }
    const double tm = phase * config.motion;
    for (size_t k = 0; k < palette.size(); ++k)
    {
        const float fx = 96.0f + 70.0f * (float) std::sin (tm * (0.13 + 0.05 * (double) k) + (double) k * 1.9);
        const float fy = 60.0f + 45.0f * (float) std::cos (tm * (0.11 + 0.04 * (double) k) + (double) k * 2.7);
        const float rad = 70.0f + 25.0f * (float) std::sin (tm * 0.2 + (double) k);
        g.setGradientFill (juce::ColourGradient (palette[k].withMultipliedSaturation (1.25f).withAlpha (0.55f), fx, fy,
                                                 palette[k].withAlpha (0.0f), fx + rad, fy, true));
        g.fillEllipse (fx - rad, fy - rad, rad * 2.0f, rad * 2.0f);
    }
}

void ImmersiveView::timerCallback()
{
    perf::retune (*this, 30, 6);
    if (! isShowing()) return;
    phase += 1.0 / perf::hz (30, 6);
    auto& e = ctx.engine();
    double dur = e.getDurationSeconds();
    if (const auto* t = ctx.currentTrack()) if (dur <= 0) dur = t->duration;
    waveform.setPosition (e.getPositionSeconds(), dur);
    playButton.setIcon (e.getState() == PlaybackEngine::State::Playing ? style::Icon::Pause : style::Icon::Play);
    const bool moving = config.animatedCovers && ! ctx.isStreamerMode();
    if (moving && animated.isOpen()) artwork.overrideImage = animated.frameAt (phase);
    else artwork.overrideImage = {};
    artwork.motion = moving && ! animated.isOpen() ? AnimatedCover::drift (artwork.getLocalBounds().toFloat(), phase) : juce::AffineTransform();
    if (moving) artwork.repaint();
    // controls fade out after 3 s without mouse movement
    const double idle = juce::Time::getMillisecondCounterHiRes() / 1000.0 - lastMouse;
    const float alpha = config.controls ? (idle < 3.0 ? 1.0f : juce::jmax (0.0f, 1.0f - (float) (idle - 3.0) * 2.0f)) : 0.0f;
    for (auto* b : { &closeButton, &menuButton }) b->setAlpha (juce::jmax (0.25f, alpha));
    animButton.setAlpha (juce::jmax (0.25f, alpha) * (ctx.isStreamerMode() ? 0.45f : 1.0f));
    for (auto* b : { &prevButton, &playButton, &nextButton }) { b->setAlpha (alpha); b->setVisible (alpha > 0.01f); }
    repaint();
}

void ImmersiveView::mouseMove (const juce::MouseEvent&)
{
    lastMouse = juce::Time::getMillisecondCounterHiRes() / 1000.0;
}

void ImmersiveView::resized()
{
    auto r = getLocalBounds().reduced (juce::jmax (32, getWidth() / 24), juce::jmax (24, getHeight() / 22));
    closeButton.setBounds (getWidth() - 56, 18, 36, 36);
    menuButton.setBounds (getWidth() - 100, 18, 36, 36);
    animButton.setBounds (getWidth() - 144, 18, 36, 36);

    auto bottom = r.removeFromBottom (config.waveform ? 150 : config.controls ? 120 : 30);
    auto controls = bottom.removeFromBottom (56);
    const int b = 48;
    auto row = controls.withSizeKeepingCentre (b * 3 + 40, b);
    prevButton.setBounds (row.removeFromLeft (b).reduced (6));
    row.removeFromLeft (20);
    playButton.setBounds (row.removeFromLeft (b));
    row.removeFromLeft (20);
    nextButton.setBounds (row.removeFromLeft (b).reduced (6));
    waveform.setVisible (config.waveform);
    waveform.setBounds (bottom.reduced (0, 4).withSizeKeepingCentre (juce::jmin (bottom.getWidth(), 1100), juce::jmin (88, bottom.getHeight())));
    r.removeFromBottom (12);

    const bool portrait = getHeight() > getWidth();
    const bool split = config.layout == "split" && config.lyrics && ! portrait;
    const bool minimal = config.layout == "minimal";
    lyricsView.setVisible (config.lyrics && ! minimal && config.layout != "deck");
    overlaySlot.setVisible (! overlaySlot.isEmpty());
    if (! overlaySlot.isEmpty()) overlaySlot.setBounds (r.removeFromBottom (juce::jmin (150, overlaySlot.getPreferredHeight())).withWidth (juce::jmin (r.getWidth(), 520)));

    if (config.layout == "solarium")
    {
        // Solarium: the artwork large and high, a halo of its colours (paint), the lyrics over the lower part of the screen
        auto info = r.removeFromBottom (config.tech ? 120 : 80);
        const int art = juce::roundToInt ((float) juce::jmin (r.getWidth(), r.getHeight()) * 0.78f * juce::jlimit (0.5f, 1.2f, config.artworkScale));
        artwork.setBounds (r.withSizeKeepingCentre (art, art).withY (r.getY()));
        if (config.lyrics) lyricsView.setBounds (r.withTrimmedTop (juce::jmax (0, art - art / 3)).withSizeKeepingCentre (juce::jmin (r.getWidth(), 900), r.getHeight() - juce::jmax (0, art - art / 3)));
        infoArea = info.removeFromTop (78);
        techArea = config.tech ? info.removeFromTop (40) : juce::Rectangle<int>();
        metersArea = {};
    }
    else if (config.layout == "deck")
    {
        // Spectrum Deck: the artwork and its titles on the left, a deck of meters (spectrum, VU) on the right
        auto left = r.removeFromLeft (r.getWidth() * 38 / 100);
        r.removeFromLeft (40);
        const int art = juce::roundToInt ((float) juce::jmin (left.getWidth(), left.getHeight() - 130) * juce::jlimit (0.5f, 1.0f, config.artworkScale));
        artwork.setBounds (left.removeFromTop (art).withSizeKeepingCentre (art, art));
        infoArea = left.removeFromTop (78);
        techArea = config.tech ? left.removeFromTop (44) : juce::Rectangle<int>();
        metersArea = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), r.getWidth() * 2 / 3));
    }
    else if (split)
    {
        auto left = r.removeFromLeft (r.getWidth() * 45 / 100);
        r.removeFromLeft (40);
        const int art = juce::roundToInt ((float) juce::jmin (left.getWidth(), left.getHeight() - 130) * juce::jlimit (0.5f, 1.0f, config.artworkScale));
        artwork.setBounds (left.removeFromTop (art).withSizeKeepingCentre (art, art));
        infoArea = left.removeFromTop (78);
        techArea = config.tech ? left.removeFromTop (44) : juce::Rectangle<int>();
        metersArea = (config.vu || config.spectrum) ? left.removeFromTop (juce::jmin (90, left.getHeight())) : juce::Rectangle<int>();
        lyricsView.setBounds (r);
    }
    else if (portrait && config.lyrics && ! minimal)
    {
        // portrait (a window taller than wide): the artwork over its titles, the lyrics under them
        const int art = juce::roundToInt ((float) juce::jmin (r.getWidth(), r.getHeight() * 42 / 100) * juce::jlimit (0.5f, 1.2f, config.artworkScale));
        artwork.setBounds (r.removeFromTop (art).withSizeKeepingCentre (art, art));
        infoArea = r.removeFromTop (78);
        techArea = config.tech ? r.removeFromTop (40) : juce::Rectangle<int>();
        lyricsView.setBounds (r);
        metersArea = {};
    }
    else
    {
        auto info = r.removeFromBottom (config.tech ? 120 : 80);
        const int art = juce::roundToInt ((float) juce::jmin (r.getWidth(), r.getHeight()) * juce::jlimit (0.5f, 1.4f, config.artworkScale) * (minimal ? 0.8f : 1.0f));
        auto centre = r;
        if (config.lyrics && ! minimal && r.getWidth() > art + 300)
        {
            // centred artwork with the lyrics underneath on the side
            lyricsView.setBounds (r.removeFromRight (r.getWidth() - art - 60).withTrimmedLeft (20));
            centre = r;
        }
        else lyricsView.setVisible (false);
        artwork.setBounds (centre.withSizeKeepingCentre (juce::jmin (art, centre.getWidth()), juce::jmin (art, centre.getHeight())));
        infoArea = info.removeFromTop (78);
        techArea = config.tech ? info.removeFromTop (40) : juce::Rectangle<int>();
        metersArea = (config.vu || config.spectrum) ? juce::Rectangle<int> (getWidth() - 260, getHeight() - 260, 220, 90) : juce::Rectangle<int>();
    }
    placeHeart();
}

void ImmersiveView::paintMeters (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = ctx.theme();
    auto& an = ctx.analyzer();
    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = r.removeFromTop (r.getHeight() / (float) (2 - ch)).reduced (0, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRoundedRectangle (bar, bar.getHeight() * 0.5f);
        const float level = juce::jlimit (0.0f, 1.0f, an.getRms (ch) * 1.4f);
        g.setGradientFill (juce::ColourGradient (t.accent(), bar.getX(), 0, juce::Colour (0xffffb547), bar.getRight(), 0, false));
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (bar.getHeight(), bar.getWidth() * level)), bar.getHeight() * 0.5f);
        const float peakX = bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, an.getPeak (ch));
        g.setColour (t.textCol());
        g.fillRect (peakX - 1.0f, bar.getY(), 2.0f, bar.getHeight());
    }
}

void ImmersiveView::paintSpectrum (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = ctx.theme();
    const auto& bands = ctx.analyzer().getSpectrum();
    const float w = r.getWidth() / (float) bands.size();
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const float h = juce::jmax (2.0f, bands[i] * r.getHeight());
        g.setGradientFill (juce::ColourGradient (t.accent2(), 0, r.getBottom(), t.accent(), 0, r.getY(), false));
        g.fillRoundedRectangle (r.getX() + (float) i * w + w * 0.15f, r.getBottom() - h, w * 0.7f, h, w * 0.3f);
    }
}

void ImmersiveView::paint (juce::Graphics& g)
{
    if (config.background == "black") g.fillAll (juce::Colours::black);        // OLED: no field rendering at all
    else
    {
        renderField();
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (field, getLocalBounds().toFloat());
        // maximum brightness: dims the background only, the artwork, lyrics and controls are drawn on top
        if (config.brightness < 1.0f) { g.setColour (juce::Colours::black.withAlpha (1.0f - config.brightness)); g.fillAll(); }
        // vignette for readability
        g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, (float) getWidth() * 0.5f, (float) getHeight() * 0.45f,
                                                 juce::Colours::black.withAlpha (0.55f), 0.0f, 0.0f, true));
        g.fillAll();
    }

    const auto& t = ctx.theme();
    if (config.layout == "solarium" && ! palette.empty())
    {
        // the halo: the artwork's colours radiating around it, slowly breathing
        const auto a = artwork.getBounds().toFloat();
        const float breathe = 1.0f + 0.04f * (float) std::sin (phase * 0.6 * config.motion);
        for (size_t k = 0; k < juce::jmin ((size_t) 3, palette.size()); ++k)
        {
            const float rad = a.getWidth() * (0.85f + 0.22f * (float) k) * breathe;
            g.setGradientFill (juce::ColourGradient (palette[k].withMultipliedSaturation (1.3f).withAlpha (0.42f - 0.1f * (float) k), a.getCentreX(), a.getCentreY(),
                                                     palette[k].withAlpha (0.0f), a.getCentreX() + rad, a.getCentreY(), true));
            g.fillEllipse (a.withSizeKeepingCentre (rad * 2.0f, rad * 2.0f));
        }
    }
    auto info = infoArea;
    const bool centred = (config.layout != "split" && config.layout != "deck") || ! config.lyrics || getHeight() > getWidth();
    const auto just = centred ? juce::Justification::centred : juce::Justification::centredLeft;
    if (const auto* tr = ctx.currentTrack())
    {
        g.setColour (juce::Colours::white);
        g.setFont (style::font (30.0f, true));
        auto line = info.removeFromTop (40);
        g.drawText (tr->title, centred ? line.withSizeKeepingCentre (infoArea.getWidth() - 80, 40) : line.withWidth (infoArea.getWidth() - 80), just, true);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.setFont (style::font (18.0f));
        g.drawText (tr->displayArtist() + (tr->album.isNotEmpty() ? " — "_t + tr->album : juce::String()), info.removeFromTop (28), just, true);
    }
    else
    {
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.setFont (style::font (22.0f, true));
        g.drawText ("Rien en lecture"_t, info, just);
    }

    if (config.tech && ! techArea.isEmpty())
    {
        const auto path = ctx.engine().getSignalPath();
        const auto plan = ctx.engine().getCurrentPlan();
        if (! path.nodes.empty())
        {
            const auto label = pipelineLabel (plan, toString (path.overall));
            const auto c = style::qualityColour (t, path.overall);
            g.setFont (style::font (14.0f, true));
            const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), label) + 52.0f;
            auto pill = techArea.toFloat().withSizeKeepingCentre (w, 30.0f);
            if (! centred) pill = pill.withX ((float) techArea.getX());
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRoundedRectangle (pill, 15.0f);
            g.setColour (c.withAlpha (0.7f));
            g.drawRoundedRectangle (pill.reduced (0.5f), 15.0f, 1.0f);
            auto led = pill.removeFromLeft (30.0f).withSizeKeepingCentre (9, 9);
            g.setColour (c.withAlpha (0.35f));
            g.fillEllipse (led.expanded (4.0f));
            g.setColour (c);
            g.fillEllipse (led);
            g.setColour (juce::Colours::white);
            g.drawText (label, pill.withTrimmedRight (14.0f), juce::Justification::centredLeft);
            // channels (from the file header) + Peak / RMS / DR once the background scan is done
            juce::String extra;
            if (const auto* tr = ctx.currentTrack()) extra = channelBadge (tr->channels);
            if (auto an = ctx.currentAnalysis()) extra << (extra.isNotEmpty() ? juce::String::fromUTF8 ("  \xc2\xb7  ") : juce::String()) << an->summary();
            if (extra.isNotEmpty())
            {
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.setFont (style::font (13.0f, true));
                g.drawText (extra, techArea.toFloat().withLeft (pill.getRight() + 14.0f), juce::Justification::centredLeft, true);
            }
        }
    }
    if (! metersArea.isEmpty())
    {
        auto m = metersArea.toFloat();
        if (config.layout == "deck")
        {
            // the deck: a glass panel, the spectrum large, the two VU bars under it
            g.setColour (juce::Colours::black.withAlpha (0.28f));
            g.fillRoundedRectangle (m, 18.0f);
            g.setColour (juce::Colours::white.withAlpha (0.12f));
            g.drawRoundedRectangle (m.reduced (0.5f), 18.0f, 1.0f);
            auto inner = m.reduced (22.0f);
            paintSpectrum (g, inner.removeFromTop (inner.getHeight() * 0.72f));
            inner.removeFromTop (14.0f);
            paintMeters (g, inner);
        }
        else if (config.vu && config.spectrum)
        {
            paintMeters (g, m.removeFromTop (m.getHeight() * 0.4f));
            m.removeFromTop (6.0f);
            paintSpectrum (g, m);
        }
        else if (config.vu) paintMeters (g, m.withHeight (juce::jmin (m.getHeight(), 40.0f)));
        else paintSpectrum (g, m);
    }
}

void ImmersiveView::showMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Vue immersive"_t);
    auto set = [this] (const juce::String& key, const juce::var& value)
    {
        auto o = ctx.settings().get ("immersive");
        if (! o.isObject()) o = juce::var (new juce::DynamicObject());
        o.getDynamicObject()->setProperty (key, value);
        ctx.settings().set ("immersive", o);
        refreshConfig();
    };
    const juce::StringArray ids = ImmersiveConfig::styleIds();
    for (int i = 0; i < ids.size(); ++i)
    {
        const bool pro = ImmersiveConfig::isPremiumStyle (ids[i]) && ! ctx.isPremium();
        m.addItem (immersiveStyleName (ids[i]) + (pro ? "  ·  PRO" : ""), true, config.layout == ids[i], [this, set, id = ids[i], pro]
        {
            if (pro) { ctx.showUpsell (UpsellReason::ImmersiveStyle); return; }
            set ("layout", id);
        });
    }
    m.addSeparator();
    juce::PopupMenu bg, lum;
    for (auto& id : ImmersiveConfig::backgroundIds())
        if (id != "image" || ImmersiveConfig::backgroundFile (ctx).existsAsFile())
            bg.addItem (immersiveBackgroundName (id), true, config.background == id, [set, id] { set ("background", id); });
    for (const int pc : { 25, 50, 75, 100 })
        lum.addItem (juce::String (pc) + " %", config.background != "black", std::abs (config.brightness - (float) pc / 100.0f) < 0.01f, [set, pc] { set ("brightness", (double) pc / 100.0); });
    m.addSubMenu ("Type d'arrière-plan"_t, bg);
    m.addSubMenu ("Luminosité maximale"_t, lum);
    m.addSeparator();
    m.addItem ("Paroles"_t, true, config.lyrics, [set, v = config.lyrics] { set ("lyrics", ! v); });
    m.addItem ("Forme d'onde"_t, true, config.waveform, [set, v = config.waveform] { set ("waveform", ! v); });
    m.addItem ("VU-mètres"_t, true, config.vu, [set, v = config.vu] { set ("vu", ! v); });
    m.addItem ("Spectre"_t, true, config.spectrum, [set, v = config.spectrum] { set ("spectrum", ! v); });
    m.addItem ("Infos techniques (DSD / DXD)"_t, true, config.tech, [set, v = config.tech] { set ("tech", ! v); });
    m.addSeparator();
    m.addItem ("Exporter la disposition (immersive.json)…"_t, [this]
    {
        auto chooser = std::make_shared<juce::FileChooser> ("Exporter la disposition"_t, juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("immersive.json"), "*.json");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [this, chooser] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            f.replaceWithText (juce::JSON::toString (config.toVar()));
            ctx.showMessage ("Disposition exportée : placez immersive.json dans le dossier d'un thème .nxtheme pour la partager"_t);
        });
    });
    m.addItem ("Revenir à la disposition du thème"_t, [this] { ctx.settings().set ("immersive", juce::var (new juce::DynamicObject())); refreshConfig(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton));
}

} // namespace nx
