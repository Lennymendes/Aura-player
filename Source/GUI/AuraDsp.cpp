// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "AuraDsp.h"
#include <limits>
#include "../DSP/StudioTools.h"
#include "../DSP/SmartComfort.h"
#include "../DSP/E9ds.h"
#include "../DSP/StageAir.h"
#include "../DSP/ConvolutionFir.h"
#include "DspPresets.h"
#include <NXPlayerData.h>
#include <set>

namespace nx
{

namespace
{
    constexpr double graphFs = 48000.0;

    juce::String hz (double f)
    {
        return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 1 : 2).replaceCharacter ('.', ',') + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
    }
    juce::String dB (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; }

    const char* const subtypes[] = { "over_the_ear", "on_ear", "in_ear", "earbuds" };
    juce::String subtypeLabel (const juce::String& s)
    {
        return s == "over_the_ear" ? "Circum-auriculaire"_t : s == "on_ear" ? "Supra-auriculaire"_t : s == "in_ear" ? "Intra-auriculaire"_t
             : s == "earbuds" ? "Écouteurs"_t : s;
    }

    /** A headphone profile as parametric bands: an Aura preset in the 7-band layout, any other in the free one. */
    hpeq::ParametricBands toUserBands (const StudioToolsState& s)
    {
        if (const auto* p = s.eqPresetInfo()) return hpeq::toParametric (*p);
        const auto& src = s.headphone().bands;
        hpeq::ParametricBands b;
        // shortcut: 7 bands or fewer are padded to 8 (flat peaks), as 7 would mean the Bass ... Treble layout; past 20 left out
        b.count = juce::jlimit (8, hpeq::ParametricBands::capacity, (int) src.size());
        for (int i = 0; i < b.count; ++i)
            b[(size_t) i] = i < (int) src.size() ? hpeq::clampBand (src[(size_t) i]) : hpeq::Band { hpeq::BandType::Peak, 1000.0, 0.0, 1.0 };
        return b;
    }

    juce::String bandsSummary (const std::vector<hpeq::Band>& bands)
    {
        juce::StringArray out;
        for (auto& b : bands)
        {
            const char* code[] = { "LS", "PK", "HS", "LP", "HP", "BP", "BS" };
            const bool pass = b.type == hpeq::BandType::LowPass || b.type == hpeq::BandType::HighPass;
            out.add (juce::String (code[(int) b.type]) + " " + hz (b.freq) + (pass ? " " + juce::String (b.slope) + " dB/oct" : " " + dB (b.gain) + " Q" + juce::String (b.q, 2).replaceCharacter ('.', ',')));
        }
        return out.joinIntoString ("  ·  ");
    }
}

//==============================================================================
// EqGraph
//==============================================================================
juce::Rectangle<float> EqGraph::plotArea() const { return getLocalBounds().toFloat().reduced (36.0f, 16.0f).withTrimmedBottom (6.0f); }
float EqGraph::xOf (double f) const { const auto p = plotArea(); return p.getX() + (float) (std::log10 (juce::jmax (20.0, f) / 20.0) / 3.0) * p.getWidth(); }
float EqGraph::yOf (double db) const { const auto p = plotArea(); return p.getCentreY() - (float) (db / rangeDb) * p.getHeight() * 0.5f; }
double EqGraph::freqAt (float x) const { const auto p = plotArea(); return 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) ((x - p.getX()) / p.getWidth()))); }
double EqGraph::dbAt (float y) const { const auto p = plotArea(); return (double) ((p.getCentreY() - y) / (p.getHeight() * 0.5f)) * rangeDb; }

juce::Point<float> EqGraph::handlePosition (int band) const
{
    const auto b = ctx.studioTools().parametricBands()[(size_t) band];
    return { xOf (b.freq), yOf (b.gain) };
}

int EqGraph::handleAt (juce::Point<float> pt) const
{
    int best = -1;
    float bestD = 14.0f;
    for (int i = 0; i < ctx.studioTools().parametricBands().count; ++i)
        if (const float d = handlePosition (i).getDistanceFrom (pt); d < bestD) { bestD = d; best = i; }
    return best;
}

void EqGraph::moveHandle (int band, double freq, double gain, bool final)
{
    auto b = ctx.studioTools().parametricBands();
    b[(size_t) band].freq = freq;
    b[(size_t) band].gain = gain;
    b[(size_t) band] = hpeq::clampBand (b[(size_t) band]);
    if (onChange) onChange (b, final);
    repaint();
}

void EqGraph::mouseDown (const juce::MouseEvent& e) { dragging = editable ? handleAt (e.position) : -1; }

void EqGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging >= 0) moveHandle (dragging, freqAt (e.position.x), dbAt (e.position.y), false);
}

void EqGraph::mouseUp (const juce::MouseEvent& e)
{
    if (dragging >= 0) moveHandle (dragging, freqAt (e.position.x), dbAt (e.position.y), true);
    dragging = -1;
}

void EqGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int i = editable ? handleAt (e.position) : -1;
    if (i < 0) return;
    auto b = ctx.studioTools().parametricBands();
    b[(size_t) i].q = juce::jlimit (0.1, 20.0, b[(size_t) i].q * std::pow (1.15, w.deltaY * 4.0));
    if (onChange) onChange (b, true);
    repaint();
}

void EqGraph::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    const auto& s = ctx.studioTools();
    auto area = getLocalBounds().toFloat();
    g.setColour (style::neutral().withAlpha (0.04f));
    g.fillRoundedRectangle (area, 12.0f);
    const auto& hpBands = s.headphone().bands;
    const auto peqBands = s.parametricBands();
    const bool hp = s.hasHeadphone(), free = peqBands.count != 7;
    const double preamp = s.autoHeadroom.load() ? s.eqPreampDb.load() : 0.0;
    auto hpDb = [&] (double f) { return hpeq::responseDb (hpBands.data(), (int) hpBands.size(), graphFs, f); };
    auto peqDb = [&] (double f) { return hpeq::responseDb (peqBands.data(), peqBands.count, graphFs, f); };
    if (dragging < 0)       // the scale holds still while a handle is dragged
    {
        double top = 0.0;
        for (auto& b : peqBands) top = juce::jmax (top, std::abs (b.gain));
        for (int i = 0; i <= 60; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, i / 60.0);
            top = juce::jmax (top, std::abs (peqDb (f)), hp ? std::abs (hpDb (f)) : 0.0,
                              s.eqActive() || s.peqActive() ? std::abs (s.combinedDb (graphFs, f) + preamp) : 0.0);
        }
        rangeDb = juce::jlimit (12.0, 30.0, std::ceil ((top + 1.0) / 6.0) * 6.0);
    }
    const auto plot = plotArea();
    g.setFont (style::font (10.5f));
    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
    {
        g.setColour (t.border());
        g.fillRect (xOf (f), plot.getY(), 1.0f, plot.getHeight());
        g.setColour (t.textDim());
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (40, 14).withCentre ({ xOf (f), plot.getBottom() + 9.0f }), juce::Justification::centred);
    }
    const int step = rangeDb > 18.0 ? 12 : 6;
    for (int db = -(int) rangeDb / step * step; db <= (int) rangeDb; db += step)
    {
        g.setColour (db == 0 ? t.textDim().withAlpha (0.6f) : t.border());
        g.fillRect (plot.getX(), yOf (db), plot.getWidth(), 1.0f);
        g.setColour (t.textDim());
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (30, 12).withPosition (area.getX() + 4.0f, yOf (db) - 6.0f), juce::Justification::centredLeft);
    }

    auto curve = [&] (auto&& dbOf, juce::Colour c, float width)
    {
        juce::Path path;
        for (int i = 0; i <= 200; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, i / 200.0);
            const auto pt = juce::Point<float> (xOf (f), yOf (juce::jlimit (-rangeDb, rangeDb, dbOf (f))));
            if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
        }
        g.setColour (c);
        g.strokePath (path, juce::PathStrokeType (width, juce::PathStrokeType::curved));
    };
    // the two equalisers on their own, faint, then the combined curve with the headroom
    if (hp && s.eqActive() && s.peqActive())
    {
        curve (hpDb, t.accent2().withAlpha (0.45f), 1.2f);
        curve (peqDb, t.textDim().withAlpha (0.55f), 1.2f);
    }
    if (s.eqActive() || s.peqActive())
        curve ([&] (double f) { return s.combinedDb (graphFs, f) + preamp; }, t.accent(), 2.4f);
    else if (editable)
        curve (peqDb, t.textDim(), 1.6f);
    else if (hp)
        curve (hpDb, t.textDim(), 1.6f);

    if (! editable) return;
    const auto mouse = getMouseXYRelative().toFloat();
    const int hot = dragging >= 0 ? dragging : handleAt (mouse);
    for (int i = 0; i < peqBands.count; ++i)
    {
        const auto c = handlePosition (i);
        const auto r = juce::Rectangle<float> (20.0f, 20.0f).withCentre (c);
        g.setColour (i == hot ? t.accent() : t.surface().withAlpha (0.95f));
        g.fillEllipse (r);
        g.setColour (s.peqActive() ? t.accent() : t.textDim());
        g.drawEllipse (r.reduced (0.5f), 1.6f);
        g.setColour (i == hot ? t.colour ("--nx-on-accent", juce::Colours::black) : t.textCol());
        g.setFont (style::font (10.5f, true));
        g.drawText (free ? juce::String (i + 1) : i == 0 ? "B" : i == 6 ? "T" : juce::String (i), r, juce::Justification::centred);
    }
    if (hot >= 0)
    {
        const auto b = peqBands[(size_t) hot];
        g.setColour (t.textCol());
        g.setFont (style::font (11.5f, true));
        g.drawText (BandStrip::bandName (hot, free) + "  " + (b.gain > 0 ? "+" : "") + juce::String (b.gain, 1).replaceCharacter ('.', ',') + " dB  " + hz (b.freq)
                        + "  Q " + juce::String (b.q, 2).replaceCharacter ('.', ','),
                    plot.withHeight (16.0f).translated (0.0f, 2.0f), juce::Justification::centredRight);
    }
}

//==============================================================================
// BandStrip
//==============================================================================
namespace
{
    using BT = hpeq::BandType;
    const BT typeOrder[] = { BT::Peak, BT::LowShelf, BT::HighShelf, BT::LowPass, BT::HighPass, BT::BandPass, BT::BandStop };
}

juce::String BandStrip::bandName (int i, bool free)
{
    if (free) return "Bande "_t + juce::String (i + 1);
    return i == 0 ? juce::String ("Bass") : i == 6 ? juce::String ("Treble") : "Band " + juce::String (i);
}

BandStrip::BandStrip (AppContext& c, int i) : ctx (c), index (i),
    fixedType (i == 0 ? hpeq::BandType::LowShelf : i == 6 ? hpeq::BandType::HighShelf : hpeq::BandType::Peak)
{
    auto setup = [this] (juce::Slider& sl, double lo, double hi, double step, const juce::String& suffix)
    {
        sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sl.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 62, 18);
        sl.setRange (lo, hi, step);
        sl.setTextValueSuffix (suffix);
        sl.setScrollWheelEnabled (true);
        sl.setTextBoxIsEditable (true);           // click the value to type it
        sl.setMouseDragSensitivity (220);
        sl.onValueChange = [this] { changed (false); };
        sl.onDragEnd = [this] { changed (true); };
        addAndMakeVisible (sl);
    };
    setup (gain, -24.0, 24.0, 0.1, " dB");
    setup (freq, 10.0, 22000.0, 1.0, " Hz");
    setup (q, 0.1, 20.0, 0.01, "");
    freq.setSkewFactorFromMidPoint (630.0);       // log-like: 20 Hz ... 630 Hz ... 20 kHz
    freq.textFromValueFunction = [] (double v) { return v >= 1000.0 ? juce::String (v / 1000.0, 2) + "k" : juce::String (juce::roundToInt (v)); };
    freq.valueFromTextFunction = [] (const juce::String& s)
    {
        const auto t = s.trim().toLowerCase().replaceCharacter (',', '.');
        return t.containsChar ('k') ? t.upToFirstOccurrenceOf ("k", false, false).getDoubleValue() * 1000.0 : t.getDoubleValue();
    };
    freq.setTextValueSuffix ({});
    gain.setDoubleClickReturnValue (true, 0.0);
    lookAndFeelChanged();
    type.onChange = [this] { changed (true); };
    addChildComponent (type);
    setSlot (i, false);
}

void BandStrip::fillTypes()
{
    // item id = position in typeOrder + 1; the 7-band layout offers peak / shelves on Band 1 and 5 only
    type.clear (juce::dontSendNotification);
    const char* const names[] = { "Peak", "Low Shelf", "High Shelf", "Low Pass", "High Pass", "Band Pass", "Band Stop" };
    for (int t = 0; t < (free ? 7 : 3); ++t) type.addItem (names[t], t + 1);
    type.setVisible (free || index == 1 || index == 5);
}

void BandStrip::setSlot (int i, bool isFree)
{
    if (i == index && isFree == free && type.getNumItems() > 0) return;
    index = i;
    free = isFree;
    fixedType = free ? hpeq::BandType::Peak : i == 0 ? hpeq::BandType::LowShelf : i == 6 ? hpeq::BandType::HighShelf : hpeq::BandType::Peak;
    fillTypes();
    resized();
    repaint();
}

void BandStrip::lookAndFeelChanged()
{
    // the knobs follow the theme (accent arc, neutral track), also when it changes while the panel is open
    const auto& t = ctx.theme();
    for (auto* sl : { &gain, &freq, &q })
    {
        sl->setColour (juce::Slider::rotarySliderFillColourId, t.accent());
        sl->setColour (juce::Slider::rotarySliderOutlineColourId, t.textCol().withAlpha (0.14f));
        sl->setColour (juce::Slider::thumbColourId, t.textCol());
        sl->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        sl->setColour (juce::Slider::textBoxBackgroundColourId, t.textCol().withAlpha (0.06f));
        sl->setColour (juce::Slider::textBoxTextColourId, t.textCol());
    }
}

