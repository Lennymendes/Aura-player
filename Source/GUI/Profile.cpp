// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "Profile.h"
#include "Style.h"
#include "../Core/ImageDecode.h"
#include "../Core/Text.h"

namespace nx::profile
{

juce::String name (AppContext& ctx) { return ctx.settings().get ("profileName", {}).toString().trim(); }

void setName (AppContext& ctx, const juce::String& n) { ctx.settings().set ("profileName", n.trim().substring (0, 40)); }

juce::String greeting (int hour, const juce::String& name, bool english)
{
    const bool evening = hour < 6 || hour >= 18;
    const juce::String base = english ? (evening ? "Good evening" : hour < 12 ? "Good morning" : "Good afternoon")
                                      : (evening ? "Bonsoir" : "Bonjour");
    const auto n = name.trim();
    return n.isEmpty() ? base : base + ", " + n;
}

juce::String avatar (AppContext& ctx)
{
    const auto a = ctx.settings().get ("profileAvatar", {}).toString();
    if (a == "file") return avatarFile (ctx).existsAsFile() ? a : juce::String();
    return a.startsWith ("builtin:") ? a : juce::String();
}

void setBuiltin (AppContext& ctx, int index) { ctx.settings().set ("profileAvatar", "builtin:" + juce::String (juce::jlimit (0, numBuiltins - 1, index))); }

juce::File avatarFile (AppContext& ctx) { return ctx.userDataDirectory().getChildFile ("Avatar").getChildFile ("avatar.png"); }

bool importAvatar (AppContext& ctx, const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile() || file.getSize() > 40 * 1024 * 1024) { error = "Image introuvable ou trop lourde (40 Mo au plus)"_t; return false; }
    const auto img = imagedec::decode (file);                // PNG, JPEG, WebP (Aura's own decoder)
    if (! img.isValid() || img.getWidth() < 8 || img.getHeight() < 8) { error = "Ce fichier n'est pas une image PNG, JPG ou WebP lisible"_t; return false; }
    // centred square, 256 x 256, high-quality resampling
    const int side = juce::jmin (img.getWidth(), img.getHeight());
    const auto square = img.getClippedImage ({ (img.getWidth() - side) / 2, (img.getHeight() - side) / 2, side, side });
    juce::Image out (juce::Image::ARGB, 256, 256, true);
    {
        juce::Graphics g (out);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (square, juce::Rectangle<float> (256.0f, 256.0f), juce::RectanglePlacement::stretchToFit);
    }
    auto dest = avatarFile (ctx);
    dest.getParentDirectory().createDirectory();
    juce::MemoryOutputStream png;
    if (! juce::PNGImageFormat().writeImageToStream (out, png) || ! dest.replaceWithData (png.getData(), png.getDataSize()))
    {
        error = "Impossible d'enregistrer l'avatar dans le dossier Aura"_t;
        return false;
    }
    ctx.settings().set ("profileAvatar", "file");
    return true;
}

void clear (AppContext& ctx)
{
    ctx.settings().set ("profileAvatar", juce::String());
    avatarFile (ctx).deleteFile();
}

bool isSet (AppContext& ctx) { return name (ctx).isNotEmpty() || avatar (ctx).isNotEmpty(); }

juce::String systemFirstName()
{
    const auto full = juce::SystemStats::getFullUserName().trim();
    const auto first = full.upToFirstOccurrenceOf (" ", false, false).trim();
    return first.isNotEmpty() ? first : juce::SystemStats::getLogonName().trim();
}

juce::String builtinName (int i)
{
    const char* names[] = { "Onde", "Vinyle", "Spectre", "Prisme", "Ondes concentriques", "Égaliseur", "Puce DSP", "Casque" };
    return tr (juce::String::fromUTF8 (names[juce::jlimit (0, numBuiltins - 1, i)]));
}

