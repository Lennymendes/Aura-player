// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// AURA DSP chain presets: the protected built-in ones (Bit-Perfect, ZEYN Safe EarMaster, ZEYN casque prêt) and the
// user's (settings.json "dspChainPresets"), loaded in one click, saved, renamed, duplicated, deleted, imported and
// exported as .json. The preset loaded is remembered with the state it set ("dspChainActive"): any setting changed
// since shows as modified (*) without ever touching the preset itself, and nothing shows after a restart.
// The parametric EQ's own presets ("peqPresets") are a separate list, untouched.
#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace nx
{

class AppContext;

class DspPresets
{
public:
    explicit DspPresets (AppContext& context) : ctx (context) {}

    static constexpr const char* bitPerfectId = "builtin.bitperfect";
    static constexpr const char* safeEarId = "builtin.zeyn-safe";
    static constexpr const char* readyCansId = "builtin.zeyn-casque";

    struct Item
    {
        juce::String id, name;
        bool builtIn = false;
    };
    /** Built-in presets first, then the user's in name order. */
    std::vector<Item> list() const;
    bool exists (const juce::String& id) const;
    juce::String nameOf (const juce::String& id) const;

    /** Applies a preset to the whole chain. Returns a message for the interface ("" when all of it applied). */
    juce::String load (const juce::String& id);
    juce::String activeId() const;
    /** A setting changed since the active preset was loaded (or saved). */
    bool isModified() const;

    /** The active user preset takes the current chain. False for a built-in one (use saveAs). */
    bool save();
    /** A new user preset with the current chain (a name already used gets " (2)"...); it becomes the active one. */
    juce::String saveAs (const juce::String& name);
    bool rename (const juce::String& id, const juce::String& name);
    juce::String duplicate (const juce::String& id);
    bool remove (const juce::String& id);

    /** .json for a backup or another machine: {"format": "aura-dsp-preset", "version": 1, "name", "state"}. */
    bool exportTo (const juce::String& id, const juce::File& file) const;
    /** Checks and imports a .json written by exportTo; returns the new preset's id, or "" with the reason. */
    juce::String importFrom (const juce::File& file, juce::String& error);

    // ---- one preset per audio output (DAC) ----------------------------------------------------------------------
    struct Link
    {
        juce::String device, stableId, presetId;    // device: the name when linked (shown), stableId: the system's id
    };
    std::vector<Link> links() const;
    /** The preset linked to this output, "" = none. The system id decides first, then the name without what Windows
        adds when a DAC moves to another USB port ("2- FiiO KA17", "FiiO KA17 (2)"). */
    juce::String linkedPreset (const juce::String& device, const juce::String& stableId) const;
    void link (const juce::String& device, const juce::String& stableId, const juce::String& presetId);
    void unlink (const juce::String& device, const juce::String& stableId);
    /** "Appliquer automatiquement les profils DSP par sortie" (on by default). */
    bool autoByDevice() const;
    void setAutoByDevice (bool on);
    /** The output changed (chosen, or a DAC back): its linked preset is loaded if the option is on. An output with no
        link keeps the chain playing. Returns a message for the interface, "" when nothing changed. */
    juce::String deviceChanged (const juce::String& device, const juce::String& stableId);
    static juce::String normaliseDeviceName (const juce::String& name);

    /** The chain a preset sets (built-in ones are made from the current state, every setting kept). */
    juce::var stateOf (const juce::String& id) const;
    /** Only the keys and types a chain preset has, every value bounded: what an imported file may bring in. */
    static juce::var sanitize (const juce::var& state);
    /** The same chain with every stage switched off, every setting kept (what Bit-Perfect applies). */
    static juce::var allStagesOff (const juce::var& state);

private:
    juce::var userList() const;
    void storeUserList (const juce::Array<juce::var>& list);
    juce::String uniqueName (const juce::String& wanted, const juce::String& except = {}) const;
    void setActive (const juce::String& id);
    int findLink (const juce::Array<juce::var>& list, const juce::String& device, const juce::String& stableId) const;

    AppContext& ctx;
};

} // namespace nx