void BandStrip::setBand (const hpeq::Band& b)
{
    updating = true;
    gain.setValue (b.gain, juce::dontSendNotification);
    freq.setValue (b.freq, juce::dontSendNotification);
    q.setValue (b.q, juce::dontSendNotification);
    if (type.isVisible()) type.setSelectedId ((int) (std::find (std::begin (typeOrder), std::end (typeOrder), b.type) - std::begin (typeOrder)) + 1, juce::dontSendNotification);
    slope = b.slope;
    updating = false;
}

void BandStrip::changed (bool final)
{
    if (updating || ! onChange) return;
    const auto t = type.isVisible() && type.getSelectedId() > 0 ? typeOrder[type.getSelectedId() - 1] : fixedType;
    onChange (index, { t, freq.getValue(), gain.getValue(), q.getValue(), slope }, final);
}

void BandStrip::resized()
{
    auto r = getLocalBounds().reduced (2, 0);
    r.removeFromTop (20);
    auto typeRow = r.removeFromTop (24);
    if (type.isVisible()) type.setBounds (typeRow.reduced (2, 1));
    const int k = r.getHeight() / 3;
    for (auto* s : { &gain, &freq, &q }) s->setBounds (r.removeFromTop (k).withTrimmedTop (12).reduced (4, 1));
}

void BandStrip::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    g.setColour (style::neutral().withAlpha (0.035f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
    g.setColour (t.textCol());
    g.setFont (style::font (12.5f, true));
    g.drawText (bandName (index, free), getLocalBounds().removeFromTop (20), juce::Justification::centred);
    if (! type.isVisible())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (10.5f));
        g.drawText (index == 0 ? "Low Shelf" : index == 6 ? "High Shelf" : "Peak", getLocalBounds().withTrimmedTop (20).removeFromTop (24), juce::Justification::centred);
    }
    g.setColour (t.textDim());
    g.setFont (style::font (9.5f, true));
    const juce::String caps[] = { "GAIN", "FRÉQ."_t, "Q" };
    int c = 0;
    for (auto* s : { &gain, &freq, &q }) g.drawText (caps[c++], s->getBounds().withY (s->getY() - 12).withHeight (11), juce::Justification::centred);
}

//==============================================================================
// AuraDspPanel
//==============================================================================
namespace
{
    enum Row { Source, Headroom, TruePeak, Crossfeed, HeadphoneEq, ParametricEq, Polarity, Air, E9ds, Smart, Fir, numRows };
    const char* const rowTitles[] = { "Source", "Gestion du headroom", "Auto-Headroom", "Smart Crossfeed", "Égaliseur casque", "Égaliseur paramétrique", "Polarité", "Stage Air", "E9DS", "Smart Ear Comfort", "Convolution FIR" };
}

AuraDspPanel::AuraDspPanel (AppContext& c)
    : resetButton ("Réinitialiser (0 dB)"_t), copyButton ("Copier la courbe du casque actif"_t), saveButton ("Enregistrer le preset…"_t),
      addPeqButton ("+ EQ paramétrique"_t),
      ctx (c), closeButton (style::Icon::Close, "Fermer"_t, c), graph (c)
{
    setWantsKeyboardFocus (true);
    addAndMakeVisible (closeButton);
    closeButton.onClick = [this] { close(); };
    for (auto* t : { &headroom, &truePeak, &crossfeed, &hpEq, &peq, &phase, &stageAir, &e9ds, &smart, &fir }) addAndMakeVisible (t);
    headroom.onClick = [this]
    {
        auto& s = ctx.studioTools();
        s.autoHeadroom = headroom.getToggleState();
        ctx.setHeadphoneBypass (s.eqBypass.load());     // preamp worked out again (and saved)
        repaint();
    };
    smart.onClick = [this] { if (! proBlocked (smart)) ctx.setSmartComfort (smart.getToggleState()); repaint(); };
    smart.setTooltip ("Smart Ear Comfort : E9DS dosé automatiquement sur les masters brillants et compressés, rien sur les autres"_t);
    truePeak.onClick = [this] { ctx.setAutoTruePeak (truePeak.getToggleState(), ctx.engine().getSettings().truePeakCeilingDb); repaint(); };
    tpCeiling.setTooltip ("Plafond de sécurité : -1,0 dBTP (recommandé) ou -0,5 dBTP"_t);
    truePeak.setTooltip ("Auto-Headroom True Peak : baisse seulement les morceaux dont le True Peak dépasse le plafond"_t);
    tpCeiling.onClick = [this]
    {
        const auto st = ctx.engine().getSettings();
        ctx.setAutoTruePeak (st.autoTruePeak, st.truePeakCeilingDb < -0.75 ? -0.5 : -1.0);
        syncControls();
        repaint();
    };
    addAndMakeVisible (tpCeiling);
    {
        const auto st = ctx.settings().get ("dspStages");
        showHp = (bool) st.getProperty ("hp", false);
        showPeq = (bool) st.getProperty ("peq", false);
        showPhase = (bool) st.getProperty ("phase", false);
        showAir = (bool) st.getProperty ("air", false);
        showFir = (bool) st.getProperty ("fir", false);
    }
    addStageButton.setButtonText ("+ Ajouter un étage"_t);
    addStageButton.setTooltip ("Égaliseur casque, égaliseur paramétrique, polarité, Stage Air, convolution FIR : à ajouter à la chaîne seulement si vous en avez besoin"_t);
    addStageButton.onClick = [this] { showAddStageMenu(); };
    addAndMakeVisible (addStageButton);
    presetButton.setTooltip ("Préréglages de toute la chaîne : charger, enregistrer, importer, exporter (* : modifié depuis le chargement)"_t);
    presetButton.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetButton);
    refreshPresetButton();
    crossfeed.onClick = [this] { auto& s = ctx.studioTools(); ctx.setListening (s.monitor.load(), crossfeed.getToggleState(), s.invertPhase.load()); repaint(); };
    phase.onClick = [this] { auto& s = ctx.studioTools(); ctx.setListening (s.monitor.load(), s.crossfeed.load(), phase.getToggleState()); repaint(); };
    hpEq.onClick = [this]
    {
        auto& s = ctx.studioTools();
        if (s.hasHeadphone()) ctx.setHeadphoneBypass (! hpEq.getToggleState());
        else ctx.setHeadphoneEq (0, ! hpEq.getToggleState());     // first switch-on: Momentum M2
        setView (View::Headphone);
    };
    peq.onClick = [this]
    {
        ctx.setParametricEq (ctx.studioTools().parametricBands(), peq.getToggleState(), true);
        setView (View::Parametric);
    };
    e9ds.onClick = [this] { if (! proBlocked (e9ds)) e9Changed (true); setView (View::E9ds); };
    stageAir.onClick = [this] { if (! proBlocked (stageAir)) airChanged (true); setView (View::Air); };
    stageAir.setTooltip ("Stage Air : ouvre la scène sur le canal Side seulement (le centre ne bouge pas)"_t);
    fir.setTooltip ("Convolution FIR : correction de pièce (REW, Acourate, Audiolense), filtres à phase linéaire, binaural"_t);
    fir.onClick = [this]
    {
        if (proBlocked (fir)) { setView (View::Fir); return; }
        const int sel = selectedFir();
        if (fir.getToggleState() && sel < 0)
        {
            // nothing chosen yet: the first imported filter, or a word on how to get one
            if (firEntries.empty()) { fir.setToggleState (false, juce::dontSendNotification); ctx.showMessage ("Importez d'abord un filtre (.wav, .zip ou .cfg)"_t); }
            else chooseFir (0);
        }
        else firChanged (fir.getToggleState(), ctx.convolution().filterId());
        setView (View::Fir);
    };
    firImport.setButtonText ("Importer un filtre…"_t);
    firImport.setTooltip ("Réponse impulsionnelle .wav (16 / 24 / 32 bits, flottant 32 / 64 bits), paquet .zip multi-fréquences, ou configuration .cfg (True Stereo)"_t);
    firImport.onClick = [this]
    {
        firChooser = std::make_unique<juce::FileChooser> ("Importer un filtre de convolution"_t, juce::File(), "*.wav;*.zip;*.cfg");
        juce::Component::SafePointer<AuraDspPanel> safe (this);
        firChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
        {
            const auto file = fc.getResult();
            if (safe == nullptr || ! file.existsAsFile()) return;
            safe->ctx.showMessage ("Import du filtre…"_t);
            // a .zip of several hundred MB takes a moment: read and copied off the UI thread
            auto& lib = safe->ctx.firLibrary();
            juce::Thread::launch ([safe, file, &lib]
            {
                FirLibrary::Entry e;
                juce::String err;
                const bool ok = lib.import (file, e, err);
                juce::MessageManager::callAsync ([safe, ok, e, err]
                {
                    if (safe == nullptr) return;
                    safe->refreshFirs();
                    if (! ok) { safe->ctx.showMessage ("Filtre refusé : "_t + err); return; }
                    for (int i = 0; i < safe->firCount(); ++i) if (safe->firEntries[(size_t) i].id == e.id) safe->chooseFir (i);
                    safe->ctx.showMessage ("Filtre importé : "_t + e.name);
                });
            });
        });
    };
    firRename.setButtonText ("Renommer…"_t);
    firRename.onClick = [this]
    {
        const int sel = selectedFir();
        if (sel < 0) return;
        auto* w = new juce::AlertWindow ("Renommer le filtre"_t, {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", firEntries[(size_t) sel].name);
        w->addButton ("Renommer"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<AuraDspPanel> safe (this);
        const auto id = firEntries[(size_t) sel].id;
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, id] (int r)
        {
            if (r != 1 || safe == nullptr) return;
            for (int i = 0; i < safe->firCount(); ++i) if (safe->firEntries[(size_t) i].id == id) safe->renameFir (i, w->getTextEditorContents ("name"));
        }), true);
    };
    firDelete.setButtonText ("Supprimer"_t);
    firDelete.onClick = [this]
    {
        const int sel = selectedFir();
        if (sel < 0) return;
        const auto id = firEntries[(size_t) sel].id;
        juce::Component::SafePointer<AuraDspPanel> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Supprimer le filtre"_t)
                                          .withMessage ("« "_t + firEntries[(size_t) sel].name + " » sera retiré d'Aura (le fichier d'origine n'est pas touché)."_t)
                                          .withButton ("Supprimer"_t).withButton ("Annuler"_t).withAssociatedComponent (this),
                                      [safe, id] (int r)
                                      {
                                          if (r != 1 || safe == nullptr) return;
                                          for (int i = 0; i < safe->firCount(); ++i) if (safe->firEntries[(size_t) i].id == id) { safe->deleteFir (i); break; }
                                      });
    };
    firOrder.setButtonText ("Ordre par sortie : LL, RL, LR, RR"_t);
    firOrder.setTooltip ("Fichier 4 canaux True Stereo : coché si ses canaux sont groupés par sortie (par défaut : LL, LR, RL, RR)"_t);
    firOrder.onClick = [this]
    {
        const int sel = selectedFir();
        if (sel < 0) return;
        ctx.firLibrary().setOutputOrder (firEntries[(size_t) sel].id, firOrder.getToggleState());
        ctx.convolution().reload();
        refreshFirs();
    };
    firTrim.setSliderStyle (juce::Slider::LinearHorizontal);
    firTrim.setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 22);
    firTrim.setTextBoxIsEditable (true);
    firTrim.setRange (-12.0, 6.0, 0.1);
    firTrim.setDoubleClickReturnValue (true, 0.0);
    firTrim.setTooltip ("Réglage fin du préampli de la convolution, ajouté au préampli automatique (-12 à +6 dB)"_t);
    firTrim.textFromValueFunction = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
    firTrim.valueFromTextFunction = [] (const juce::String& t) { return t.replaceCharacter (',', '.').getDoubleValue(); };
    firTrim.onDragEnd = [this] { firChanged (ctx.convolution().isEnabled(), ctx.convolution().filterId()); };
    firTrim.onValueChange = [this] { if (! firTrim.isMouseButtonDown()) firChanged (ctx.convolution().isEnabled(), ctx.convolution().filterId()); };
    firList.setModel (&firModel);
    firList.setRowHeight (34);
    firList.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    for (auto* c : std::initializer_list<juce::Component*> { &firImport, &firRename, &firDelete, &firOrder, &firTrim, &firList }) addChildComponent (c);
    for (auto [row, id] : std::initializer_list<std::pair<int, const char*>> { { Headroom, "headroom" }, { TruePeak, "truepeak" }, { Crossfeed, "crossfeed" },
                                                                            { HeadphoneEq, "hpeq" }, { Air, "air" }, { E9ds, "e9ds" }, { Smart, "smart" }, { Fir, "fir" } })
    {
        infos.emplace_back (row, std::make_unique<InfoButton> (ctx, id));
        addAndMakeVisible (*infos.back().second);
    }
    for (auto* sl : { &e9Focus, &e9Amount })
    {
        sl->setSliderStyle (juce::Slider::LinearHorizontal);
        sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 22);
        sl->setTextBoxIsEditable (true);
        sl->onValueChange = [this] { e9Changed (false); };
        sl->onDragEnd = [this] { e9Changed (true); };
        const auto& t = ctx.theme();
        sl->setColour (juce::Slider::trackColourId, t.accent());
        sl->setColour (juce::Slider::backgroundColourId, t.textCol().withAlpha (0.14f));
        sl->setColour (juce::Slider::thumbColourId, t.textCol());
        sl->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        sl->setColour (juce::Slider::textBoxBackgroundColourId, t.textCol().withAlpha (0.06f));
        sl->setColour (juce::Slider::textBoxTextColourId, t.textCol());
        addChildComponent (sl);
    }
    e9Focus.setRange (E9dsState::minFocus, E9dsState::maxFocus, 10.0);
    e9Focus.textFromValueFunction = [] (double v) { return juce::String (v / 1000.0, 2).replaceCharacter ('.', ',') + " kHz"; };
    e9Focus.valueFromTextFunction = [] (const juce::String& t) { const double v = t.replaceCharacter (',', '.').getDoubleValue(); return v < 100.0 ? v * 1000.0 : v; };
    e9Amount.setRange (-E9dsState::maxAmountDb, 0.0, 0.1);
    e9Amount.textFromValueFunction = [] (double v) { return juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
    e9Amount.valueFromTextFunction = [] (const juce::String& t) { return -std::abs (t.replaceCharacter (',', '.').getDoubleValue()); };
    e9Amount.setDoubleClickReturnValue (true, -3.0);
    {
        airAmount.setSliderStyle (juce::Slider::LinearHorizontal);
        airAmount.setTextBoxStyle (juce::Slider::TextBoxRight, false, 78, 22);
        airAmount.setTextBoxIsEditable (true);
        airAmount.setRange (0.0, 100.0, 1.0);
        airAmount.setDoubleClickReturnValue (true, 100.0);
        airAmount.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
        airAmount.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
        airAmount.onValueChange = [this] { airChanged (false); };
        airAmount.onDragEnd = [this] { airChanged (true); };
        const auto& t = ctx.theme();
        airAmount.setColour (juce::Slider::trackColourId, t.accent());
        airAmount.setColour (juce::Slider::backgroundColourId, t.textCol().withAlpha (0.14f));
        airAmount.setColour (juce::Slider::thumbColourId, t.textCol());
        airAmount.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        airAmount.setColour (juce::Slider::textBoxBackgroundColourId, t.textCol().withAlpha (0.06f));
        airAmount.setColour (juce::Slider::textBoxTextColourId, t.textCol());
        addChildComponent (airAmount);
        for (int i = 0; i < 3; ++i)
        {
            airPreset[i].setButtonText (tr (juce::String (air::presets()[(size_t) i].name)));
            airPreset[i].onClick = [this, i] { ctx.setStageAir (true, i, airAmount.getValue() / 100.0); syncControls(); repaint(); };
            addChildComponent (airPreset[i]);
        }
        airPreset[0].setTooltip ("Subtle Air : +1,0 dB d'air, retouche discrète"_t);
        airPreset[1].setTooltip ("THX / KA17 Stage : +1,5 dB d'air et +0,5 dB au-dessus de 1 kHz, pensé pour les amplis THX AAA"_t);
        airPreset[2].setTooltip ("Wide Stage : +2,0 dB d'air et +1,0 dB au-dessus de 1 kHz, scène la plus large"_t);
    }
    e9Split.setButtonText ("Split-Band");
    e9Hf.setButtonText ("Dynamic HF");
    e9Sib.setButtonText ("Sibilances 6,5 kHz"_t);
    e9Bril.setButtonText ("Brillance 9 kHz"_t);
    e9Split.setTooltip ("Cloche dynamique sur la bande : seules les sibilances baissent, le reste ne bouge pas."_t);
    e9Hf.setTooltip ("Plateau doux au-dessus de la fréquence, seulement quand les aigus dépassent le seuil."_t);
    e9Split.onClick = [this] { ctx.e9ds().mode = E9dsState::SplitBand; e9Changed (true); };
    e9Hf.onClick = [this] { ctx.e9ds().mode = E9dsState::DynamicHf; e9Changed (true); };
    e9Sib.onClick = [this] { e9Focus.setValue (6500.0, juce::dontSendNotification); e9Changed (true); };
    e9Bril.onClick = [this] { e9Focus.setValue (9000.0, juce::dontSendNotification); e9Changed (true); };
    for (auto* b : { &e9Split, &e9Hf, &e9Sib, &e9Bril }) addChildComponent (b);

    search.setTextToShowWhenEmpty ("Rechercher un casque (ex: HD 650, Momentum M2, Focal...)"_t, ctx.theme().textDim());
    search.setFont (style::font (13.5f));
    search.setIndents (10, 0);
    search.setJustification (juce::Justification::centredLeft);
    search.onTextChange = [this] { refilter(); };
    search.onReturnKey = [this] { for (int r = 0; r < (int) rows.size(); ++r) if (rows[(size_t) r].kind == Row::Aura || rows[(size_t) r].kind == Row::Model) { chooseRow (r); break; } };
    addAndMakeVisible (search);
    list.setModel (this);
    list.setRowHeight (44);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    list.setOutlineThickness (0);
    addAndMakeVisible (list);
    brandFilter.setTextWhenNothingSelected ("Toutes les marques"_t);
    brandFilter.setTooltip ("Filtrer la base OPRA par marque"_t);
    typeFilter.addItem ("Tous les types"_t, 1);
    for (int i = 0; i < 4; ++i) typeFilter.addItem (subtypeLabel (subtypes[i]), i + 2);
    typeFilter.setSelectedId (1, juce::dontSendNotification);
    for (auto* cb : { &brandFilter, &typeFilter }) { cb->onChange = [this] { refilter(); }; addChildComponent (cb); }
    pinButton.onClick = [this] { togglePin(); };
    pinButton.setTooltip ("Épingler ce modèle dans « Mes casques » (8 au maximum), en haut de la liste"_t);
    duplicateButton.setButtonText ("Dupliquer vers l'EQ utilisateur"_t);
    duplicateButton.setTooltip ("Copie le profil dans l'égaliseur paramétrique pour l'ajuster (le profil d'origine ne change pas)"_t);
    duplicateButton.onClick = [this] { duplicateToUserEq(); };
    opraLink.setButtonText ("github.com/opra-project/OPRA");
    opraLink.setURL (juce::URL ("https://github.com/opra-project/OPRA"));
    opraLink.setFont (style::font (11.5f), false, juce::Justification::centredLeft);
    opraLink.setTooltip ("OPRA : base ouverte de profils d'égalisation casque (données sous licence CC BY-SA 4.0)"_t);
    for (auto* b : std::initializer_list<juce::Component*> { &pinButton, &duplicateButton, &opraLink }) addChildComponent (b);
    opraLogo = juce::ImageCache::getFromMemory (NXData::opra_logo_png, NXData::opra_logo_pngSize);

    addAndMakeVisible (graph);
    graph.onChange = [this] (const hpeq::ParametricBands& b, bool final) { bandsChanged (b, final); };
    for (int i = 0; i < 7; ++i)
    {
        auto* strip = bands.add (new BandStrip (c, i));
        strip->onChange = [this] (int index, const hpeq::Band& band, bool final)
        {
            auto b = ctx.studioTools().parametricBands();
            b[(size_t) index] = band;
            bandsChanged (b, final);
        };
        addChildComponent (strip);
    }
    resetButton.onClick = [this] { bandsChanged (hpeq::flatParametric(), true); syncControls(); };
    addBandButton.setButtonText ("+ Bande"_t);
    addBandButton.setTooltip ("Ajoute une bande (20 au maximum, tous types de filtres)"_t);
    addBandButton.onClick = [this]
    {
        auto b = ctx.studioTools().parametricBands();
        if (b.count >= hpeq::ParametricBands::capacity) return;
        b[(size_t) b.count++] = { hpeq::BandType::Peak, 1000.0, 0.0, 1.0 };
        bandPage = (b.count - 1) / 7;
        bandsChanged (b, true);
        syncControls();
    };
    pageButton.onClick = [this] { ++bandPage; if (bandPage * 7 >= ctx.studioTools().parametricBands().count) bandPage = 0; syncControls(); resized(); };
    for (auto* b : { &addBandButton, &pageButton }) addChildComponent (b);
    addPeqButton.setTooltip ("Un égaliseur paramétrique à vous, en plus du profil casque (en série, 64 bits) : ses bandes ne changent pas quand vous changez de casque."_t);
    addPeqButton.onClick = [this]
    {
        // its own bands (flat the first time, then the user's last ones): never a copy of the headphone curve
        if (! ctx.studioTools().peqActive()) ctx.setParametricEq (ctx.studioTools().parametricBands(), true, true);
        syncControls();
        setView (View::Parametric);
    };
    addChildComponent (addPeqButton);
    copyButton.onClick = [this]
    {
        const auto& s = ctx.studioTools();
        if (! s.hasHeadphone()) { ctx.showMessage ("Choisissez d'abord un profil casque"_t); return; }
        ctx.setParametricEq (toUserBands (s), true, true);
        bandPage = 0;
        syncControls();
        ctx.showMessage ("Courbe copiée dans l'égaliseur paramétrique : "_t + s.headphone().displayName());
        repaint();
    };
    saveButton.onClick = [this]
    {
        auto* w = new juce::AlertWindow ("Preset de l'égaliseur paramétrique"_t, "Nom du preset :"_t, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", {});
        w->addButton ("Enregistrer"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<AuraDspPanel> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
        {
            if (safe == nullptr || result != 1) return;
            const auto name = w->getTextEditorContents ("name").trim();
            if (name.isEmpty()) return;
            safe->ctx.saveParametricPreset (name);
            safe->syncControls();
            safe->ctx.showMessage ("Preset enregistré : "_t + name);
        }), true);
    };
    userPresets.setTextWhenNothingSelected ("Presets utilisateur"_t);
    userPresets.onChange = [this]
    {
        if (userPresets.getSelectedId() > 0 && ctx.loadParametricPreset (userPresets.getText())) { syncControls(); repaint(); }
    };
    for (auto* b : std::initializer_list<juce::Component*> { &resetButton, &copyButton, &saveButton, &userPresets }) addChildComponent (b);
    refilter();
    setVisible (false);
}