void drawBuiltin (juce::Graphics& g, int index, juce::Rectangle<float> c, juce::Colour accent, juce::Colour accent2)
{
    juce::Graphics::ScopedSaveState keep (g);
    juce::Path disc;
    disc.addEllipse (c);
    g.reduceClipRegion (disc);
    // two-tone field, a soft light at the top, then the motif in white
    const float hue = (float) index / (float) numBuiltins;
    const auto a = accent.withRotatedHue (hue * 0.35f), b = accent2.withRotatedHue (-hue * 0.25f);
    g.setGradientFill (juce::ColourGradient (a, c.getX(), c.getY(), b.darker (0.5f), c.getRight(), c.getBottom(), false));
    g.fillEllipse (c);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.22f), c.getCentreX(), c.getY(),
                                             juce::Colours::transparentWhite, c.getCentreX(), c.getCentreY(), false));
    g.fillEllipse (c);
    const auto m = c.reduced (c.getWidth() * 0.24f);
    const float s = juce::jmax (1.2f, c.getWidth() * 0.045f);
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    juce::Path p;
    switch (juce::jlimit (0, numBuiltins - 1, index))
    {
        case 0:   // sound wave
            for (int i = 0; i <= 48; ++i)
            {
                const float x = m.getX() + m.getWidth() * (float) i / 48.0f;
                const float env = std::sin (juce::MathConstants<float>::pi * (float) i / 48.0f);
                const float y = m.getCentreY() - m.getHeight() * 0.42f * env * std::sin ((float) i * 0.52f);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.strokePath (p, juce::PathStrokeType (s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            break;
        case 1:   // vinyl
            for (float k : { 1.0f, 0.78f, 0.58f })
                g.drawEllipse (m.withSizeKeepingCentre (m.getWidth() * k, m.getHeight() * k), s * 0.7f);
            g.fillEllipse (m.withSizeKeepingCentre (m.getWidth() * 0.3f, m.getHeight() * 0.3f));
            g.setColour (a);
            g.fillEllipse (m.withSizeKeepingCentre (m.getWidth() * 0.08f, m.getHeight() * 0.08f));
            break;
        case 2:   // spectrum
        {
            const float heights[] = { 0.35f, 0.7f, 1.0f, 0.82f, 0.55f, 0.75f, 0.4f };
            const float bw = m.getWidth() / 7.0f;
            for (int i = 0; i < 7; ++i)
            {
                const float h = m.getHeight() * heights[i];
                g.fillRoundedRectangle (m.getX() + bw * (float) i + bw * 0.18f, m.getBottom() - h, bw * 0.64f, h, bw * 0.2f);
            }
            break;
        }
        case 3:   // prism splitting light
            p.addTriangle (m.getCentreX(), m.getY(), m.getRight(), m.getBottom(), m.getX(), m.getBottom());
            g.strokePath (p, juce::PathStrokeType (s, juce::PathStrokeType::mitered));
            for (int i = 0; i < 3; ++i)
                g.drawLine (m.getCentreX() + m.getWidth() * 0.18f, m.getCentreY() + m.getHeight() * 0.12f,
                            c.getRight(), m.getCentreY() + m.getHeight() * (0.02f + 0.14f * (float) i), s * 0.6f);
            break;
        case 4:   // concentric ripples
            for (int i = 1; i <= 3; ++i)
            {
                juce::Path arc;
                const float r = m.getWidth() * 0.18f * (float) i;
                arc.addCentredArc (m.getX() + m.getWidth() * 0.2f, m.getCentreY(), r, r, 0.0f, 0.55f, juce::MathConstants<float>::pi - 0.55f, true);
                g.strokePath (arc, juce::PathStrokeType (s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.fillEllipse (juce::Rectangle<float> (s * 2.4f, s * 2.4f).withCentre ({ m.getX() + m.getWidth() * 0.2f, m.getCentreY() }));
            break;
        case 5:   // equaliser faders
            for (int i = 0; i < 3; ++i)
            {
                const float x = m.getX() + m.getWidth() * (0.2f + 0.3f * (float) i);
                g.drawLine (x, m.getY(), x, m.getBottom(), s * 0.6f);
                const float knob = m.getY() + m.getHeight() * (i == 0 ? 0.65f : i == 1 ? 0.3f : 0.5f);
                g.fillRoundedRectangle (juce::Rectangle<float> (m.getWidth() * 0.2f, m.getHeight() * 0.12f).withCentre ({ x, knob }), 2.0f);
            }
            break;
        case 6:   // DSP chip (hexagon)
            for (int i = 0; i < 6; ++i)
            {
                const float ang = juce::MathConstants<float>::pi / 3.0f * (float) i - juce::MathConstants<float>::pi / 6.0f;
                const juce::Point<float> pt (m.getCentreX() + std::cos (ang) * m.getWidth() * 0.5f, m.getCentreY() + std::sin (ang) * m.getHeight() * 0.5f);
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            p.closeSubPath();
            g.strokePath (p, juce::PathStrokeType (s, juce::PathStrokeType::mitered));
            g.fillEllipse (m.withSizeKeepingCentre (m.getWidth() * 0.26f, m.getHeight() * 0.26f));
            break;
        default:  // headphones
        {
            juce::Path band;
            band.addCentredArc (m.getCentreX(), m.getCentreY() + m.getHeight() * 0.1f, m.getWidth() * 0.45f, m.getHeight() * 0.45f, 0.0f,
                                -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            g.strokePath (band, juce::PathStrokeType (s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            for (float x : { m.getX(), m.getRight() - m.getWidth() * 0.22f })
                g.fillRoundedRectangle (x, m.getCentreY() + m.getHeight() * 0.05f, m.getWidth() * 0.22f, m.getHeight() * 0.42f, 3.0f);
            break;
        }
    }
}

void drawAvatar (juce::Graphics& g, AppContext& ctx, juce::Rectangle<float> c)
{
    const auto& t = ctx.theme();
    const auto a = avatar (ctx);
    if (a.startsWith ("builtin:")) { drawBuiltin (g, a.fromFirstOccurrenceOf (":", false, false).getIntValue(), c, t.accent(), t.accent2()); return; }
    if (a == "file")
    {
        // cached by file date: re-read only when a new picture is imported
        static juce::Image cached;
        static juce::Time cachedAt;
        const auto f = avatarFile (ctx);
        if (f.getLastModificationTime() != cachedAt) { cached = imagedec::decode (f); cachedAt = f.getLastModificationTime(); }
        if (cached.isValid())
        {
            juce::Graphics::ScopedSaveState keep (g);
            juce::Path disc;
            disc.addEllipse (c);
            g.reduceClipRegion (disc);
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImage (cached, c, juce::RectanglePlacement::fillDestination);
            return;
        }
    }
    // no avatar: the name's initial on the accent colour
    g.setGradientFill (juce::ColourGradient (t.accent(), c.getX(), c.getY(), t.accent2(), c.getRight(), c.getBottom(), false));
    g.fillEllipse (c);
    g.setColour (t.colour ("--nx-on-accent", juce::Colours::black));
    g.setFont (style::font (c.getHeight() * 0.48f, true));
    const auto n = name (ctx);
    g.drawText (n.isNotEmpty() ? n.substring (0, 1).toUpperCase() : juce::String ("A"), c, juce::Justification::centred);
}

//==============================================================================
Editor::Editor (AppContext& c) : ctx (c)
{
    nameField.setText (name (ctx), juce::dontSendNotification);
    nameField.setTextToShowWhenEmpty ("Votre nom d'affichage (facultatif)"_t, ctx.theme().textDim());
    nameField.setFont (style::font (15.0f));
    nameField.setIndents (12, 0);
    nameField.setJustification (juce::Justification::centredLeft);
    nameField.setInputRestrictions (40);
    nameField.onTextChange = [this] { profile::setName (ctx, nameField.getText()); repaint(); if (onChange) onChange(); };
    addAndMakeVisible (nameField);
    importButton.setButtonText ("Importer une photo…"_t);
    importButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Choisir une photo"_t, juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.webp");
        juce::Component::SafePointer<Editor> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
            juce::String error;
            if (! importAvatar (safe->ctx, fc.getResult(), error)) safe->ctx.showMessage (error);
            safe->repaint();
            if (safe->onChange) safe->onChange();
        });
    };
    addAndMakeVisible (importButton);
    removeButton.setButtonText ("Retirer l'avatar"_t);
    removeButton.onClick = [this] { clear (ctx); repaint(); if (onChange) onChange(); };
    addAndMakeVisible (removeButton);
}

juce::Rectangle<int> Editor::tileBounds (int i) const
{
    const int size = 52, gap = 12;
    return { 96 + i * (size + gap), 66, size, size };
}

void Editor::resized()
{
    nameField.setBounds (96, 8, juce::jmin (360, getWidth() - 110), 40);
    importButton.setBounds (96, 140, 190, 34);
    removeButton.setBounds (296, 140, 160, 34);
}

void Editor::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    drawAvatar (g, ctx, juce::Rectangle<float> (8.0f, 8.0f, 72.0f, 72.0f));
    const auto mouse = getMouseXYRelative();
    const auto chosen = avatar (ctx);
    for (int i = 0; i < numBuiltins; ++i)
    {
        const auto b = tileBounds (i);
        drawBuiltin (g, i, b.toFloat().reduced (3.0f), t.accent(), t.accent2());
        const bool on = chosen == "builtin:" + juce::String (i);
        if (on || b.contains (mouse))
        {
            g.setColour (on ? t.accent() : t.textDim());
            g.drawEllipse (b.toFloat().reduced (1.0f), on ? 2.5f : 1.0f);
        }
    }
}

void Editor::mouseUp (const juce::MouseEvent& e)
{
    for (int i = 0; i < numBuiltins; ++i)
        if (tileBounds (i).contains (e.getPosition()))
        {
            setBuiltin (ctx, i);
            repaint();
            if (onChange) onChange();
            return;
        }
}

} // namespace nx::profile
