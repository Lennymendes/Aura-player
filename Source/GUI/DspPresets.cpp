// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "DspPresets.h"
#include "AppContext.h"
#include "../Core/Text.h"
#include <algorithm>

namespace nx
{

namespace
{
    juce::String text (const juce::var& v, int maxLength) { return v.toString().substring (0, maxLength); }

    juce::var band (const juce::var& b)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", text (b.getProperty ("type", "peak"), 16));
        o->setProperty ("freq", juce::jlimit (1.0, 40000.0, (double) b.getProperty ("freq", 1000.0)));
        o->setProperty ("gain", juce::jlimit (-30.0, 30.0, (double) b.getProperty ("gain", 0.0)));
        o->setProperty ("q", juce::jlimit (0.01, 50.0, (double) b.getProperty ("q", 0.707)));
        if (b.hasProperty ("slope")) o->setProperty ("slope", juce::jlimit (6, 36, (int) b.getProperty ("slope", 12)));
        return juce::var (o);
    }

    juce::var bands (const juce::var& list, int maxCount)
    {
        juce::Array<juce::var> out;
        if (auto* a = list.getArray())
            for (auto& b : *a)
                if (b.isObject() && out.size() < maxCount) out.add (band (b));
        return out;
    }
}

juce::var DspPresets::sanitize (const juce::var& s)
{
    auto object = [] (std::initializer_list<std::pair<const char*, juce::var>> props)
    {
        auto* o = new juce::DynamicObject();
        for (auto& [k, v] : props) o->setProperty (k, v);
        return juce::var (o);
    };
    const auto en = s.getProperty ("engine", {}), li = s.getProperty ("listening", {}), hp = s.getProperty ("headphoneEq", {}),
               pq = s.getProperty ("parametricEq", {}), air = s.getProperty ("stageAir", {}), e9 = s.getProperty ("e9ds", {}),
               cv = s.getProperty ("convolution", {});
    auto headphone = object ({ { "preset", text (hp.getProperty ("preset", ""), 64) }, { "bypass", (bool) hp.getProperty ("bypass", false) },
                               { "autoHeadroom", (bool) hp.getProperty ("autoHeadroom", true) } });
    if (const auto o = hp.getProperty ("opra", {}); o.isObject())
        headphone.getDynamicObject()->setProperty ("opra", object ({ { "id", text (o.getProperty ("id", ""), 200) }, { "name", text (o.getProperty ("name", ""), 200) },
                                                                     { "maker", text (o.getProperty ("maker", ""), 200) }, { "author", text (o.getProperty ("author", ""), 200) },
                                                                     { "details", text (o.getProperty ("details", ""), 400) },
                                                                     { "preamp", juce::jlimit (-30.0, 6.0, (double) o.getProperty ("preamp", 0.0)) },
                                                                     { "bands", bands (o.getProperty ("bands", {}), 24) } }));
    return object ({
        { "version", 1 },
        { "engine", object ({ { "autoTruePeak", (bool) en.getProperty ("autoTruePeak", false) },
                              { "truePeakCeilingDb", (double) en.getProperty ("truePeakCeilingDb", -1.0) > -0.75 ? -0.5 : -1.0 },
                              { "smartComfort", (bool) en.getProperty ("smartComfort", false) } }) },
        { "listening", object ({ { "monitor", juce::jlimit (0, 3, (int) li.getProperty ("monitor", 0)) }, { "crossfeed", (bool) li.getProperty ("crossfeed", false) },
                                 { "invertPhase", (bool) li.getProperty ("invertPhase", false) } }) },
        { "headphoneEq", headphone },
        { "parametricEq", object ({ { "enabled", (bool) pq.getProperty ("enabled", false) }, { "bands", bands (pq.getProperty ("bands", {}), 20) } }) },
        { "stageAir", object ({ { "enabled", (bool) air.getProperty ("enabled", false) }, { "preset", juce::jlimit (0, 8, (int) air.getProperty ("preset", 1)) },
                                { "intensity", juce::jlimit (0.0, 1.0, (double) air.getProperty ("intensity", 1.0)) } }) },
        { "e9ds", object ({ { "enabled", (bool) e9.getProperty ("enabled", false) }, { "focus", juce::jlimit (1000.0, 20000.0, (double) e9.getProperty ("focus", 6500.0)) },
                            { "amount", juce::jlimit (0.0, 24.0, (double) e9.getProperty ("amount", 6.0)) }, { "mode", juce::jlimit (0, 4, (int) e9.getProperty ("mode", 0)) } }) },
        { "convolution", object ({ { "enabled", (bool) cv.getProperty ("enabled", false) }, { "filter", text (cv.getProperty ("filter", ""), 128) },
                                   { "trimDb", juce::jlimit (-12.0, 6.0, (double) cv.getProperty ("trimDb", 0.0)) } }) },
    });
}

