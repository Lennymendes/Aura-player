// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// AURA DSP — Aura Precision Audio Control: the audio chain in one panel. Left, one row per stage (source, headroom,
// sample rate conversion, crossfeed, headphone EQ, parametric EQ, polarity) with its switch and its LED; right, the
// view of the selected equaliser:
//   Égaliseur casque       searchable list: « Mes casques » (up to 8 pinned), « Profils Aura » and studio curves, then
//                          the OPRA database (12 000+ profiles, loaded off the UI thread at first opening), filtered by
//                          brand / type; a model opens to all its profiles (author, target, notes); credits and preamp
//                          under the list, « Dupliquer vers l'EQ utilisateur » (the OPRA data is never changed)
//   Égaliseur paramétrique 7 bands (Bass, Band 1-5, Treble), up to 20 (any filter type): knobs (drag, wheel, typed value) and numbered handles on
//                          the response curve (drag = frequency / gain, wheel = Q); reset, copy the headphone curve,
//                          user presets.
// Both equalisers can run together (in series, 64-bit); the curve shown is the combined one, and the headroom
// follows its peak.
#pragma once

#include "Widgets.h"
#include "../DSP/HeadphoneEq.h"
#include "../Library/Opra.h"

namespace nx
{

/** Response curve; in parametric mode, numbered handles (one per band) edit the bands. */
class EqGraph : public juce::Component
{
public:
    explicit EqGraph (AppContext& c) : ctx (c) { setRepaintsOnMouseActivity (true); }
    bool editable = false;
    std::function<void (const hpeq::ParametricBands&, bool final)> onChange;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Rectangle<float> plotArea() const;
    float xOf (double freq) const;
    float yOf (double db) const;
    double freqAt (float x) const;
    double dbAt (float y) const;
    juce::Point<float> handlePosition (int band) const;
    int handleAt (juce::Point<float> p) const;
    /** Moves one handle as a drag would (tests use it too). */
    void moveHandle (int band, double freq, double gain, bool final);

private:
    AppContext& ctx;
    int dragging = -1;
    double rangeDb = 12.0;      // ± dB shown: 12, widened (to 30) for bands / OPRA profiles that go further
};

/** One band of the parametric EQ: name, filter type (Band 1 and 5; every band past the 7-band layout), gain / frequency / Q knobs. */
class BandStrip : public juce::Component
{
public:
    BandStrip (AppContext& c, int index);
    /** Shows band `index`; `free`: the 8-20 band layout (any type, named "Bande n"). */
    void setSlot (int index, bool free);
    int getIndex() const noexcept { return index; }
    void resized() override;
    void paint (juce::Graphics&) override;
    void setBand (const hpeq::Band& b);
    void lookAndFeelChanged() override;
    std::function<void (int index, const hpeq::Band&, bool final)> onChange;
    juce::Slider gain, freq, q;
    juce::ComboBox type;
    static juce::String bandName (int index, bool free = false);
private:
    void changed (bool final);
    void fillTypes();
    AppContext& ctx;
    int index;
    bool updating = false, free = false;
    int slope = 12;
    hpeq::BandType fixedType;
};

class AuraDspPanel : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit AuraDspPanel (AppContext& c);
    ~AuraDspPanel() override { firList.setModel (nullptr); }      // its model is destroyed first
    void open();
    void close();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    bool keyPressed (const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey) { close(); return true; } return false; }

    enum class View { Headphone, Parametric, E9ds, Air, Fir };
    void setView (View v);
    View getView() const noexcept { return view; }

    /** Tests: what the user does with the mouse / keyboard. */
    void choosePreset (int index);
    void chooseMonitor (int index);
    void searchFor (const juce::String& text) { search.setText (text, false); refilter(); }
    int visiblePresetCount() const;
    juce::String visiblePresetName (int row) const;
    BandStrip& getBand (int i) { return *bands[i]; }
    EqGraph& getGraph() { return graph; }
    juce::TextButton resetButton, copyButton, saveButton, addBandButton, pageButton;
    /** Headphone view: pin the model to « Mes casques » (8 at most), copy the profile into the parametric EQ. */
    juce::TextButton pinButton, duplicateButton;
    juce::ComboBox brandFilter, typeFilter;
    juce::HyperlinkButton opraLink;
    /** Tests: the OPRA browser. */
    bool opraReady() const noexcept { return opra != nullptr; }
    int visibleOpraModelCount() const;
    juce::String visibleOpraModelName (int n) const;
    /** Opens (or closes) a model's profiles in the list, as a click on its row; returns its row. */
    int openOpraModel (int n);
    int rowCount() const noexcept { return (int) rows.size(); }
    juce::String rowText (int row) const;
    void clickRow (int row) { chooseRow (row); }
    juce::ListBox& getList() noexcept { return list; }
    juce::StringArray pinnedModels() const;
    static constexpr int maxPins = 8;
    /** Headphone view, once a profile is loaded: adds the parametric EQ on top (its own bands, the profile untouched). */
    juce::TextButton addPeqButton;
    juce::ComboBox userPresets;
    juce::ToggleButton headroom, truePeak, crossfeed, hpEq, peq, phase, stageAir, e9ds, smart, fir;
    bool proBlocked (juce::ToggleButton&);      // Aura Free: a Premium stage switched on -> back off + invitation
    /** The optional stages (headphone EQ, parametric EQ, polarity) stay behind "+ Ajouter un étage" until they are used. */
    enum class Stage { HeadphoneEq, ParametricEq, Polarity, Air, Fir };
    bool isStageShown (Stage s) const;
    void addStage (Stage s);
    void removeStage (Stage s);                         // an unused stage goes back behind "+"
    /** Built-in presets of the chain: 0 Bit-Perfect (everything off), 1 ZEYN Safe EarMaster, 2 ZEYN ready-to-use headphone. */
    void applyPreset (int index);
    static juce::String presetName (int index);
    static juce::String presetSummary (int index);
    static constexpr int numPresets = 3;
    /** Loads any chain preset (built-in or the user's), shows the stages it uses, says what it did. */
    void loadChainPreset (const juce::String& id);
    /** "Presets AURA DSP" button: the active preset's name, " *" once a setting changed since. */
    juce::String presetButtonText() const { return presetButton.getButtonText(); }
    juce::TextButton presetButton;
    void showPresetMenu();
    bool headphoneListVisible() const { return list.isVisible(); }
    juce::TextButton addStageButton;
    void refreshPresetButton();
    void askPresetName (const juce::String& title, const juce::String& initial, std::function<void (const juce::String&)> done);
    std::unique_ptr<juce::FileChooser> presetChooser;
    /** Auto-Headroom True Peak: ceiling -1,0 / -0,5 dBTP (a click switches). */
    juce::TextButton tpCeiling;
    /** E9DS view: Focus 4-12 kHz (presets 6.5 / 9 kHz), Amount 0 to -6 dB, Split-Band / Dynamic HF. */
    juce::Slider e9Focus, e9Amount;
    juce::TextButton e9Split, e9Hf, e9Sib, e9Bril;
    /** Stage Air view: the three presets and the intensity (0 to 100 %). */
    juce::Slider airAmount;
    juce::TextButton airPreset[3];

    /** Convolution FIR view: import, the imported filters (click: use it), rename / delete, the 4-channel order, the
        manual trim of the preamp, the filter's response. */
    juce::TextButton firImport, firRename, firDelete;
    juce::ToggleButton firOrder;
    juce::Slider firTrim;
    juce::ListBox firList;
    /** Tests: what the buttons and a click in the list do, without the file / text dialogs. */
    bool importFilter (const juce::File& file, juce::String& error);
    int firCount() const noexcept { return (int) firEntries.size(); }
    juce::String firName (int i) const { return i >= 0 && i < firCount() ? firEntries[(size_t) i].name : juce::String(); }
    juce::String firDetail (int i) const;
    void chooseFir (int i);
    bool renameFir (int i, const juce::String& name);
    bool deleteFir (int i);
    juce::Rectangle<int> firCurveArea() const noexcept { return firCurve; }

    int rowH = 50;                                      // 40 to 50: every row fits the window

    void paintOverChildren (juce::Graphics&) override;