void AuraDspPanel::open()
{
    loadOpra();
    refreshFirs();
    syncControls();
    setView (ctx.studioTools().peqActive() && ! ctx.studioTools().eqActive() ? View::Parametric : rowShown (HeadphoneEq) ? View::Headphone : View::E9ds);
    setVisible (true);
    toFront (true);
    resized();
    startTimerHz (2);           // source / bit-perfect state, and the debounced save while it is open
}

void AuraDspPanel::close()
{
    if (saveQueued) bandsChanged (ctx.studioTools().parametricBands(), true);
    stopTimer();
    setVisible (false);
}

void AuraDspPanel::timerCallback()
{
    if (saveQueued) bandsChanged (ctx.studioTools().parametricBands(), true);
    if (view == View::E9ds && ++e9Ticks % 8 != 0) { repaint (e9Meter); return; }
    syncControls();
    repaint();
}

void AuraDspPanel::bandsChanged (const hpeq::ParametricBands& b, bool final)
{
    // live in the DSP at once; written to settings.json at the end of a gesture (or by the timer)
    ctx.setParametricEq (b, ctx.studioTools().peqActive(), final);
    saveQueued = ! final;
    layoutBands();
    graph.repaint();
    repaint (left);
}

void AuraDspPanel::syncControls()
{
    refreshPresetButton();
    const auto& s = ctx.studioTools();
    headroom.setToggleState (s.autoHeadroom.load(), juce::dontSendNotification);
    truePeak.setToggleState (ctx.engine().getSettings().autoTruePeak, juce::dontSendNotification);
    smart.setToggleState (ctx.engine().getSettings().smartComfort, juce::dontSendNotification);
    tpCeiling.setButtonText (ctx.engine().getSettings().truePeakCeilingDb < -0.75 ? "-1,0 dBTP" : "-0,5 dBTP");
    crossfeed.setToggleState (s.crossfeed.load(), juce::dontSendNotification);
    hpEq.setToggleState (s.eqActive(), juce::dontSendNotification);
    peq.setToggleState (s.peqActive(), juce::dontSendNotification);
    phase.setToggleState (s.invertPhase.load(), juce::dontSendNotification);
    const auto& e = ctx.e9ds();
    fir.setToggleState (ctx.convolution().isEnabled() && ctx.convolution().filterId().isNotEmpty(), juce::dontSendNotification);
    if (! firTrim.isMouseButtonDown()) firTrim.setValue (ctx.convolution().trimDb(), juce::dontSendNotification);
    const auto& ai = ctx.stageAir();
    stageAir.setToggleState (ai.enabled.load(), juce::dontSendNotification);
    if (! airAmount.isMouseButtonDown()) airAmount.setValue (ai.intensity.load() * 100.0, juce::dontSendNotification);
    for (int i = 0; i < 3; ++i) airPreset[i].setToggleState (ai.preset.load() == i, juce::dontSendNotification);
    e9ds.setToggleState (e.enabled.load(), juce::dontSendNotification);
    if (! e9Focus.isMouseButtonDown()) e9Focus.setValue (e.focusHz.load(), juce::dontSendNotification);
    if (! e9Amount.isMouseButtonDown()) e9Amount.setValue (-e.amountDb.load(), juce::dontSendNotification);
    e9Split.setToggleState (e.mode.load() == E9dsState::SplitBand, juce::dontSendNotification);
    e9Hf.setToggleState (e.mode.load() == E9dsState::DynamicHf, juce::dontSendNotification);
    addPeqButton.setButtonText (s.peqActive() ? "EQ paramétrique ›"_t : "+ EQ paramétrique"_t);
    if (const bool show = view == View::Headphone && s.eqActive(); show != addPeqButton.isVisible()) { addPeqButton.setVisible (show); resized(); }
    layoutBands();
    const bool opraOn = s.hasHeadphone() && s.headphone().isOpra();
    pinButton.setEnabled (opraOn);
    pinButton.setButtonText (opraOn && pinnedModels().contains (activeModelKey()) ? "★ Dans Mes casques"_t : "☆ Épingler"_t);
    duplicateButton.setEnabled (s.hasHeadphone());
    const auto names = ctx.getParametricPresetNames();
    if (names.size() != userPresets.getNumItems())
    {
        userPresets.clear (juce::dontSendNotification);
        for (int i = 0; i < names.size(); ++i) userPresets.addItem (names[i], i + 1);
    }
}

bool AuraDspPanel::proBlocked (juce::ToggleButton& b)
{
    // Aura Free: a Premium stage is not switched on; the invitation shows, the switch goes back
    if (! b.getToggleState() || ctx.isPremium()) return false;
    b.setToggleState (false, juce::dontSendNotification);
    ctx.showUpsell (UpsellReason::DspPremium);
    return true;
}

void AuraDspPanel::paintOverChildren (juce::Graphics& g)
{
    if (ctx.isPremium()) return;
    const auto& t = ctx.theme();
    for (auto* b : { &smart, &e9ds, &stageAir, &fir })
        if (b->isShowing() && b->getWidth() > 0)
            style::drawProBadge (g, { (float) b->getRight() + 4.0f, (float) b->getY() - 6.0f }, t.accent(), t.bg());
}