juce::var DspPresets::allStagesOff (const juce::var& state)
{
    // every switch off, every setting kept (the headphone profile, the bands, the filter come back when switched on)
    auto off = juce::JSON::parse (juce::JSON::toString (state, true));
    auto set = [&off] (const char* stage, const char* key, const juce::var& v)
    {
        if (auto* o = off.getProperty (stage, {}).getDynamicObject()) o->setProperty (key, v);
    };
    set ("engine", "autoTruePeak", false);
    set ("engine", "smartComfort", false);
    set ("listening", "monitor", 0);
    set ("listening", "crossfeed", false);
    set ("listening", "invertPhase", false);
    set ("headphoneEq", "bypass", true);
    set ("parametricEq", "enabled", false);
    set ("stageAir", "enabled", false);
    set ("e9ds", "enabled", false);
    set ("convolution", "enabled", false);
    return off;
}

//==============================================================================
std::vector<DspPresets::Item> DspPresets::list() const
{
    std::vector<Item> out { { bitPerfectId, nameOf (bitPerfectId), true }, { safeEarId, nameOf (safeEarId), true }, { readyCansId, nameOf (readyCansId), true } };
    std::vector<Item> user;
    if (auto* a = userList().getArray())
        for (auto& p : *a) user.push_back ({ p.getProperty ("id", {}).toString(), p.getProperty ("name", {}).toString(), false });
    std::sort (user.begin(), user.end(), [] (const Item& a, const Item& b) { return a.name.compareNatural (b.name) < 0; });
    out.insert (out.end(), user.begin(), user.end());
    return out;
}

bool DspPresets::exists (const juce::String& id) const
{
    for (auto& i : list()) if (i.id == id) return true;
    return false;
}

juce::String DspPresets::nameOf (const juce::String& id) const
{
    if (id == bitPerfectId) return "Bit-Perfect (tout désactivé)"_t;
    if (id == safeEarId) return "ZEYN Safe EarMaster";
    if (id == readyCansId) return "ZEYN Casque prêt à l'emploi"_t;
    if (auto* a = userList().getArray())
        for (auto& p : *a) if (p.getProperty ("id", {}).toString() == id) return p.getProperty ("name", {}).toString();
    return {};
}

juce::var DspPresets::stateOf (const juce::String& id) const
{
    if (id == bitPerfectId || id == safeEarId || id == readyCansId)
    {
        auto s = allStagesOff (ctx.captureDspState());
        if (id != bitPerfectId)
        {
            // Smart Ear Comfort doses E9DS by itself on bright, squashed masters; Auto-Headroom guards the peaks
            if (auto* e = s.getProperty ("engine", {}).getDynamicObject())
            {
                e->setProperty ("smartComfort", true);
                e->setProperty ("autoTruePeak", true);
                e->setProperty ("truePeakCeilingDb", -1.0);
            }
        }
        if (id == readyCansId)
            if (auto* h = s.getProperty ("headphoneEq", {}).getDynamicObject())
            {
                h->setProperty ("preset", "momentum-m2");
                h->setProperty ("bypass", false);
                h->removeProperty ("opra");
            }
        return s;
    }
    if (auto* a = userList().getArray())
        for (auto& p : *a) if (p.getProperty ("id", {}).toString() == id) return p.getProperty ("state", {});
    return {};
}