private:
    void timerCallback() override;
    void syncControls();
    void refilter();
    void bandsChanged (const hpeq::ParametricBands& b, bool final);
    juce::Rectangle<int> panelBounds() const;
    juce::Rectangle<int> rowBounds (int row) const;
    bool rowShown (int row) const;
    int slotOf (int row) const;                         // position among the shown rows
    int shownRows() const;
    void saveStages();
    void showAddStageMenu();
    bool showHp = false, showPeq = false, showPhase = false, showAir = false, showFir = false;
    bool& flagOf (Stage s) { return s == Stage::HeadphoneEq ? showHp : s == Stage::ParametricEq ? showPeq : s == Stage::Polarity ? showPhase : s == Stage::Air ? showAir : showFir; }
    // Convolution FIR
    struct FirListModel : juce::ListBoxModel
    {
        explicit FirListModel (AuraDspPanel& p) : panel (p) {}
        int getNumRows() override { return panel.firCount(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override { panel.paintFirRow (row, g, w, h); }
        void listBoxItemClicked (int row, const juce::MouseEvent&) override { panel.chooseFir (row); }
        AuraDspPanel& panel;
    };
    FirListModel firModel { *this };
    std::vector<FirLibrary::Entry> firEntries;
    juce::Rectangle<int> firInfo, firCurve;
    std::unique_ptr<juce::FileChooser> firChooser;
    void refreshFirs();
    void firChanged (bool on, const juce::String& id);
    int selectedFir() const;
    void paintFirRow (int row, juce::Graphics&, int w, int h);
    void paintFir (juce::Graphics&);

    // ListBoxModel
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { chooseRow (row); }
    void returnKeyPressed (int row) override { chooseRow (row); }
    void chooseRow (int row);

    AppContext& ctx;
    IconButton closeButton;
    juce::TextEditor search;
    juce::ListBox list;
    struct Row { enum Kind { Header, Aura, Model, Profile, Note } kind; int index; juce::String text; };
    std::vector<Row> rows;
    // the OPRA snapshot with what the list needs, built off the UI thread
    struct OpraIndex
    {
        const opra::Snapshot* db = nullptr;
        std::vector<int> models;                           // products with profiles, by brand then name
        std::vector<std::vector<int>> profilesOf;          // per product
        std::vector<juce::String> haystack, key;           // per product: lowercase search text; "vendor:model" (pins)
        std::vector<juce::String> brands;                  // sorted
    };
    std::shared_ptr<const OpraIndex> opra;
    bool opraLoading = false;
    int expanded = -1, opraHeaderRow = 0;                                     // product whose profiles are shown
    void loadOpra();
    int modelOfKey (const juce::String& key) const;
    juce::String activeModelKey() const;
    void togglePin();
    void duplicateToUserEq();
    void chooseOpraProfile (int profile);
    void paintHeadphoneInfo (juce::Graphics&);
    juce::Rectangle<int> hpInfo;
    juce::Image opraLogo;
    int bandPage = 0;
    void layoutBands();
    EqGraph graph;
    juce::OwnedArray<BandStrip> bands;
    View view = View::Headphone;
    std::vector<std::pair<juce::Rectangle<int>, int>> monitorSegs;
    bool saveQueued = false;
    int e9Ticks = 0;
    juce::Rectangle<int> left, right;
    juce::Rectangle<int> e9Meter;
    std::vector<std::pair<int, std::unique_ptr<InfoButton>>> infos;   // row, its "+"
public:
    InfoButton* infoFor (const juce::String& id) { for (auto& [r, b] : infos) if (b->id == id) return b.get(); return nullptr; }
private:
    void e9Changed (bool persist);
    void airChanged (bool persist);
};

} // namespace nx