void AuraDspPanel::e9Changed (bool persist)
{
    auto& e = ctx.e9ds();
    if (persist) ctx.setE9ds (e9ds.getToggleState(), e9Focus.getValue(), -e9Amount.getValue(), e.mode.load());
    else e.set (e9ds.getToggleState(), e9Focus.getValue(), -e9Amount.getValue(), e.mode.load());     // live while dragging
    syncControls();
    repaint();
}

void AuraDspPanel::airChanged (bool persist)
{
    auto& a = ctx.stageAir();
    if (persist) ctx.setStageAir (stageAir.getToggleState(), a.preset.load(), airAmount.getValue() / 100.0);
    else a.set (stageAir.getToggleState(), a.preset.load(), airAmount.getValue() / 100.0);        // live while dragging
    syncControls();
    repaint();
}

void AuraDspPanel::setView (View v)
{
    view = v;
    const bool p = v == View::Parametric, h = v == View::Headphone, e = v == View::E9ds, a = v == View::Air, f = v == View::Fir;
    for (auto* c : std::initializer_list<juce::Component*> { &firImport, &firRename, &firDelete, &firTrim, &firList }) c->setVisible (f);
    if (f) refreshFirs();
    else firOrder.setVisible (false);
    for (auto* c : std::initializer_list<juce::Component*> { &search, &list, &brandFilter, &typeFilter, &pinButton, &duplicateButton, &opraLink }) c->setVisible (h);
    graph.setVisible (! e && ! a && ! f);
    for (auto* c : std::initializer_list<juce::Component*> { &airAmount, &airPreset[0], &airPreset[1], &airPreset[2] }) c->setVisible (a);
    for (auto* c : std::initializer_list<juce::Component*> { &e9Focus, &e9Amount, &e9Split, &e9Hf, &e9Sib, &e9Bril }) c->setVisible (e);
    addPeqButton.setVisible (h && ctx.studioTools().eqActive());
    graph.editable = p;
    layoutBands();
    for (auto* c : std::initializer_list<juce::Component*> { &resetButton, &copyButton, &saveButton, &userPresets }) c->setVisible (p);
    startTimerHz (e ? 15 : 2);       // E9DS: the reduction meter
    resized();
    repaint();
}

void AuraDspPanel::layoutBands()
{
    // 7 bands: Bass ... Treble; more: pages of 7 strips ("Bandes 8-14 ›"), every filter type
    const auto b = ctx.studioTools().parametricBands();
    const bool free = b.count != 7, shown = view == View::Parametric;
    const int pages = (b.count + 6) / 7;
    bandPage = juce::jlimit (0, pages - 1, bandPage);
    for (int k = 0; k < 7; ++k)
    {
        const int i = bandPage * 7 + k;
        bands[k]->setSlot (i, free);
        bands[k]->setVisible (shown && i < b.count);
        bands[k]->setBand (b[(size_t) i]);
    }
    const int next = (bandPage + 1) % pages;
    pageButton.setButtonText ("Bandes "_t + juce::String (next * 7 + 1) + "-" + juce::String (juce::jmin (b.count, next * 7 + 7)) + " ›");
    pageButton.setVisible (shown && pages > 1);
    addBandButton.setVisible (shown && b.count < hpeq::ParametricBands::capacity);
}

void AuraDspPanel::loadOpra()
{
    if (opra != nullptr || opraLoading) return;
    opraLoading = true;
    juce::Component::SafePointer<AuraDspPanel> safe (this);
    // 12 000+ profiles: parsed and indexed on a worker thread, the list fills in when it is ready
    juce::Thread::launch ([safe]
    {
        auto idx = std::make_shared<OpraIndex>();
        const auto& db = opra::embedded();
        idx->db = &db;
        idx->profilesOf.resize (db.products.size());
        for (int i = 0; i < (int) db.profiles.size(); ++i) idx->profilesOf[(size_t) db.profiles[(size_t) i].product].push_back (i);
        idx->haystack.resize (db.products.size());
        idx->key.resize (db.products.size());
        std::set<juce::String> brands;
        for (int p = 0; p < (int) db.products.size(); ++p)
        {
            const auto& list = idx->profilesOf[(size_t) p];
            if (list.empty()) continue;
            const auto& prod = db.products[(size_t) p];
            const auto vendor = db.vendors[(size_t) prod.vendor];
            juce::String h = vendor + " " + prod.name + " " + (vendor + prod.name).removeCharacters (" -") + " " + subtypeLabel (prod.subtype);
            for (int e : list) h << " " << db.profiles[(size_t) e].author << " " << db.profiles[(size_t) e].details;
            idx->haystack[(size_t) p] = h.toLowerCase();
            idx->key[(size_t) p] = db.profiles[(size_t) list.front()].id.upToFirstOccurrenceOf ("::", false, false);
            idx->models.push_back (p);
            brands.insert (vendor);
        }
        std::sort (idx->models.begin(), idx->models.end(), [&db] (int a, int b)
        {
            const auto& pa = db.products[(size_t) a]; const auto& pb = db.products[(size_t) b];
            const int v = db.vendors[(size_t) pa.vendor].compareIgnoreCase (db.vendors[(size_t) pb.vendor]);
            return v != 0 ? v < 0 : pa.name.compareNatural (pb.name) < 0;
        });
        idx->brands.assign (brands.begin(), brands.end());
        std::sort (idx->brands.begin(), idx->brands.end(), [] (const juce::String& a, const juce::String& b) { return a.compareIgnoreCase (b) < 0; });
        juce::MessageManager::callAsync ([safe, idx]
        {
            auto* self = safe.getComponent();
            if (self == nullptr) return;
            self->opra = idx;
            self->brandFilter.addItem ("Toutes les marques"_t, 1);
            for (int i = 0; i < (int) idx->brands.size(); ++i) self->brandFilter.addItem (idx->brands[(size_t) i], i + 2);
            self->brandFilter.setSelectedId (1, juce::dontSendNotification);
            self->refilter();
        });
    });
}

juce::StringArray AuraDspPanel::pinnedModels() const
{
    juce::StringArray out;
    if (auto* a = ctx.settings().get ("opraPins").getArray())
        for (auto& v : *a) if (out.size() < maxPins) out.addIfNotAlreadyThere (v.toString());
    return out;
}

int AuraDspPanel::modelOfKey (const juce::String& key) const
{
    if (opra != nullptr)
        for (int p : opra->models) if (opra->key[(size_t) p] == key) return p;
    return -1;
}

juce::String AuraDspPanel::activeModelKey() const
{
    const auto& hp = ctx.studioTools().headphone();
    return hp.isOpra() ? hp.id.upToFirstOccurrenceOf ("::", false, false) : juce::String();
}

void AuraDspPanel::togglePin()
{
    const auto key = activeModelKey();
    if (key.isEmpty()) return;
    auto pins = pinnedModels();
    if (pins.contains (key)) pins.removeString (key);
    else if (pins.size() >= maxPins) { ctx.showMessage ("« Mes casques » : 8 casques au maximum, retirez-en un d'abord"_t); return; }
    else pins.add (key);
    juce::Array<juce::var> list;
    for (auto& k : pins) list.add (k);
    ctx.settings().set ("opraPins", list);
    syncControls();
    refilter();
}

void AuraDspPanel::duplicateToUserEq()
{
    const auto& s = ctx.studioTools();
    if (! s.hasHeadphone()) return;
    const auto b = toUserBands (s);
    ctx.setParametricEq (b, true, true);
    ctx.setHeadphoneBypass (true);          // the copy replaces it: not the same correction twice
    bandPage = 0;
    showPeq = true;
    saveStages();
    ctx.showMessage ("Copié dans l'égaliseur utilisateur ("_t + juce::String (b.count) + " bandes), profil d'origine contourné : "_t + s.headphone().displayName());
    syncControls();
    setView (View::Parametric);
}

void AuraDspPanel::chooseOpraProfile (int e)
{
    if (opra == nullptr || e < 0 || e >= (int) opra->db->profiles.size()) return;
    const auto& db = *opra->db;
    const auto& p = db.profiles[(size_t) e];
    // a copy: the OPRA data itself is never changed
    ctx.setHeadphoneProfile ({ p.id, db.modelOf (p), db.vendorOf (p), p.author, p.details, p.bands, p.preampDb }, false);
    syncControls();
    list.repaint();
    repaint();
}

void AuraDspPanel::refilter()
{
    rows.clear();
    const auto q = search.getText().trim();
    const bool filtered = brandFilter.getSelectedId() > 1 || typeFilter.getSelectedId() > 1;
    auto addModel = [this] (int p)
    {
        rows.push_back ({ Row::Model, p, {} });
        if (p == expanded) for (int e : opra->profilesOf[(size_t) p]) rows.push_back ({ Row::Profile, e, {} });
    };
    // Mes casques (the full list only: a search or a filter goes through the whole base)
    if (opra != nullptr && q.isEmpty() && ! filtered)
    {
        bool header = false;
        for (auto& key : pinnedModels())
            if (const int p = modelOfKey (key); p >= 0)
            {
                if (! header) { rows.push_back ({ Row::Header, 0, "MES CASQUES"_t }); header = true; }
                addModel (p);
            }
    }
    if (! filtered)
        for (int studio = 0; studio < 2; ++studio)
        {
            bool header = false;
            for (int i = 0; i < (int) hpeq::presets().size(); ++i)
            {
                const auto& p = hpeq::presets()[(size_t) i];
                if (p.studioCurve != (studio == 1) || ! hpeq::matches (p, q)) continue;
                if (! header) { rows.push_back ({ Row::Header, 0, studio == 0 ? "PROFILS AURA"_t : "COURBES STUDIO"_t }); header = true; }
                rows.push_back ({ Row::Aura, i, {} });
            }
        }
    opraHeaderRow = (int) rows.size();
    if (opra == nullptr) { rows.push_back ({ Row::Header, 0, "OPRA" }); rows.push_back ({ Row::Note, 0, "Chargement de la base OPRA…"_t }); }
    else if (! opra->db->ok()) { rows.push_back ({ Row::Header, 0, "OPRA" }); rows.push_back ({ Row::Note, 0, "Base OPRA indisponible : "_t + opra->db->error }); }
    else
    {
        const auto words = juce::StringArray::fromTokens (q.toLowerCase(), " ", {});
        const auto brand = brandFilter.getSelectedId() > 1 ? brandFilter.getText() : juce::String();
        const juce::String type = typeFilter.getSelectedId() > 1 ? subtypes[typeFilter.getSelectedId() - 2] : "";
        std::vector<int> found;
        for (int p : opra->models)
        {
            const auto& prod = opra->db->products[(size_t) p];
            if (brand.isNotEmpty() && opra->db->vendors[(size_t) prod.vendor] != brand) continue;
            if (type.isNotEmpty() && prod.subtype != type) continue;
            bool all = true;
            for (auto& w : words) if (! opra->haystack[(size_t) p].contains (w)) { all = false; break; }
            if (all) found.push_back (p);
        }
        rows.push_back ({ Row::Header, 0, "OPRA · "_t + juce::String ((int) found.size()) + (found.size() == 1 ? " modèle"_t : " modèles"_t) });
        for (int p : found) addModel (p);
        if (found.empty()) rows.push_back ({ Row::Note, 0, "Aucun modèle ne correspond"_t });
    }
    list.updateContent();
    list.repaint();
}

int AuraDspPanel::visiblePresetCount() const
{
    return (int) std::count_if (rows.begin(), rows.end(), [] (const Row& r) { return r.kind == Row::Aura; });
}

juce::String AuraDspPanel::visiblePresetName (int n) const
{
    for (auto& r : rows) if (r.kind == Row::Aura && n-- == 0) return hpeq::presets()[(size_t) r.index].displayName();
    return {};
}

int AuraDspPanel::visibleOpraModelCount() const
{
    int n = 0;
    for (int r = opraHeaderRow; r < (int) rows.size(); ++r) n += rows[(size_t) r].kind == Row::Model ? 1 : 0;
    return n;
}

juce::String AuraDspPanel::visibleOpraModelName (int n) const
{
    for (int r = opraHeaderRow; r < (int) rows.size(); ++r) if (rows[(size_t) r].kind == Row::Model && n-- == 0) return rowText (r);
    return {};
}

int AuraDspPanel::openOpraModel (int n)
{
    for (int r = opraHeaderRow; r < (int) rows.size(); ++r)
        if (rows[(size_t) r].kind == Row::Model && n-- == 0) { chooseRow (r); return r; }
    return -1;
}

juce::String AuraDspPanel::rowText (int row) const
{
    if (row < 0 || row >= (int) rows.size()) return {};
    const auto& r = rows[(size_t) row];
    switch (r.kind)
    {
        case Row::Aura:    return hpeq::presets()[(size_t) r.index].displayName();
        case Row::Model:   { const auto& p = opra->db->products[(size_t) r.index]; return opra->db->vendors[(size_t) p.vendor] + " " + p.name; }
        case Row::Profile: { const auto& p = opra->db->profiles[(size_t) r.index]; return p.author + (p.details.isNotEmpty() ? " · " + p.details : juce::String()); }
        case Row::Header: case Row::Note: default: return r.text;
    }
}

void AuraDspPanel::chooseRow (int row)
{
    if (row < 0 || row >= (int) rows.size()) return;
    const auto& r = rows[(size_t) row];
    if (r.kind == Row::Aura) choosePreset (r.index);
    else if (r.kind == Row::Profile) chooseOpraProfile (r.index);
    else if (r.kind == Row::Model)
    {
        expanded = expanded == r.index ? -1 : r.index;
        const auto pos = list.getViewport()->getViewPosition();
        refilter();
        list.getViewport()->setViewPosition (pos);
    }
}

void AuraDspPanel::choosePreset (int index)
{
    ctx.setHeadphoneEq (index, false);
    syncControls();
    list.repaint();
    repaint();
}

void AuraDspPanel::chooseMonitor (int index)
{
    using M = StudioToolsState::Monitor;
    const M modes[] = { M::Stereo, M::Mono, M::MidSolo, M::SideSolo };
    auto& s = ctx.studioTools();
    ctx.setListening (modes[juce::jlimit (0, 3, index)], s.crossfeed.load(), s.invertPhase.load());
    repaint();
}

void AuraDspPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool)
{
    if (row < 0 || row >= (int) rows.size()) return;
    const auto& t = ctx.theme();
    const auto& s = ctx.studioTools();
    const auto& r = rows[(size_t) row];
    if (r.kind == Row::Header || r.kind == Row::Note)
    {
        g.setColour (t.textDim());
        g.setFont (r.kind == Row::Header ? style::font (11.5f, true) : style::font (12.5f));
        g.drawText (r.text, 6, 0, w - 12, h - 4, r.kind == Row::Header ? juce::Justification::bottomLeft : juce::Justification::centredLeft, true);
        return;
    }
    const auto* aura = r.kind == Row::Aura ? &hpeq::presets()[(size_t) r.index] : nullptr;
    const auto* prof = r.kind == Row::Profile ? &opra->db->profiles[(size_t) r.index] : nullptr;
    const bool on = aura != nullptr ? s.eqPreset.load() == r.index
                  : prof != nullptr ? s.headphone().id == prof->id
                  : opra->key[(size_t) r.index] == activeModelKey();
    auto area = juce::Rectangle<float> (prof != nullptr ? 30.0f : 0.0f, 2.0f, (float) w - (prof != nullptr ? 30.0f : 0.0f), (float) h - 4.0f);
    if (on || list.getRowContainingPosition (list.getMouseXYRelative().x, list.getMouseXYRelative().y) == row)
    {
        g.setColour (on ? t.accent().withAlpha (r.kind == Row::Model ? 0.07f : 0.14f) : style::neutral().withAlpha (0.06f));
        g.fillRoundedRectangle (area, 9.0f);
    }
    auto inner = area.reduced (10.0f, 4.0f);
    juce::String title, sub;
    if (aura != nullptr)
    {
        style::drawIcon (g, aura->studioCurve ? style::Icon::Studio : style::Icon::Headphones, inner.removeFromLeft (22.0f).withSizeKeepingCentre (18.0f, 18.0f), on ? t.accent() : t.textDim());
        inner.removeFromLeft (10.0f);
        title = aura->studioCurve ? tr (juce::String::fromUTF8 (aura->name)) : aura->displayName();
        const juce::String sig = juce::String::fromUTF8 (aura->signature);
        sub = sig.isNotEmpty() ? sig : aura->studioCurve ? "Courbe studio"_t : juce::String (aura->numBands) + " bandes"_t;
    }
    else if (prof != nullptr)
    {
        // the profile's creator first (more visible than the database it comes from)
        title = prof->author;
        sub = (prof->details.isNotEmpty() ? prof->details + "  ·  " : juce::String()) + juce::String ((int) prof->bands.size()) + " bandes · préampli "_t + dB (prof->preampDb);
    }
    else
    {
        const auto& p = opra->db->products[(size_t) r.index];
        style::drawIcon (g, style::Icon::Headphones, inner.removeFromLeft (22.0f).withSizeKeepingCentre (18.0f, 18.0f), on ? t.accent() : t.textDim());
        inner.removeFromLeft (10.0f);
        g.setColour (t.textDim());
        g.setFont (style::font (13.0f, true));
        g.drawText (r.index == expanded ? juce::String::fromUTF8 ("\xe2\x96\xbe") : juce::String::fromUTF8 ("\xe2\x96\xb8"), inner.removeFromRight (16.0f), juce::Justification::centred);
        if (pinnedModels().contains (opra->key[(size_t) r.index]))
        {
            g.setColour (t.accent());
            g.drawText (juce::String::fromUTF8 ("\xe2\x98\x85"), inner.removeFromRight (18.0f), juce::Justification::centred);
        }
        const int n = (int) opra->profilesOf[(size_t) r.index].size();
        title = opra->db->vendors[(size_t) p.vendor] + " " + p.name;
        sub = juce::String (n) + (n == 1 ? " profil"_t : " profils"_t) + "  ·  " + subtypeLabel (p.subtype);
    }
    if (on && r.kind != Row::Model)
    {
        auto led = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ inner.getRight() - 6.0f, inner.getCentreY() });
        g.setColour (s.eqActive() ? t.accent() : t.textDim());
        g.fillEllipse (led);
        inner.removeFromRight (18.0f);
    }
    g.setColour (t.textCol());
    g.setFont (style::font (13.5f, true));
    g.drawText (title, inner.removeFromTop (inner.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
    g.setColour (t.textDim());
    g.setFont (style::font (11.5f));
    g.drawText (sub, inner, juce::Justification::topLeft, true);
}

void AuraDspPanel::paintHeadphoneInfo (juce::Graphics& g)
{
    // under the list: who made the profile (first), its preamp and bands, and where it comes from (OPRA, its licence, its link)
    const auto& t = ctx.theme();
    const auto& s = ctx.studioTools();
    const auto& hp = s.headphone();
    g.setColour (style::neutral().withAlpha (0.04f));
    g.fillRoundedRectangle (hpInfo.toFloat(), 10.0f);
    auto r = hpInfo.reduced (12, 8).withTrimmedRight (duplicateButton.getWidth() + 12);
    const auto l1 = r.removeFromTop (20), l2 = r.removeFromTop (17), l3 = r.removeFromTop (17);
    auto l4 = r;
    if (s.hasHeadphone())
    {
        g.setColour (t.textCol());
        g.setFont (style::font (14.0f, true));
        const auto who = hp.isOpra() ? "Profil créé par "_t + hp.author : "Profil Aura"_t;
        g.drawText (who, l1, juce::Justification::centredLeft, true);
        if (hp.isOpra() && hp.details.isNotEmpty())
        {
            g.setColour (t.textDim());
            g.setFont (style::font (12.0f));
            g.drawText ("·  " + hp.details, l1.withTrimmedLeft ((int) style::textWidth (style::font (14.0f, true), who) + 8), juce::Justification::centredLeft, true);
        }
        g.setColour (t.textCol());
        g.setFont (style::font (12.0f));
        g.drawText (hp.displayName() + "  ·  " + juce::String ((int) hp.bands.size()) + " bandes"_t + "  ·  "
                        + (hp.isOpra() ? "Préampli : profil "_t + dB (hp.preampDb) + " · appliqué "_t : "Préampli appliqué "_t)
                        + dB (s.eqPreampDb.load()) + (s.eqBypass.load() ? "  ·  contourné"_t : juce::String()),
                    l2, juce::Justification::centredLeft, true);
        g.setColour (t.textDim());
        g.setFont (style::font (11.0f));
        g.drawText (bandsSummary (hp.bands), l3, juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (t.textDim());
        g.setFont (style::font (13.0f));
        g.drawText ("Choisissez un profil : Profils Aura ou base OPRA (cliquez un modèle pour voir ses profils)"_t, l1.getUnion (l2), juce::Justification::centredLeft, true);
    }
    // OPRA: logo, description, link (the link itself is the opraLink button, right of the text)
    if (opraLogo.isValid())
    {
        auto logo = l4.removeFromLeft (40).withSizeKeepingCentre (36, 14);
        g.setColour (t.textCol());
        g.drawImage (opraLogo, logo.toFloat(), juce::RectanglePlacement::centred, true);
    }
    l4.removeFromLeft (6);
    g.setColour (t.textDim());
    g.setFont (style::font (11.0f));
    const auto desc = hp.isOpra() ? "Distribué par OPRA · CC BY-SA 4.0"_t : "Profils casque ouverts OPRA · CC BY-SA 4.0"_t;
    g.drawText (desc, l4, juce::Justification::centredLeft, true);
}

juce::Rectangle<int> AuraDspPanel::panelBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (juce::jmin (1120, getWidth() - 48), juce::jmin (740, getHeight() - 40));
}

bool AuraDspPanel::rowShown (int row) const
{
    const auto& s = ctx.studioTools();
    switch (row)
    {
        case HeadphoneEq:   return showHp || s.hasHeadphone();
        case ParametricEq:  return showPeq || s.peqActive();
        case Polarity:      return showPhase || s.invertPhase.load();
        case Air:           return showAir || ctx.stageAir().enabled.load();
        case Fir:           return showFir || ctx.convolution().isEnabled();
        default:            return true;
    }
}

int AuraDspPanel::slotOf (int row) const
{
    int n = 0;
    for (int r = 0; r < row; ++r) if (rowShown (r)) ++n;
    return n;
}

int AuraDspPanel::shownRows() const { return slotOf (numRows); }

/** Rows are laid out in order, the hidden optional stages take no room (row == numRows: just after the last one). */
juce::Rectangle<int> AuraDspPanel::rowBounds (int row) const
{
    return { left.getX(), left.getY() + slotOf (row) * rowH, left.getWidth(), rowH };
}

bool AuraDspPanel::isStageShown (Stage st) const
{
    return rowShown (st == Stage::HeadphoneEq ? HeadphoneEq : st == Stage::ParametricEq ? ParametricEq : st == Stage::Polarity ? Polarity : st == Stage::Air ? Air : Fir);
}

void AuraDspPanel::saveStages()
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("hp", showHp);
    o->setProperty ("peq", showPeq);
    o->setProperty ("phase", showPhase);
    o->setProperty ("air", showAir);
    o->setProperty ("fir", showFir);
    ctx.settings().set ("dspStages", juce::var (o));
}

void AuraDspPanel::addStage (Stage st)
{
    flagOf (st) = true;
    saveStages();
    if (st == Stage::HeadphoneEq) setView (View::Headphone);
    else if (st == Stage::ParametricEq) setView (View::Parametric);
    else if (st == Stage::Air) setView (View::Air);
    else if (st == Stage::Fir) setView (View::Fir);
    syncControls();
    resized();
    repaint();
}

void AuraDspPanel::removeStage (Stage st)
{
    flagOf (st) = false;
    saveStages();
    if ((st == Stage::HeadphoneEq && view == View::Headphone) || (st == Stage::ParametricEq && view == View::Parametric) || (st == Stage::Air && view == View::Air)
        || (st == Stage::Fir && view == View::Fir))
        setView (View::E9ds);
    resized();
    repaint();
}

void AuraDspPanel::showAddStageMenu()
{
    juce::PopupMenu m;
    struct Item { Stage st; juce::String name; bool inUse; };
    const auto& s = ctx.studioTools();
    const juce::String pro = ctx.isPremium() ? juce::String() : juce::String ("  ·  PRO");
    const Item items[] = { { Stage::HeadphoneEq, "Égaliseur casque (profils mesurés)"_t, s.eqPreset.load() >= 0 },
                           { Stage::ParametricEq, "Égaliseur paramétrique (7 bandes)"_t, s.peqActive() },
                           { Stage::Polarity, "Polarité (inversion Ø)"_t, s.invertPhase.load() },
                           { Stage::Air, "Stage Air (ouverture de scène, Side seul)"_t + pro, ctx.stageAir().enabled.load() },
                           { Stage::Fir, "Convolution FIR (correction de pièce, filtres .wav)"_t + pro, ctx.convolution().isEnabled() } };
    for (auto& it : items)
    {
        const bool shown = isStageShown (it.st);
        // an unused stage can be put away again; one in use stays (switch it off first)
        m.addItem (it.name, ! (shown && it.inUse), shown, [this, st = it.st, shown]
        {
            if (! shown) { addStage (st); return; }
            removeStage (st);
        });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addStageButton));
}

juce::String AuraDspPanel::presetName (int i)
{
    switch (i)
    {
        case 0: return "Bit-Perfect (tout désactivé)"_t;
        case 1: return "ZEYN Safe EarMaster";
        default: return "ZEYN Casque prêt à l'emploi"_t;
    }
}

juce::String AuraDspPanel::presetSummary (int i)
{
    switch (i)
    {
        case 0: return "Tous les traitements désactivés : sortie bit-perfect."_t;
        case 1: return "Smart Ear Comfort (E9DS en auto) + Auto-Headroom : protège les masters riches en aigus."_t;
        default: return "Momentum M2 + Smart Ear Comfort + Auto-Headroom : prêt à écouter, rien à régler."_t;
    }
}

void AuraDspPanel::applyPreset (int index)
{
    const char* ids[] = { DspPresets::bitPerfectId, DspPresets::safeEarId, DspPresets::readyCansId };
    loadChainPreset (ids[juce::jlimit (0, numPresets - 1, index)]);
}

void AuraDspPanel::loadChainPreset (const juce::String& id)
{
    auto& presets = ctx.dspPresets();
    const auto note = presets.load (id);
    // a stage the preset switches on is shown (the optional ones stay behind "+" otherwise)
    const auto& s = ctx.studioTools();
    showHp = showHp || s.eqActive();
    showPeq = showPeq || s.peqActive();
    showPhase = showPhase || s.invertPhase.load();
    showAir = showAir || ctx.stageAir().enabled.load();
    showFir = showFir || ctx.convolution().isEnabled();
    saveStages();
    syncControls();
    if (id == DspPresets::readyCansId) setView (View::Headphone);
    else if (view == View::Headphone && ! rowShown (HeadphoneEq)) setView (View::E9ds);
    resized();
    repaint();
    juce::String what = presets.nameOf (id);
    for (int i = 0; i < numPresets; ++i)
        if (id == juce::String (i == 0 ? DspPresets::bitPerfectId : i == 1 ? DspPresets::safeEarId : DspPresets::readyCansId)) what << " : " << presetSummary (i);
    ctx.showMessage (what + (note.isNotEmpty() ? "\n" + note : juce::String()));
}

void AuraDspPanel::refreshPresetButton()
{
    auto& presets = ctx.dspPresets();
    const auto id = presets.activeId();
    const auto name = presets.exists (id) ? presets.nameOf (id) : juce::String();
    const auto text = name.isEmpty() ? juce::String ("Presets AURA DSP"_t) : name + (presets.isModified() ? " *" : "");
    if (presetButton.getButtonText() != text) presetButton.setButtonText (text);
    const auto device = ctx.engine().getDeviceName();
    const auto linked = presets.linkedPreset (device, ctx.engine().getDeviceStableId (device));
    presetButton.setTooltip ("Préréglages de toute la chaîne : charger, enregistrer, importer, exporter (* : modifié depuis le chargement)"_t
                             + (linked.isNotEmpty() ? "\n" + "Sortie actuelle liée à « "_t + presets.nameOf (linked) + " »" : juce::String()));
}