juce::String DspPresets::load (const juce::String& id)
{
    if (! exists (id)) return "Préréglage introuvable"_t;
    // Aura Free: the built-in Bit-Perfect (everything off in one click); the other presets are Premium
    if (id != bitPerfectId && ! ctx.isPremium()) { ctx.showUpsell (UpsellReason::DspPremium); return "Préréglage réservé à Aura Premium"_t; }
    const auto message = id == bitPerfectId ? ctx.applyBitPerfect() : ctx.applyDspState (stateOf (id));
    setActive (id);
    return message;
}

juce::String DspPresets::activeId() const { return ctx.settings().get ("dspChainActive", {}).getProperty ("id", {}).toString(); }

bool DspPresets::isModified() const
{
    const auto a = ctx.settings().get ("dspChainActive", {});
    if (! a.isObject() || ! exists (a.getProperty ("id", {}).toString())) return false;
    return juce::JSON::toString (ctx.captureDspState(), true) != juce::JSON::toString (a.getProperty ("reference", {}), true);
}

void DspPresets::setActive (const juce::String& id)
{
    // the state as the chain holds it right now (values rounded by each stage): what "modified" compares against
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("reference", ctx.captureDspState());
    ctx.settings().set ("dspChainActive", id.isEmpty() ? juce::var() : juce::var (o));
}

//==============================================================================
juce::var DspPresets::userList() const
{
    const auto v = ctx.settings().get ("dspChainPresets", {});
    return v.isArray() ? v : juce::var (juce::Array<juce::var>());
}

void DspPresets::storeUserList (const juce::Array<juce::var>& list) { ctx.settings().set ("dspChainPresets", list); }

juce::String DspPresets::uniqueName (const juce::String& wanted, const juce::String& except) const
{
    const auto base = wanted.trim().substring (0, 80);
    auto taken = [&] (const juce::String& n)
    {
        for (auto& i : list()) if (i.id != except && i.name.equalsIgnoreCase (n)) return true;
        return false;
    };
    auto name = base;
    for (int k = 2; taken (name); ++k) name = base + " (" + juce::String (k) + ")";
    return name;
}

bool DspPresets::save()
{
    if (! ctx.isPremium()) { ctx.showUpsell (UpsellReason::DspPremium); return false; }
    const auto id = activeId();
    juce::Array<juce::var> l;
    bool found = false;
    if (auto* a = userList().getArray())
        for (auto p : *a)
        {
            if (p.getProperty ("id", {}).toString() == id)
            {
                if (auto* o = p.getDynamicObject()) o->setProperty ("state", ctx.captureDspState());
                found = true;
            }
            l.add (p);
        }
    if (! found) return false;
    storeUserList (l);
    setActive (id);
    return true;
}

juce::String DspPresets::saveAs (const juce::String& name)
{
    if (name.trim().isEmpty()) return {};
    if (! ctx.isPremium()) { ctx.showUpsell (UpsellReason::DspPremium); return {}; }
    const auto id = "user." + juce::Uuid().toDashedString();
    auto* o = new juce::DynamicObject();
    o->setProperty ("id", id);
    o->setProperty ("name", uniqueName (name));
    o->setProperty ("state", ctx.captureDspState());
    juce::Array<juce::var> l;
    if (auto* a = userList().getArray()) l = *a;
    l.add (juce::var (o));
    storeUserList (l);
    setActive (id);
    return id;
}

bool DspPresets::rename (const juce::String& id, const juce::String& name)
{
    if (name.trim().isEmpty()) return false;
    juce::Array<juce::var> l;
    bool found = false;
    if (auto* a = userList().getArray())
        for (auto p : *a)
        {
            if (p.getProperty ("id", {}).toString() == id)
            {
                if (auto* o = p.getDynamicObject()) o->setProperty ("name", uniqueName (name, id));
                found = true;
            }
            l.add (p);
        }
    if (found) storeUserList (l);
    return found;
}

