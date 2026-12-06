// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// OPRA (Open Headphone Profiles, https://github.com/opra-project/OPRA): the headphone EQ database, embedded as a
// compact snapshot (Resources/opra/opra.json.gz, rebuilt by tools/opra_snapshot.py), 100 % offline.
// Data under CC BY-SA 4.0, adapted by NextDSP (converted to a compact format); credits in Licences.txt.
// Parsing takes a fraction of a second: done off the UI thread, at first need (never at startup).
#pragma once

#include <juce_core/juce_core.h>
#include "../DSP/HeadphoneEq.h"
#include <vector>

namespace nx::opra
{

struct Product
{
    int vendor = -1;
    juce::String name, subtype;              // subtype: over_the_ear, on_ear, in_ear, earbuds
};

struct Profile
{
    int product = -1;
    juce::String id;                         // stable OPRA id ("sennheiser:hd_650::oratory1990_harman_target")
    juce::String author, details, link;      // details: "Harman Target • Measured by crinacle"
    double preampDb = 0.0;                   // the profile's own gain_db
    std::vector<hpeq::Band> bands;           // in OPRA's priority order
};

struct Snapshot
{
    juce::String commit, date;               // the OPRA commit it was built from
    std::vector<juce::String> vendors;
    std::vector<Product> products;
    std::vector<Profile> profiles;
    juce::String error;                      // empty when loaded

    bool ok() const noexcept { return error.isEmpty() && ! profiles.empty(); }
    juce::String vendorOf (const Profile& p) const;
    juce::String modelOf (const Profile& p) const;
    const Profile* find (const juce::String& id) const;
    std::vector<int> profilesOf (int product) const;
};

/** Parses a snapshot (gzipped JSON from tools/opra_snapshot.py). Every band is checked; any bad value -> error. */
Snapshot parse (const void* gz, size_t size);
/** The embedded snapshot, parsed once (thread-safe; the first call blocks while it parses). */
const Snapshot& embedded();

} // namespace nx::opra