void AuraDspPanel::askPresetName (const juce::String& title, const juce::String& initial, std::function<void (const juce::String&)> done)
{
    auto* w = new juce::AlertWindow (title, "Nom du préréglage :"_t, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", initial);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<AuraDspPanel> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, done] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim();
        if (safe != nullptr && r == 1 && name.isNotEmpty()) done (name);
    }), true);
}

void AuraDspPanel::showPresetMenu()
{
    auto& presets = ctx.dspPresets();
    const auto active = presets.activeId();
    const bool known = presets.exists (active);
    const bool userActive = known && ! active.startsWith ("builtin.");
    juce::PopupMenu m;
    m.addSectionHeader ("Préréglages intégrés"_t);
    bool userHeader = false;
    for (auto& p : presets.list())
    {
        if (! p.builtIn && ! userHeader) { m.addSectionHeader ("Mes préréglages"_t); userHeader = true; }
        m.addItem (p.name, true, p.id == active, [this, id = p.id] { loadChainPreset (id); });
    }
    m.addSeparator();
    juce::Component::SafePointer<AuraDspPanel> safe (this);
    m.addItem ("Enregistrer"_t, userActive && presets.isModified(), false, [this]
    {
        if (ctx.dspPresets().save()) ctx.showMessage ("Préréglage enregistré : "_t + ctx.dspPresets().nameOf (ctx.dspPresets().activeId()));
        refreshPresetButton();
    });
    m.addItem ("Enregistrer sous…"_t, [this]
    {
        askPresetName ("Enregistrer la chaîne AURA DSP"_t, {}, [this] (const juce::String& n)
        {
            const auto id = ctx.dspPresets().saveAs (n);
            ctx.showMessage ("Préréglage enregistré : "_t + ctx.dspPresets().nameOf (id));
            refreshPresetButton();
        });
    });
    m.addItem ("Renommer…"_t, userActive, false, [this, active]
    {
        askPresetName ("Renommer le préréglage"_t, ctx.dspPresets().nameOf (active), [this, active] (const juce::String& n)
        {
            ctx.dspPresets().rename (active, n);
            refreshPresetButton();
        });
    });
    m.addItem ("Dupliquer"_t, known, false, [this, active]
    {
        const auto id = ctx.dspPresets().duplicate (active);
        ctx.showMessage ("Copie créée : "_t + ctx.dspPresets().nameOf (id));
    });
    m.addItem ("Supprimer…"_t, userActive, false, [this, active, safe]
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Supprimer le préréglage"_t)
                                          .withMessage ("« "_t + ctx.dspPresets().nameOf (active) + " » sera supprimé (la chaîne en cours ne change pas)."_t)
                                          .withButton ("Supprimer"_t).withButton ("Annuler"_t).withAssociatedComponent (this),
                                      [safe, active] (int r)
                                      {
                                          if (r != 1 || safe == nullptr) return;
                                          safe->ctx.dspPresets().remove (active);
                                          safe->refreshPresetButton();
                                      });
    });
    m.addSeparator();
    {
        // this output's preset: loaded by itself when this DAC is chosen again (or plugged back)
        const auto device = ctx.engine().getDeviceName();
        const auto uid = ctx.engine().getDeviceStableId (device);
        const auto linked = presets.linkedPreset (device, uid);
        m.addItem ("Lier à la sortie actuelle"_t + (device.isNotEmpty() ? " (" + device + ")" : juce::String()), known && device.isNotEmpty(),
                   known && linked == active, [this, device, uid, active]
        {
            ctx.dspPresets().link (device, uid, active);
            ctx.showMessage ("« "_t + ctx.dspPresets().nameOf (active) + " » lié à "_t + device);
            refreshPresetButton();
        });
        m.addItem ("Dissocier la sortie actuelle"_t, linked.isNotEmpty(), false, [this, device, uid]
        {
            ctx.dspPresets().unlink (device, uid);
            ctx.showMessage ("Sortie dissociée : la chaîne ne change plus en la choisissant."_t);
            refreshPresetButton();
        });
        m.addItem ("Appliquer automatiquement les profils DSP par sortie"_t, true, presets.autoByDevice(),
                   [this] { ctx.dspPresets().setAutoByDevice (! ctx.dspPresets().autoByDevice()); });
    }
    m.addSeparator();
    m.addItem ("Importer…"_t, [this, safe]
    {
        presetChooser = std::make_unique<juce::FileChooser> ("Importer un préréglage AURA DSP"_t, juce::File(), "*.json");
        presetChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
            juce::String err;
            const auto id = safe->ctx.dspPresets().importFrom (fc.getResult(), err);
            safe->ctx.showMessage (id.isEmpty() ? "Préréglage refusé : "_t + err : "Préréglage importé : "_t + safe->ctx.dspPresets().nameOf (id));
        });
    });
    m.addItem ("Exporter…"_t, known, false, [this, safe, active]
    {
        presetChooser = std::make_unique<juce::FileChooser> ("Exporter le préréglage"_t,
                                                             juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                                 .getChildFile (juce::File::createLegalFileName (ctx.dspPresets().nameOf (active)) + ".json"), "*.json");
        presetChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [safe, active] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == juce::File()) return;
            const auto f = fc.getResult().withFileExtension ("json");
            safe->ctx.showMessage (safe->ctx.dspPresets().exportTo (active, f) ? "Préréglage exporté : "_t + f.getFileName() : juce::String ("Export impossible"_t));
        });
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton));
}

void AuraDspPanel::resized()
{
    auto p = panelBounds().reduced (24, 20);
    closeButton.setBounds (p.removeFromTop (40).removeFromRight (36).withSizeKeepingCentre (32, 32));
    p.removeFromTop (12);
    left = p.removeFromLeft (juce::jmin (390, p.getWidth() * 2 / 5));
    // the shown rows, "+ Ajouter un étage" and the monitor switch fit the panel: rows of 40 to 50 px
    rowH = juce::jlimit (40, 50, (left.getHeight() - 48) / (shownRows() + 1));
    juce::ToggleButton* toggles[] = { nullptr, &headroom, &truePeak, &crossfeed, &hpEq, &peq, &phase, &stageAir, &e9ds, &smart, &fir };
    for (int r = 1; r < numRows; ++r)
    {
        toggles[r]->setVisible (rowShown (r));
        toggles[r]->setBounds (rowBounds (r).removeFromRight (52).withSizeKeepingCentre (48, 28));
    }
    tpCeiling.setBounds (rowBounds (TruePeak).withTrimmedRight (56).removeFromRight (78).withSizeKeepingCentre (78, 26));
    addStageButton.setBounds (rowBounds (numRows).withTrimmedLeft (30).withSizeKeepingCentre (left.getWidth() - 30, 34).withTrimmedRight (60));
    {
        auto head = panelBounds().reduced (24, 20).removeFromTop (40);
        head.removeFromRight (44);
        presetButton.setBounds (head.removeFromRight (250).withSizeKeepingCentre (250, 32));
    }
    for (auto& [r, b] : infos)
    {
        b->setVisible (rowShown (r));
        // "+" right after the row's title (first half of the row, see drawRow)
        auto row = rowBounds (r);
        const int x = row.getX() + 30 + (int) style::textWidth (style::font (14.5f, true), tr (juce::String::fromUTF8 (rowTitles[r]))) + 6;
        b->setBounds (x, row.getY() + row.getHeight() / 2 + 2 - 17, InfoButton::size, InfoButton::size);
    }
    p.removeFromLeft (22);
    right = p;
    auto rr = right;
    rr.removeFromTop (24);                                  // view title
    if (view == View::E9ds)
    {
        rr.removeFromTop (10);
        auto modes = rr.removeFromTop (34).removeFromLeft (320);
        e9Split.setBounds (modes.removeFromLeft (156));
        modes.removeFromLeft (8);
        e9Hf.setBounds (modes);
        rr.removeFromTop (40);                              // "Fréquence" label
        e9Focus.setBounds (rr.removeFromTop (32));
        rr.removeFromTop (22);                              // markers 6.5 / 8-10 kHz
        auto pre = rr.removeFromTop (30).removeFromLeft (360);
        e9Sib.setBounds (pre.removeFromLeft (176));
        pre.removeFromLeft (8);
        e9Bril.setBounds (pre);
        rr.removeFromTop (40);                              // "Quantité" label
        e9Amount.setBounds (rr.removeFromTop (32));
        rr.removeFromTop (44);                              // meter label
        e9Meter = rr.removeFromTop (18);
    }
    else if (view == View::Fir)
    {
        rr.removeFromTop (8);
        auto top = rr.removeFromTop (34);
        firImport.setBounds (top.removeFromLeft (200));
        top.removeFromLeft (8);
        firRename.setBounds (top.removeFromLeft (120));
        top.removeFromLeft (8);
        firDelete.setBounds (top.removeFromLeft (110));
        top.removeFromLeft (8);
        firOrder.setBounds (top);
        rr.removeFromTop (8);
        firList.setBounds (rr.removeFromTop (juce::jlimit (102, 170, rr.getHeight() / 3)));
        rr.removeFromTop (8);
        firInfo = rr.removeFromTop (92);
        firTrim.setBounds (firInfo.reduced (12, 8).removeFromBottom (24).removeFromRight (juce::jmin (260, firInfo.getWidth() / 2)));
        rr.removeFromTop (8);
        firCurve = rr;
    }
    else if (view == View::Air)
    {
        rr.removeFromTop (10);
        auto pre = rr.removeFromTop (34);
        const int w = (juce::jmin (pre.getWidth(), 560) - 16) / 3;
        for (auto& b : airPreset) { b.setBounds (pre.removeFromLeft (w)); pre.removeFromLeft (8); }
        rr.removeFromTop (40);                              // "Intensité" label
        airAmount.setBounds (rr.removeFromTop (32));
    }
    else if (view == View::Headphone)
    {
        auto top = rr.removeFromTop (34);
        if (addPeqButton.isVisible()) { addPeqButton.setBounds (top.removeFromRight (190)); top.removeFromRight (8); }
        typeFilter.setBounds (top.removeFromRight (150));
        top.removeFromRight (8);
        brandFilter.setBounds (top.removeFromRight (170));
        top.removeFromRight (8);
        search.setBounds (top);
        rr.removeFromTop (8);
        graph.setBounds (rr.removeFromBottom (juce::jmin (190, rr.getHeight() / 3)));
        rr.removeFromBottom (8);
        hpInfo = rr.removeFromBottom (96);
        rr.removeFromBottom (8);
        list.setBounds (rr);
        auto buttons = hpInfo.reduced (12, 10).removeFromRight (230);
        pinButton.setBounds (buttons.removeFromTop (30));
        duplicateButton.setBounds (buttons.removeFromBottom (30));
        const auto bottomLine = hpInfo.reduced (12, 8).withTrimmedRight (242).removeFromBottom (hpInfo.getHeight() - 16 - 54);
        const int descW = (int) juce::jmax (style::textWidth (style::font (11.0f), "Distribué par OPRA · CC BY-SA 4.0"_t),
                                            style::textWidth (style::font (11.0f), "Profils casque ouverts OPRA · CC BY-SA 4.0"_t)) + 46 + 8;
        opraLink.setBounds (bottomLine.withTrimmedLeft (descW).withWidth (juce::jmin (200, juce::jmax (0, bottomLine.getWidth() - descW))));
    }
    else
    {
        auto buttons = rr.removeFromBottom (32);
        resetButton.setBounds (buttons.removeFromLeft (160));
        buttons.removeFromLeft (8);
        copyButton.setBounds (buttons.removeFromLeft (240));
        buttons.removeFromLeft (8);
        saveButton.setBounds (buttons.removeFromRight (180));
        buttons.removeFromRight (8);
        userPresets.setBounds (buttons);
        rr.removeFromBottom (10);
        auto strips = rr.removeFromBottom (juce::jmin (270, rr.getHeight() / 2 + 30));
        rr.removeFromBottom (10);
        graph.setBounds (rr);
        auto extra = strips.removeFromTop (28);
        addBandButton.setBounds (extra.removeFromRight (110).withTrimmedBottom (4));
        extra.removeFromRight (8);
        pageButton.setBounds (extra.removeFromRight (130).withTrimmedBottom (4));
        const int w = (strips.getWidth() - 6 * 6) / 7;
        for (int i = 0; i < 7; ++i) { bands[i]->setBounds (strips.removeFromLeft (w)); strips.removeFromLeft (6); }
    }
}

void AuraDspPanel::mouseUp (const juce::MouseEvent& e)
{
    if (! panelBounds().contains (e.getPosition())) { close(); return; }
    if (rowShown (HeadphoneEq) && rowBounds (HeadphoneEq).withTrimmedRight (60).contains (e.getPosition())) { setView (View::Headphone); return; }
    if (rowShown (ParametricEq) && rowBounds (ParametricEq).withTrimmedRight (60).contains (e.getPosition())) { setView (View::Parametric); return; }
    if (rowShown (Air) && rowBounds (Air).withTrimmedRight (60).contains (e.getPosition())) { setView (View::Air); return; }
    if (rowShown (Fir) && rowBounds (Fir).withTrimmedRight (60).contains (e.getPosition())) { setView (View::Fir); return; }
    if (rowBounds (E9ds).withTrimmedRight (60).contains (e.getPosition())) { setView (View::E9ds); return; }
    for (auto& [r, i] : monitorSegs) if (r.contains (e.getPosition())) { chooseMonitor (i); return; }
}

