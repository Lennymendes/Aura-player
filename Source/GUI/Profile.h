// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// The local user profile: a display name ("profileName") and an avatar ("profileAvatar": "builtin:0".."builtin:7", or
// "file" for <data>/Avatar/avatar.png, an imported PNG / JPG / WebP cropped square and saved at 256 px). Nothing leaves
// the computer. The 8 built-in avatars are drawn in code in the NextDSP style (no image files).
#pragma once

#include "AppContext.h"

namespace nx::profile
{

constexpr int numBuiltins = 8;

juce::String name (AppContext&);
void setName (AppContext&, const juce::String& name);
/** The Home greeting at `hour` (0-23): « Bonjour » (6-18 h) / « Bonsoir » ; Good morning (< 12 h) / Good afternoon
    (12-18 h) / Good evening in English ; « , <name> » only when a name is set. */
juce::String greeting (int hour, const juce::String& name, bool english);
/** "builtin:N", "file" or "" (none chosen). */
juce::String avatar (AppContext&);
void setBuiltin (AppContext&, int index);
/** Imports an image as the avatar; false with the reason (not an image, unreadable). The original is not touched. */
bool importAvatar (AppContext&, const juce::File& image, juce::String& error);
void clear (AppContext&);
/** A name or an avatar was chosen: the sidebar shows the profile instead of the plain settings entry. */
bool isSet (AppContext&);
juce::File avatarFile (AppContext&);

/** The avatar in a circle (the initial of the name on the accent colour when none is chosen). */
void drawAvatar (juce::Graphics&, AppContext&, juce::Rectangle<float> circle);
/** Built-in avatar `index` in a circle (onboarding, settings). */
void drawBuiltin (juce::Graphics&, int index, juce::Rectangle<float> circle, juce::Colour accent, juce::Colour accent2);
/** Their names (tooltips / tests): onde, vinyle, spectre... */
juce::String builtinName (int index);
/** The first name of the system account (a suggestion in the assistant, never saved without the user). */
juce::String systemFirstName();

/** Name field + the 8 avatars + import / remove, for Réglages › Profil and the assistant. */
class Editor : public juce::Component
{
public:
    explicit Editor (AppContext&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    static constexpr int idealHeight = 196;
    /** Tests: the avatar tiles (index 0..7) and the custom one (8). */
    juce::Rectangle<int> tileBounds (int i) const;
    juce::TextEditor nameField;
    juce::TextButton importButton, removeButton;
    std::function<void()> onChange;
private:
    AppContext& ctx;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace nx::profile