juce::String DspPresets::duplicate (const juce::String& id)
{
    if (! exists (id)) return {};
    if (! ctx.isPremium()) { ctx.showUpsell (UpsellReason::DspPremium); return {}; }
    // a copy keeps the preset's own chain, not what is playing now
    const auto state = juce::JSON::parse (juce::JSON::toString (stateOf (id), true));
    auto* o = new juce::DynamicObject();
    const auto newId = "user." + juce::Uuid().toDashedString();
    o->setProperty ("id", newId);
    o->setProperty ("name", uniqueName (nameOf (id) + " " + "(copie)"_t));
    o->setProperty ("state", state);
    juce::Array<juce::var> l;
    if (auto* a = userList().getArray()) l = *a;
    l.add (juce::var (o));
    storeUserList (l);
    return newId;
}

bool DspPresets::remove (const juce::String& id)
{
    juce::Array<juce::var> l;
    bool found = false;
    if (auto* a = userList().getArray())
        for (auto& p : *a)
        {
            if (p.getProperty ("id", {}).toString() == id) { found = true; continue; }
            l.add (p);
        }
    if (! found) return false;          // the built-in ones cannot be deleted
    storeUserList (l);
    juce::Array<juce::var> kept;                                    // the outputs it was linked to: no link any more
    if (auto* a = ctx.settings().get ("dspDeviceLinks", {}).getArray())
        for (auto& k : *a) if (k.getProperty ("preset", {}).toString() != id) kept.add (k);
    ctx.settings().set ("dspDeviceLinks", kept);
    if (activeId() == id) setActive ({});
    return true;
}

//==============================================================================
juce::String DspPresets::normaliseDeviceName (const juce::String& name)
{
    // Windows numbers a DAC it sees on another USB port: "2- FiiO KA17", "Haut-parleurs (2- FiiO KA17)", "FiiO KA17 (2)"
    auto n = name.trim().toLowerCase();
    auto dropNumberDash = [] (juce::String s, int at)
    {
        int i = at;
        while (i < s.length() && juce::CharacterFunctions::isDigit (s[i])) ++i;
        if (i > at && s.substring (i).startsWith ("- ")) return s.substring (0, at) + s.substring (i + 2);
        return s;
    };
    n = dropNumberDash (n, 0);
    for (int p = n.indexOfChar ('('); p >= 0; p = n.indexOfChar (p + 1, '('))
        n = dropNumberDash (n, p + 1);
    if (n.endsWithChar (')'))
    {
        const int open = n.lastIndexOfChar ('(');
        const auto inner = n.substring (open + 1, n.length() - 1);
        if (open > 0 && inner.isNotEmpty() && inner.containsOnly ("0123456789")) n = n.substring (0, open).trimEnd();
    }
    return n;
}

int DspPresets::findLink (const juce::Array<juce::var>& list, const juce::String& device, const juce::String& stableId) const
{
    if (stableId.isNotEmpty())
        for (int i = 0; i < list.size(); ++i)
            if (list[i].getProperty ("stableId", {}).toString() == stableId) return i;
    const auto n = normaliseDeviceName (device);
    for (int i = 0; i < list.size(); ++i)
        if (normaliseDeviceName (list[i].getProperty ("device", {}).toString()) == n) return i;
    return -1;
}

std::vector<DspPresets::Link> DspPresets::links() const
{
    std::vector<Link> out;
    if (auto* a = ctx.settings().get ("dspDeviceLinks", {}).getArray())
        for (auto& l : *a)
            out.push_back ({ l.getProperty ("device", {}).toString(), l.getProperty ("stableId", {}).toString(), l.getProperty ("preset", {}).toString() });
    return out;
}

juce::String DspPresets::linkedPreset (const juce::String& device, const juce::String& stableId) const
{
    juce::Array<juce::var> list;
    if (auto* a = ctx.settings().get ("dspDeviceLinks", {}).getArray()) list = *a;
    const int i = findLink (list, device, stableId);
    return i >= 0 ? list[i].getProperty ("preset", {}).toString() : juce::String();
}