void AuraDspPanel::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    const auto mouse = getMouseXYRelative();
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    auto pf = panelBounds().toFloat();
    juce::Path shape;
    shape.addRoundedRectangle (pf, t.radius() + 4.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 40, { 0, 16 }).drawForPath (g, shape);
    style::paintGlass (g, *this, ctx, pf, t.radius() + 4.0f, true);

    auto head = panelBounds().reduced (24, 20).removeFromTop (40);
    g.setColour (t.textCol());
    g.setFont (style::font (26.0f, true));
    const auto title = juce::String ("AURA DSP");
    g.drawText (title, head, juce::Justification::centredLeft);
    head.removeFromLeft ((int) style::textWidth (style::font (26.0f, true), title) + 16);
    g.setColour (t.textDim());
    g.setFont (style::font (13.5f));
    g.drawText ("Aura Precision Audio Control · Moteur 64-bit"_t, head, juce::Justification::centredLeft);

    auto& s = ctx.studioTools();
    const auto path = ctx.engine().getSignalPath();
    const bool bitPerfect = ! path.nodes.empty() && path.overall == PathQuality::BitPerfect;
    const double preampDb = s.eqPreampDb.load();

    // left: the chain, one row per stage, joined by a line
    auto drawRow = [&] (int i, bool on, const juce::String& detail)
    {
        auto row = rowBounds (i);
        const bool selected = (i == HeadphoneEq && view == View::Headphone) || (i == ParametricEq && view == View::Parametric) || (i == E9ds && view == View::E9ds)
                              || (i == Air && view == View::Air) || (i == Fir && view == View::Fir);
        if (selected || ((i == HeadphoneEq || i == ParametricEq || i == Air || i == E9ds || i == Fir) && row.contains (mouse)))
        {
            g.setColour (selected ? style::neutral().withAlpha (0.08f) : style::neutral().withAlpha (0.04f));
            g.fillRoundedRectangle (row.toFloat().reduced (0.0f, 3.0f), 10.0f);
        }
        auto dot = juce::Rectangle<float> (10, 10).withCentre ({ (float) row.getX() + 12.0f, (float) row.getCentreY() });
        if (i > 0)
        {
            g.setColour (t.border());
            g.fillRect ((float) row.getX() + 11.5f, (float) row.getY() - (float) rowH / 2.0f + 6.0f, 1.0f, (float) rowH - 12.0f);
        }
        g.setColour (on ? t.accent() : t.textDim().withAlpha (0.5f));
        g.fillEllipse (dot);
        if (on) { g.setColour (t.accent().withAlpha (0.25f)); g.drawEllipse (dot.expanded (3.0f), 2.0f); }
        auto text = row.withTrimmedLeft (30).withTrimmedRight (i == TruePeak ? 140 : 60);
        g.setColour (t.textCol());
        g.setFont (style::font (14.5f, true));
        g.drawText (tr (juce::String::fromUTF8 (rowTitles[i])), text.removeFromTop (text.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawText (detail, text, juce::Justification::topLeft, true);
    };
    {
        const auto* tr0 = ctx.currentTrack();
        const juce::String src = tr0 != nullptr ? tr0->resolutionBadge() + "  ·  " + ctx.engine().getDeviceName() : juce::String ("Rien en lecture"_t);
        drawRow (Source, bitPerfect, src + (bitPerfect ? "  ·  Bit-perfect"_t : juce::String()));
    }
    const bool anyEq = s.eqActive() || s.peqActive() || s.firActive();     // a ready FIR counts before playback too
    drawRow (Headroom, anyEq && s.autoHeadroom.load(),
             s.autoHeadroom.load() ? (anyEq ? "Automatique : "_t + juce::String (preampDb, 1).replaceCharacter ('.', ',') + " dB, jamais d'écrêtage"_t : juce::String ("Automatique (aucun gain à compenser)"_t))
                                   : juce::String ("Désactivé : attention à l'écrêtage"_t));
    {
        // Auto-Headroom True Peak: the measurement of the track being played and what is applied to it
        const auto st = ctx.engine().getSettings();
        const auto& q = ctx.engine().getQueue();
        const int ci = ctx.engine().getCurrentIndex();
        const double tp = ci >= 0 && ci < (int) q.size() ? q[(size_t) ci].truePeakDb : std::numeric_limits<double>::quiet_NaN();
        const auto num = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ','); };
        const bool dsd = ctx.engine().getCurrentPlan().source.isDsd();
        const double att = ctx.engine().getTruePeakAttenuationDb();
        juce::String detail;
        if (! st.autoTruePeak) detail = "True Peak · désactivé"_t;
        else if (ci < 0) detail = "True Peak, plafond "_t + num (st.truePeakCeilingDb);
        else if (! std::isfinite (tp)) detail = "Mesure du True Peak…"_t;
        else if (dsd) detail = "TP " + num (tp) + " dBTP" + " · DSD"_t;
        else detail = "TP " + num (tp) + " dBTP" + juce::String::fromUTF8 ("  \xe2\x86\x92  ") + (att > 0.0 ? num (-att) + " dB" : juce::String ("0 dB"));
        drawRow (TruePeak, st.autoTruePeak && att > 0.0, detail);
    }
    drawRow (Crossfeed, s.crossfeed.load(), "Casque : scène proche des enceintes"_t);
    if (rowShown (HeadphoneEq)) drawRow (HeadphoneEq, s.eqActive(), s.hasHeadphone() ? s.headphone().displayName() + (s.eqBypass.load() ? "  ·  contourné"_t : juce::String()) : juce::String ("Choisissez un profil dans la liste"_t));
    {
        int moved = 0;
        for (auto& b : s.parametricBands()) if (b.gain != 0.0) ++moved;
        if (rowShown (ParametricEq)) drawRow (ParametricEq, s.peqActive(), moved > 0 ? juce::String (moved) + " bande(s) réglée(s) sur "_t + juce::String (s.parametricBands().count)
                                                                         : juce::String (s.parametricBands().count) + " bandes à plat (0 dB)"_t);
    }
    if (rowShown (Polarity)) drawRow (Polarity, s.invertPhase.load(), "Inversion de polarité absolue (Ø)"_t);
    if (rowShown (Air))
    {
        const auto& a = ctx.stageAir();
        const auto& ap = a.current();
        const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
        drawRow (Air, a.enabled.load(), a.enabled.load() ? tr (juce::String (ap.name)) + dot + juce::String (juce::roundToInt (a.intensity.load() * 100.0)) + " %" + dot + "Side seul, Mid intact"_t
                                                          : juce::String ("Ouvre la scène sur le Side, le centre ne bouge pas"_t));
    }
    {
        const auto& e = ctx.e9ds();
        const juce::String khz = juce::String (e.focusHz.load() / 1000.0, 1).replaceCharacter ('.', ',');
        const double dose = ctx.engine().getComfortDoseDb();
        const auto num = [] (double v) { return juce::String (v, 1).replaceCharacter ('.', ','); };
        const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
        drawRow (E9ds, e.enabled.load() || dose > 0.0,
                 e.enabled.load() ? "Manuel"_t + dot + (e.mode.load() == E9dsState::DynamicHf ? juce::String ("Dynamic HF ") : juce::String ("Split-Band ")) + khz + " kHz" + dot + "max -" + num (e.amountDb.load()) + " dB"
                 : dose > 0.0     ? "Auto (Smart)"_t + dot + "Dynamic HF 8 kHz" + dot + "max -" + num (dose) + " dB"
                                  : juce::String ("De-esser transparent, sibilances et aigus durs"_t));
        // Smart Ear Comfort: the profile of the track being played and what it gets
        const auto st = ctx.engine().getSettings();
        const auto& q = ctx.engine().getQueue();
        const int ci = ctx.engine().getCurrentIndex();
        const auto r = ci >= 0 && ci < (int) q.size() ? comfort::classify (q[(size_t) ci].dr, q[(size_t) ci].hfShareDb) : comfort::Result();
        const auto arrow = juce::String::fromUTF8 (" \xe2\x86\x92 ");
        const juce::String shortName = r.profile == comfort::Profile::Bright ? "Brillant"_t : r.profile == comfort::Profile::Dynamic ? "Dynamique"_t
                                     : r.profile == comfort::Profile::Undetermined ? "Indéterminé"_t : "Équilibré"_t;
        juce::String detail;
        if (! st.smartComfort) detail = "Désactivé"_t;
        else if (ci < 0) detail = "Adapte E9DS au profil de chaque morceau"_t;
        else if (r.profile == comfort::Profile::Unknown) detail = "Profil en cours de mesure"_t;
        else if (ctx.engine().getCurrentPlan().source.isDsd()) detail = shortName + " (" + comfort::measures (q[(size_t) ci].dr, q[(size_t) ci].hfShareDb) + ")" + arrow + "DSD : affichage"_t;
        else if (e.enabled.load()) detail = shortName + arrow + "E9DS manuel prioritaire"_t;
        else detail = shortName + " (" + comfort::measures (q[(size_t) ci].dr, q[(size_t) ci].hfShareDb) + ")" + arrow + (dose > 0.0 ? "E9DS -" + num (dose) + " dB" : juce::String ("bit-perfect"));
        drawRow (Smart, st.smartComfort && dose > 0.0 && ! e.enabled.load(), detail);
    }
    if (rowShown (Fir))
    {
        const auto& cv = ctx.convolution();
        const auto stt = cv.status();
        const int sel = selectedFir();
        const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
        juce::String detail = "Correction de pièce, filtres .wav / .zip / .cfg"_t;
        if (cv.isEnabled() && sel >= 0)
        {
            const auto khz = [] (double r) { return juce::String (r / 1000.0, r == std::floor (r / 1000.0) * 1000.0 ? 0 : 1).replaceCharacter ('.', ',') + " kHz"; };
            detail = firEntries[(size_t) sel].name + dot
                     + (stt.active ? (stt.resampled ? "rééch. "_t + khz (stt.sourceRate) + juce::String::fromUTF8 (" \xe2\x86\x92 ") + khz (stt.rate) : "natif "_t + khz (stt.rate))
                        : stt.pending ? juce::String ("préparation…"_t) : stt.error.isNotEmpty() ? stt.error : juce::String ("en attente de lecture"_t));
        }
        drawRow (Fir, cv.isEnabled() && stt.active, detail);
    }

    monitorSegs.clear();
    {
        auto seg = juce::Rectangle<int> (left.getX(), rowBounds (numRows).getY() + rowH + 8, left.getWidth(), 32);
        const juce::String names[] = { "Stéréo"_t, "Mono", "Mid", "Side" };
        const int cur = (int) s.monitor.load();
        const int w = seg.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
        {
            auto r = seg.removeFromLeft (w).reduced (2, 0);
            const bool on = i == cur;
            g.setColour (on ? t.accent() : style::neutral().withAlpha (r.contains (mouse) ? 0.12f : 0.06f));
            g.fillRoundedRectangle (r.toFloat(), 9.0f);
            g.setColour (on ? t.colour ("--nx-on-accent", juce::Colours::black) : t.textCol());
            g.setFont (style::font (13.0f, true));
            g.drawText (names[i], r, juce::Justification::centred);
            monitorSegs.push_back ({ r, i });
        }
    }

    // right: title of the view
    g.setColour (t.textDim());
    g.setFont (style::font (12.0f, true));
    g.drawText (view == View::Headphone ? "PROFILS CASQUE"_t : view == View::E9ds ? "E9DS · DE-ESSER / ADOUCISSEUR D'AIGUS"_t : view == View::Air ? "STAGE AIR · OUVERTURE DE SCÈNE (SIDE SEUL)"_t
                : view == View::Fir ? "CONVOLUTION FIR · 64 BITS"_t : "ÉGALISEUR PARAMÉTRIQUE · "_t + juce::String (ctx.studioTools().parametricBands().count) + " BANDES"_t,
                right.withHeight (20), juce::Justification::centredLeft);
    if (view == View::Headphone) paintHeadphoneInfo (g);
    if (view == View::Fir) paintFir (g);
    if (view == View::E9ds)
    {
        const auto& e = ctx.e9ds();
        auto label = [&] (juce::Component& under, const juce::String& text)
        {
            g.setColour (t.textCol());
            g.setFont (style::font (13.5f, true));
            g.drawText (text, under.getBounds().translated (0, -30).withHeight (24), juce::Justification::bottomLeft);
        };
        label (e9Focus, "Fréquence (Focus)"_t);
        label (e9Amount, "Quantité (Amount) : atténuation maximale"_t);
        // markers under the focus slider: sibilance 6.5 kHz, harshness / brilliance 8-10 kHz
        const auto track = e9Focus.getBounds().withTrimmedRight (86).reduced (10, 0);
        auto xOf = [&] (double hz) { return (float) track.getX() + (float) ((hz - E9dsState::minFocus) / (E9dsState::maxFocus - E9dsState::minFocus)) * (float) track.getWidth(); };
        const float y = (float) e9Focus.getBottom() + 2.0f;
        g.setColour (t.accent().withAlpha (0.25f));
        g.fillRoundedRectangle (xOf (8000.0), y, xOf (10000.0) - xOf (8000.0), 5.0f, 2.5f);
        g.setColour (t.accent());
        g.fillRect (xOf (6500.0) - 1.0f, y - 2.0f, 2.0f, 9.0f);
        g.setColour (t.textDim());
        g.setFont (style::font (11.0f));
        g.drawText ("6,5 kHz sibilances"_t, juce::Rectangle<float> (xOf (6500.0) - 80.0f, y + 6.0f, 160.0f, 14.0f), juce::Justification::centred);
        g.drawText ("8-10 kHz brillance"_t, juce::Rectangle<float> (xOf (9000.0) - 80.0f, y + 6.0f, 160.0f, 14.0f), juce::Justification::centred);
        // gain reduction meter (0 ... -6 dB)
        const double gr = e.enabled.load() ? e.reductionDb.load() : 0.0;
        g.setColour (t.textCol());
        g.setFont (style::font (13.5f, true));
        g.drawText ("Réduction : "_t + juce::String (gr >= 0.05 ? -gr : 0.0, 1).replaceCharacter ('.', ',') + " dB", e9Meter.translated (0, -30).withHeight (24), juce::Justification::bottomLeft);
        auto bar = e9Meter.toFloat();
        g.setColour (style::neutral().withAlpha (0.08f));
        g.fillRoundedRectangle (bar, 6.0f);
        g.setColour (t.accent());
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, gr / E9dsState::maxAmountDb)), 6.0f);
        // who is in charge of E9DS right now (manual wins over Smart Ear Comfort), and what it costs in bit-perfect terms
        const double dose = ctx.engine().getComfortDoseDb();
        const bool smartOn = ctx.engine().getSettings().smartComfort;
        const juce::String who = e.enabled.load() ? "Mode manuel : vos réglages ci-dessus s'appliquent à tous les morceaux (Smart Ear Comfort reste en retrait)."_t
                               : dose > 0.0 ? "Mode auto : Smart Ear Comfort pilote E9DS sur ce morceau (Dynamic HF 8 kHz, au plus -"_t + juce::String (dose, 1).replaceCharacter ('.', ',') + " dB). L'interrupteur à droite de E9DS reprend la main."_t
                               : smartOn ? "Smart Ear Comfort est actif : ce morceau n'en a pas besoin, E9DS reste à l'écart (bit-perfect)."_t
                                         : juce::String ("E9DS est désactivé. Activez-le pour régler à la main, ou activez Smart Ear Comfort pour un dosage automatique par morceau."_t);
        g.setColour (t.textCol());
        g.setFont (style::font (12.5f, true));
        g.drawFittedText (who, e9Meter.translated (0, 26).withHeight (44), juce::Justification::topLeft, 3);
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawFittedText ("Bit-perfect : E9DS actif traite le son en 64 bits (le chemin du signal l'indique) ; au repos la sortie est identique à l'entrée. Une source DSD (natif ou DoP) n'est jamais traitée par Smart Ear Comfort : son profil est seulement affiché."_t,
                          e9Meter.translated (0, 76).withHeight (60), juce::Justification::topLeft, 4);
    }
    if (view == View::Air)
    {
        const auto& a = ctx.stageAir();
        const auto& ap = a.current();
        const double k = a.enabled.load() ? a.intensity.load() : 0.0;
        const auto num = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ','); };
        const auto khz = [] (double hz) { return juce::String (hz / 1000.0, 1).replaceCharacter ('.', ',') + " kHz"; };
        g.setColour (t.textCol());
        g.setFont (style::font (13.5f, true));
        g.drawText ("Intensité (0 à 100 %)"_t, airAmount.getBounds().translated (0, -30).withHeight (24), juce::Justification::bottomLeft);
        auto info = airAmount.getBounds().translated (0, 52).withHeight (190);
        g.setFont (style::font (12.5f, true));
        g.drawFittedText ("Canal Side : "_t + num (ap.airDb * k) + " dB vers " + khz (ap.airHz)
                              + (ap.bodyDb > 0.0 ? ", " + num (ap.bodyDb * k) + " dB au-dessus de 1 kHz" : juce::String())
                              + ". Sous 200 Hz : neutre. Canal Mid : intact. Marge : "_t + num (ap.trimDb * k) + " dB.",
                          info.removeFromTop (54), juce::Justification::topLeft, 3);
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawFittedText ("Mid / Side sans perte, 64 bits, filtres à phase minimale : ni retard, ni déphasage, ni réverbe ajoutée. Actif, Stage Air sort du bit-perfect ; une source DSD native ou DoP n'est jamais convertie pour lui et reste intacte."_t,
                          info.removeFromTop (70), juce::Justification::topLeft, 4);
    }
    if (view == View::Parametric)
        g.drawText ("Poignées : glisser = fréquence / gain, molette = Q"_t, right.withHeight (20), juce::Justification::centredRight);
}

