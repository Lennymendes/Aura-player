// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// OPRA headphone profiles: the embedded snapshot parses without one error, every profile is playable, and a broken
// snapshot is refused (never a half-loaded database).
#include "TestFramework.h"
#include "../Source/Library/Opra.h"
#include <NXPlayerData.h>

NX_TEST_SECTION (134, "OPRA : base de profils casque embarquée (chargement, validation, hors ligne)")
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto db = nx::opra::parse (NXData::opra_json_gz, (size_t) NXData::opra_json_gzSize);
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    // the counts recorded by tools/opra_snapshot.py, read again straight from the file
    juce::MemoryInputStream raw (NXData::opra_json_gz, (size_t) NXData::opra_json_gzSize, false);
    juce::GZIPDecompressorInputStream unzip (&raw, false, juce::GZIPDecompressorInputStream::gzipFormat);
    const auto meta = juce::JSON::parse (unzip.readEntireStreamAsString())["meta"];
    size_t bands = 0;
    bool valid = true;
    for (auto& p : db.profiles)
    {
        bands += p.bands.size();
        valid = valid && p.product >= 0 && p.product < (int) db.products.size() && p.author.isNotEmpty() && p.id.isNotEmpty()
                && ! p.bands.empty() && p.bands.size() <= 32;
    }
    t.check (db.ok() && valid && db.profiles.size() > 10000 && (int) db.profiles.size() == (int) meta["eqs"]
                 && (int) db.products.size() == (int) meta["products"] && (int) db.vendors.size() == (int) meta["vendors"] && db.commit.length() == 40,
             "OPRA : "_t + juce::String ((int) db.profiles.size()) + " profils, " + juce::String ((int) db.products.size()) + " modèles, "
                 + juce::String ((int) db.vendors.size()) + " marques, " + juce::String ((juce::int64) bands) + " bandes, 0 erreur (OPRA "
                 + db.commit.substring (0, 7) + ", " + db.date.substring (0, 10) + ", " + juce::String (juce::roundToInt (ms)) + " ms) " + db.error);

    const auto* hd650 = db.find ("sennheiser:hd_650::oratory1990_harman_target");
    bool foundModel = false;
    for (int i = 0; i < (int) db.products.size(); ++i)
        if (db.products[(size_t) i].name == "HD 650" && db.vendors[(size_t) db.products[(size_t) i].vendor] == "Sennheiser")
            foundModel = db.profilesOf (i).size() > 1;
    t.check (hd650 != nullptr && hd650->author == "oratory1990" && db.vendorOf (*hd650) == "Sennheiser" && db.modelOf (*hd650) == "HD 650"
                 && hd650->preampDb < 0.0 && foundModel,
             "OPRA : Sennheiser HD 650 (oratory1990, Harman) trouvé, avec son préampli et ses autres profils"_t);

    // a damaged snapshot: refused as a whole
    juce::MemoryOutputStream bad;
    {
        juce::GZIPCompressorOutputStream z (bad, 9, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        z.writeString (R"({"v":["A"],"p":[[0,"M","in_ear"]],"e":[[0,"a::b","x","","",-3,[["P",1000,-40.5,1]]]]})");
    }
    const auto broken = nx::opra::parse (bad.getData(), bad.getDataSize());
    const auto garbage = nx::opra::parse ("not gzip", 8);
    t.check (! broken.ok() && broken.error.contains ("bad band") && ! garbage.ok(), "OPRA : un instantané abîmé est refusé en entier"_t);
}