void DspPresets::link (const juce::String& device, const juce::String& stableId, const juce::String& presetId)
{
    juce::Array<juce::var> list;
    if (auto* a = ctx.settings().get ("dspDeviceLinks", {}).getArray()) list = *a;
    if (const int i = findLink (list, device, stableId); i >= 0) list.remove (i);
    auto* o = new juce::DynamicObject();
    o->setProperty ("device", device);
    o->setProperty ("stableId", stableId);
    o->setProperty ("preset", presetId);
    list.add (juce::var (o));
    ctx.settings().set ("dspDeviceLinks", list);
}

void DspPresets::unlink (const juce::String& device, const juce::String& stableId)
{
    juce::Array<juce::var> list;
    if (auto* a = ctx.settings().get ("dspDeviceLinks", {}).getArray()) list = *a;
    if (const int i = findLink (list, device, stableId); i >= 0) list.remove (i);
    ctx.settings().set ("dspDeviceLinks", list);
}

bool DspPresets::autoByDevice() const { return (bool) ctx.settings().get ("dspAutoByDevice", true); }
void DspPresets::setAutoByDevice (bool on) { ctx.settings().set ("dspAutoByDevice", on); }

juce::String DspPresets::deviceChanged (const juce::String& device, const juce::String& stableId)
{
    if (! autoByDevice() || ! ctx.isPremium()) return {};       // profiles per DAC: Premium (the links stay kept)
    const auto id = linkedPreset (device, stableId);
    if (id.isEmpty()) return {};                                   // not linked: the chain playing stays
    if (! exists (id)) return "Le préréglage lié à cette sortie n'existe plus : la chaîne actuelle est conservée."_t;
    if (id == activeId() && ! isModified()) return {};
    const auto lost = isModified() ? nameOf (activeId()) : juce::String();
    auto message = "Préréglage « "_t + nameOf (id) + " » chargé pour "_t + device;
    if (lost.isNotEmpty()) message << "\n" << "Modifications non enregistrées de « "_t << lost << " » abandonnées."_t;
    const auto note = load (id);
    if (note.isNotEmpty()) message << "\n" << note;
    return message;
}

bool DspPresets::exportTo (const juce::String& id, const juce::File& file) const
{
    if (! exists (id)) return false;
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", "aura-dsp-preset");
    o->setProperty ("version", 1);
    o->setProperty ("name", nameOf (id));
    o->setProperty ("state", sanitize (stateOf (id)));
    return file.replaceWithText (juce::JSON::toString (juce::var (o)));
}

juce::String DspPresets::importFrom (const juce::File& file, juce::String& error)
{
    // a file from anywhere: size bounded, format checked, then only the known keys, every value bounded
    if (! ctx.isPremium()) { error = "préréglages réservés à Aura Premium"_t; ctx.showUpsell (UpsellReason::DspPremium); return {}; }
    if (! file.existsAsFile() || file.getSize() > 1024 * 1024) { error = "fichier absent ou trop gros"_t; return {}; }
    const auto v = juce::JSON::parse (file.loadFileAsString());
    if (v.getProperty ("format", {}).toString() != "aura-dsp-preset" || (int) v.getProperty ("version", 0) != 1 || ! v.getProperty ("state", {}).isObject())
    {
        error = "ce n'est pas un préréglage AURA DSP"_t;
        return {};
    }
    const auto name = v.getProperty ("name", {}).toString().trim();
    auto* o = new juce::DynamicObject();
    const auto id = "user." + juce::Uuid().toDashedString();
    o->setProperty ("id", id);
    o->setProperty ("name", uniqueName (name.isEmpty() ? file.getFileNameWithoutExtension() : name));
    o->setProperty ("state", sanitize (v.getProperty ("state", {})));
    juce::Array<juce::var> l;
    if (auto* a = userList().getArray()) l = *a;
    l.add (juce::var (o));
    storeUserList (l);
    return id;
}

} // namespace nx