//==============================================================================
// Convolution FIR view
//==============================================================================
void AuraDspPanel::refreshFirs()
{
    firEntries = ctx.firLibrary().list();
    firList.updateContent();
    const int sel = selectedFir();
    firRename.setEnabled (sel >= 0);
    firDelete.setEnabled (sel >= 0);
    // the 4-channel order only means something for a 4-channel .wav without .cfg
    firOrder.setVisible (view == View::Fir && sel >= 0 && firEntries[(size_t) sel].fourChannelWav);
    firOrder.setToggleState (sel >= 0 && firEntries[(size_t) sel].byOutputOrder, juce::dontSendNotification);
    firList.repaint();
    repaint();
}

int AuraDspPanel::selectedFir() const
{
    const auto id = ctx.convolution().filterId();
    for (int i = 0; i < firCount(); ++i) if (firEntries[(size_t) i].id == id) return i;
    return -1;
}

void AuraDspPanel::firChanged (bool on, const juce::String& id)
{
    ctx.setConvolution (on && id.isNotEmpty(), id, firTrim.getValue());
    syncControls();
    refreshFirs();
}

void AuraDspPanel::chooseFir (int i)
{
    if (i < 0 || i >= firCount()) return;
    // a click on a filter: that one, switched on
    firChanged (true, firEntries[(size_t) i].id);
}

bool AuraDspPanel::importFilter (const juce::File& file, juce::String& error)
{
    FirLibrary::Entry e;
    if (! ctx.firLibrary().import (file, e, error)) return false;
    refreshFirs();
    for (int i = 0; i < firCount(); ++i) if (firEntries[(size_t) i].id == e.id) chooseFir (i);
    return true;
}

bool AuraDspPanel::renameFir (int i, const juce::String& name)
{
    if (i < 0 || i >= firCount() || ! ctx.firLibrary().rename (firEntries[(size_t) i].id, name)) return false;
    refreshFirs();
    return true;
}

bool AuraDspPanel::deleteFir (int i)
{
    if (i < 0 || i >= firCount()) return false;
    const auto id = firEntries[(size_t) i].id;
    if (id == ctx.convolution().filterId()) ctx.setConvolution (false, {}, firTrim.getValue());     // the one playing: off first
    const bool ok = ctx.firLibrary().remove (id);
    refreshFirs();
    syncControls();
    return ok;
}

juce::String AuraDspPanel::firDetail (int i) const
{
    if (i < 0 || i >= firCount()) return {};
    const auto& e = firEntries[(size_t) i];
    if (e.missing) return "Fichier manquant : réimportez-le"_t;
    juce::StringArray rates;
    for (double r : e.rates) rates.add (juce::String (r / 1000.0, r == std::floor (r / 1000.0) * 1000.0 ? 0 : 1).replaceCharacter ('.', ','));
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    return e.topology + dot + juce::String (e.taps) + " taps" + dot + rates.joinIntoString (" / ") + " kHz";
}

void AuraDspPanel::paintFirRow (int row, juce::Graphics& g, int w, int h)
{
    if (row < 0 || row >= firCount()) return;
    const auto& t = ctx.theme();
    const auto& e = firEntries[(size_t) row];
    const bool on = row == selectedFir();
    auto area = juce::Rectangle<float> (0.0f, 1.0f, (float) w, (float) h - 2.0f);
    if (on || firList.getRowContainingPosition (firList.getMouseXYRelative().x, firList.getMouseXYRelative().y) == row)
    {
        g.setColour (on ? t.accent().withAlpha (0.14f) : style::neutral().withAlpha (0.06f));
        g.fillRoundedRectangle (area, 8.0f);
    }
    auto inner = area.reduced (10.0f, 2.0f);
    if (on)
    {
        g.setColour (ctx.convolution().isEnabled() ? t.accent() : t.textDim());
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ inner.getRight() - 6.0f, inner.getCentreY() }));
        inner.removeFromRight (18.0f);
    }
    g.setColour (t.textCol());
    g.setFont (style::font (13.5f, true));
    g.drawText (e.name, inner.removeFromLeft (inner.getWidth() * 0.45f), juce::Justification::centredLeft, true);
    g.setColour (e.missing ? t.accent2() : t.textDim());
    g.setFont (style::font (11.5f));
    g.drawText (firDetail (row), inner, juce::Justification::centredRight, true);
}

void AuraDspPanel::paintFir (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    const auto& cv = ctx.convolution();
    const auto st = cv.status();
    const int sel = selectedFir();
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    const auto num = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1).replaceCharacter ('.', ',') + " dB"; };
    const auto khz = [] (double r) { return juce::String (r / 1000.0, r == std::floor (r / 1000.0) * 1000.0 ? 0 : 1).replaceCharacter ('.', ',') + " kHz"; };

    if (firEntries.empty())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (13.0f));
        g.drawFittedText ("Aucun filtre. « Importer un filtre… » : une réponse impulsionnelle .wav exportée de REW, Acourate, Audiolense ou rePhase, un paquet .zip (un .wav par fréquence) ou une configuration .cfg."_t,
                          firList.getBounds().reduced (8), juce::Justification::centredLeft, 4);
    }

    // the information box: the filter, what runs for the track being played, the preamp
    g.setColour (style::neutral().withAlpha (0.04f));
    g.fillRoundedRectangle (firInfo.toFloat(), 10.0f);
    auto r = firInfo.reduced (12, 8);
    const auto l1 = r.removeFromTop (20), l2 = r.removeFromTop (18), l3 = r.removeFromTop (18);
    g.setColour (t.textCol());
    g.setFont (style::font (14.0f, true));
    g.drawText (sel >= 0 ? firEntries[(size_t) sel].name + dot + firEntries[(size_t) sel].topology : juce::String ("Aucun filtre choisi"_t), l1, juce::Justification::centredLeft, true);
    juce::String now;
    if (sel < 0) now = "Choisissez un filtre dans la liste"_t;
    else if (! cv.isEnabled()) now = "Convolution désactivée : sortie bit-perfect"_t;
    else if (st.active)
        now = juce::String (st.taps) + " taps (" + juce::String (juce::roundToInt (1000.0 * st.taps / st.rate)) + " ms)" + dot
              + (st.resampled ? "rééchantillonné de "_t + khz (st.sourceRate) + " vers "_t + khz (st.rate) : "natif à "_t + khz (st.rate))
              + dot + "latence 3 ms"_t;
    else if (st.pending) now = "Préparation du filtre pour "_t + khz (st.rate) + "…";
    else if (st.error.isNotEmpty()) now = st.error;
    else now = "Prêt : appliqué dès la lecture"_t;
    g.setColour (st.error.isNotEmpty() && cv.isEnabled() ? t.accent2() : t.textCol());
    g.setFont (style::font (12.0f));
    g.drawText (now, l2, juce::Justification::centredLeft, true);
    g.setColour (t.textDim());
    const auto curve = cv.curve();
    g.drawText ("Préampli appliqué "_t + num (ctx.studioTools().eqPreampDb.load())
                    + (curve.freqs.empty() ? juce::String() : dot + "crête du filtre "_t + num (curve.peakDb)) + dot + "réglage fin :"_t,
                l3.withTrimmedRight (firTrim.getWidth() + 8), juce::Justification::centredLeft, true);

    // the filter's response, L and R (or each output), in the style of the EQ graph
    auto c = firCurve.toFloat();
    if (c.getHeight() < 60.0f) return;
    g.setColour (style::neutral().withAlpha (0.03f));
    g.fillRoundedRectangle (c, 10.0f);
    c = c.reduced (34.0f, 12.0f).withTrimmedBottom (14.0f);
    std::vector<double> freqs;
    const auto curves = cv.curves (&freqs);
    // framed on the filter: its peak always inside (a +30 dB bass lift is no longer flattened at the top edge),
    // at most 60 dB tall so the useful part keeps its detail
    double lo = -12.0, hi = 12.0;
    for (auto& cc : curves) for (double v : cc) { lo = std::min (lo, v); hi = std::max (hi, v); }
    hi = std::ceil (hi / 6.0) * 6.0;
    lo = std::max (hi - 60.0, std::floor (lo / 6.0) * 6.0);
    const double step = hi - lo > 48.0 ? 12.0 : 6.0;
    const double fLo = 10.0, fHi = freqs.empty() ? 24000.0 : freqs.back();
    auto x = [&] (double f) { return c.getX() + (float) (std::log (f / fLo) / std::log (fHi / fLo)) * c.getWidth(); };
    auto y = [&] (double db) { return c.getBottom() - (float) ((juce::jlimit (lo, hi, db) - lo) / (hi - lo)) * c.getHeight(); };
    g.setFont (style::font (10.5f));
    for (double d = std::ceil (lo / step) * step; d <= hi + 1e-9; d += step)
    {
        g.setColour (style::neutral().withAlpha (d == 0.0 ? 0.22f : 0.08f));
        g.drawHorizontalLine ((int) y (d), c.getX(), c.getRight());
        g.setColour (t.textDim());
        g.drawText ((d > 0 ? "+" : "") + juce::String ((int) d), juce::Rectangle<float> (c.getX() - 32.0f, y (d) - 7.0f, 28.0f, 14.0f), juce::Justification::centredRight);
    }
    for (const double f : { 20.0, 100.0, 1000.0, 10000.0 })
    {
        if (f > fHi) continue;
        g.setColour (style::neutral().withAlpha (0.08f));
        g.drawVerticalLine ((int) x (f), c.getY(), c.getBottom());
        g.setColour (t.textDim());
        g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x (f) - 20.0f, c.getBottom() + 2.0f, 40.0f, 12.0f), juce::Justification::centred);
    }
    if (curves.empty() || freqs.size() != curves[0].size())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawText (sel >= 0 && cv.isEnabled() ? "Calcul de la réponse…"_t : "Réponse en fréquence du filtre (L / R)"_t, c, juce::Justification::centred);
        return;
    }
    const juce::Colour cols[] = { t.accent(), t.accent2(), t.textDim(), t.textCol() };
    for (size_t o = 0; o < curves.size(); ++o)
    {
        juce::Path p;
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const auto pt = juce::Point<float> (x (freqs[i]), y (curves[o][i]));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (cols[o % 4].withAlpha (o == 0 ? 1.0f : 0.85f));
        g.strokePath (p, juce::PathStrokeType (o == 0 ? 2.2f : 1.6f));
    }
    g.setFont (style::font (11.5f, true));
    for (size_t o = 0; o < std::min<size_t> (curves.size(), 4); ++o)
    {
        g.setColour (cols[o]);
        g.drawText (curves.size() == 2 ? juce::String (o == 0 ? "L" : "R") : "Sortie "_t + juce::String ((int) o + 1),
                    juce::Rectangle<float> (c.getRight() - 70.0f, c.getY() + 4.0f + 16.0f * (float) o, 66.0f, 14.0f), juce::Justification::centredRight);
    }
}

} // namespace nx
