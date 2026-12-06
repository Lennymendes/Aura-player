// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "Opra.h"
#include <NXPlayerData.h>

namespace nx::opra
{

juce::String Snapshot::vendorOf (const Profile& p) const
{
    const auto& prod = products[(size_t) p.product];
    return prod.vendor >= 0 && prod.vendor < (int) vendors.size() ? vendors[(size_t) prod.vendor] : juce::String();
}

juce::String Snapshot::modelOf (const Profile& p) const { return products[(size_t) p.product].name; }

const Profile* Snapshot::find (const juce::String& id) const
{
    for (auto& p : profiles) if (p.id == id) return &p;
    return nullptr;
}

std::vector<int> Snapshot::profilesOf (int product) const
{
    std::vector<int> out;
    for (int i = 0; i < (int) profiles.size(); ++i) if (profiles[(size_t) i].product == product) out.push_back (i);
    return out;
}

Snapshot parse (const void* gz, size_t size)
{
    Snapshot s;
    juce::MemoryInputStream raw (gz, size, false);
    juce::GZIPDecompressorInputStream unzip (&raw, false, juce::GZIPDecompressorInputStream::gzipFormat);
    const auto root = juce::JSON::parse (unzip.readEntireStreamAsString());
    const auto* v = root["v"].getArray();
    const auto* p = root["p"].getArray();
    const auto* e = root["e"].getArray();
    if (v == nullptr || p == nullptr || e == nullptr) { s.error = "snapshot unreadable"; return s; }
    s.commit = root["meta"]["commit"].toString();
    s.date = root["meta"]["date"].toString();
    for (auto& name : *v) s.vendors.push_back (name.toString());
    for (auto& prod : *p)
    {
        const int vendor = (int) prod[0];
        if (vendor < 0 || vendor >= (int) s.vendors.size()) { s.error = "product " + prod[1].toString() + ": bad vendor"; return s; }
        s.products.push_back ({ vendor, prod[1].toString(), prod[2].toString() });
    }
    using T = hpeq::BandType;
    s.profiles.reserve ((size_t) e->size());
    for (auto& eq : *e)
    {
        Profile pr;
        pr.product = (int) eq[0];
        pr.id = eq[1].toString();
        pr.author = eq[2].toString();
        pr.details = eq[3].toString();
        pr.link = eq[4].toString();
        pr.preampDb = (double) eq[5];
        const auto* bands = eq[6].getArray();
        if (pr.product < 0 || pr.product >= (int) s.products.size() || bands == nullptr || bands->isEmpty())
        {
            s.error = "profile " + pr.id + ": bad product or no band";
            return s;
        }
        for (auto& b : *bands)
        {
            const auto code = b[0].toString();
            const T type = code == "P" ? T::Peak : code == "L" ? T::LowShelf : code == "H" ? T::HighShelf : code == "LP" ? T::LowPass
                         : code == "HP" ? T::HighPass : code == "BP" ? T::BandPass : T::BandStop;
            hpeq::Band band { type, (double) b[1], (double) b[2], 0.707 };
            const double last = (double) b[3];
            if (type == T::LowPass || type == T::HighPass) band.slope = (int) last; else band.q = last;
            const bool known = code == "P" || code == "L" || code == "H" || code == "LP" || code == "HP" || code == "BP" || code == "BS";
            if (! known || ! std::isfinite (band.freq) || band.freq <= 0.0 || ! std::isfinite (band.gain) || std::abs (band.gain) > 40.0
                || ! std::isfinite (band.q) || band.q <= 0.0 || band.slope < 6 || band.slope > 36 || band.slope % 6 != 0)
            {
                s.error = "profile " + pr.id + ": bad band";
                return s;
            }
            pr.bands.push_back (band);
        }
        s.profiles.push_back (std::move (pr));
    }
    return s;
}

const Snapshot& embedded()
{
    static const Snapshot s = parse (NXData::opra_json_gz, (size_t) NXData::opra_json_gzSize);
    return s;
}

} // namespace nx::opra
