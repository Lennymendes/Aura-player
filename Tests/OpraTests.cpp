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

//==============================================================================
#include "../Source/DSP/StudioTools.h"

extern thread_local bool nxtest_countAllocations;
extern std::atomic<long> nxtest_allocationCount;

NX_TEST_SECTION (135, "OPRA : filtres 64 bits exacts de 44,1 à 384 kHz, préampli sans écrêtage, changement de profil sans clic")
{
    namespace hp = nx::hpeq;
    using T = hp::BandType;
    const double pi = juce::MathConstants<double>::pi;
    // measured gain (dB) of a band list at f: a sine through the real processor, steady part only
    auto measure = [&] (const std::vector<hp::Band>& bands, double fs, double f)
    {
        auto st = std::make_shared<nx::StudioToolsState>();
        st->autoHeadroom = false;
        st->setHeadphoneProfile ({ "test", "t", "", "", "", bands, 0.0 }, false);
        nx::StudioToolsProcessor proc (st);
        proc.prepare (fs, 1, 4096);
        const int n = (int) (fs * 0.6);
        std::vector<double> x ((size_t) n);
        for (int i = 0; i < n; ++i) x[(size_t) i] = 0.25 * std::sin (2.0 * pi * f * i / fs);
        double* ch[1] = { x.data() };
        for (int at = 0; at < n; at += 4096) { double* c[1] = { ch[0] + at }; proc.process (c, 1, juce::jmin (4096, n - at)); }
        double e = 0.0;
        for (int i = n / 2; i < n; ++i) e += x[(size_t) i] * x[(size_t) i];
        return 20.0 * std::log10 (std::sqrt (2.0 * e / (n - n / 2)) / 0.25);
    };
    double worst = 0.0;
    juce::String detail;
    bool shapes = true;
    for (const double fs : { 44100.0, 384000.0 })
    {
        const std::vector<hp::Band> peak { { T::Peak, 1000.0, 6.0, 1.41 } }, low { { T::LowShelf, 105.0, -4.0, 0.7 } }, high { { T::HighShelf, 8000.0, 3.0, 0.7 } };
        hp::Band lp { T::LowPass, 2000.0, 0.0, 0.707 };
        lp.slope = 24;
        const std::vector<hp::Band> lp24 { lp };
        for (auto* set : { &peak, &low, &high, &lp24 })
            for (const double f : { 50.0, 105.0, 1000.0, 2000.0, 4000.0, 8000.0, 15000.0 })
            {
                const double got = measure (*set, fs, f), want = hp::responseDb (set->data(), (int) set->size(), fs, f);
                if (want > -40.0) worst = juce::jmax (worst, std::abs (got - want));
            }
        // the definitions: a peak gives its gain at its frequency, a shelf half of it, a Butterworth low pass -3 dB
        shapes = shapes && std::abs (hp::responseDb (peak.data(), 1, fs, 1000.0) - 6.0) < 1e-9
                        && std::abs (hp::responseDb (low.data(), 1, fs, 105.0) + 2.0) < 1e-6
                        && std::abs (hp::responseDb (high.data(), 1, fs, 8000.0) - 1.5) < 1e-6
                        && std::abs (hp::responseDb (lp24.data(), 1, fs, 2000.0) + 3.0103) < 0.001;
        detail << juce::String (fs / 1000.0, 1) << " kHz  ";
    }
    // 384 kHz: the analogue prototype (24 dB / octave: -24,1 dB an octave above), within 0,2 dB
    hp::Band lp { T::LowPass, 2000.0, 0.0, 0.707 };
    lp.slope = 24;
    const double octave = hp::responseDb (&lp, 1, 384000.0, 4000.0);
    t.check (worst < 0.05 && shapes && std::abs (octave + 24.1) < 0.2,
             "OPRA : peak, low / high shelf, passe-bas 24 dB/oct mesurés dans le processeur = formules RBJ / Butterworth (écart max "_t
                 + juce::String (worst, 4) + " dB à " + detail + ", passe-bas -3,01 dB à fc, " + juce::String (octave, 2) + " dB une octave au-dessus)");

    // a real OPRA profile: preamp = the lower of its own and the one that cancels its peak; nothing clips at 0 dBFS
    const auto& db = nx::opra::embedded();
    const auto* hd = db.find ("sennheiser:hd_650::oratory1990_harman_target");
    bool noClip = hd != nullptr;
    double applied = 0.0, own = 0.0, peak = 0.0;
    if (hd != nullptr)
    {
        auto st = std::make_shared<nx::StudioToolsState>();
        st->setHeadphoneProfile ({ hd->id, db.modelOf (*hd), db.vendorOf (*hd), hd->author, hd->details, hd->bands, hd->preampDb }, false);
        applied = st->eqPreampDb.load();
        own = st->eqProfilePreampDb.load();
        peak = hp::peakBoostOf ([&] (double f) { return hp::responseDb (hd->bands.data(), (int) hd->bands.size(), 48000.0, f); });
        for (const double fs : { 44100.0, 384000.0 })
        {
            nx::StudioToolsProcessor proc (st);
            proc.prepare (fs, 1, 4096);
            for (const double f : { 20.0, 40.0, 100.0, 1000.0, 3000.0, 6000.0, 10000.0, 16000.0 })
            {
                const int n = (int) (fs * 0.4);
                std::vector<double> x ((size_t) n);
                for (int i = 0; i < n; ++i) x[(size_t) i] = std::sin (2.0 * pi * f * i / fs);
                for (int at = 0; at < n; at += 4096) { double* c[1] = { x.data() + at }; proc.process (c, 1, juce::jmin (4096, n - at)); }
                for (int i = n / 4; i < n; ++i) noClip = noClip && std::abs (x[(size_t) i]) <= 1.0;
            }
        }
    }
    t.check (noClip && std::abs (applied - juce::jmin (own, -(peak + 0.1))) < 1e-9 && own == hd->preampDb,
             "OPRA HD 650 (oratory1990) : préampli profil "_t + juce::String (own, 1) + " dB, appliqué " + juce::String (applied, 2)
                 + " dB (le plus bas des deux), sinus pleine échelle de 20 Hz à 16 kHz jamais au-dessus de 0 dBFS (44,1 et 384 kHz)");

    // a 5.1 stream kept multichannel: C, LFE and the surrounds get the same preamp and both EQs as L / R (they were
    // left out: louder than the fronts by the preamp, unequalised), and nothing goes over 0 dBFS
    if (hd != nullptr)
    {
        auto st = std::make_shared<nx::StudioToolsState>();
        st->setHeadphoneProfile ({ hd->id, "", "", "", "", hd->bands, hd->preampDb }, false);
        auto peq = hp::flatParametric();
        peq[0] = { T::Peak, 1000.0, 6.0, 1.0 };
        st->setParametric (peq, true);
        nx::StudioToolsProcessor proc (st);
        const double fs = 48000.0;
        proc.prepare (fs, 6, 1024);
        const int n = 48000;
        std::vector<std::vector<double>> x (6, std::vector<double> ((size_t) n));
        for (auto& c : x) for (int i = 0; i < n; ++i) c[(size_t) i] = std::sin (2.0 * pi * 1000.0 * i / fs);   // full scale everywhere
        for (int at = 0; at < n; at += 1024)
        {
            double* c[6];
            for (int k = 0; k < 6; ++k) c[k] = x[(size_t) k].data() + at;
            proc.process (c, 6, juce::jmin (1024, n - at));
        }
        double maxAbs = 0.0, spread = 0.0, level = 0.0;
        for (int k = 0; k < 6; ++k)
            for (int i = n / 2; i < n; ++i)
            {
                maxAbs = juce::jmax (maxAbs, std::abs (x[(size_t) k][(size_t) i]));
                spread = juce::jmax (spread, std::abs (x[(size_t) k][(size_t) i] - x[0][(size_t) i]));
            }
        for (int i = n / 2; i < n; ++i) level += x[3][(size_t) i] * x[3][(size_t) i];
        const double lfeDb = 20.0 * std::log10 (std::sqrt (2.0 * level / (n - n / 2)));
        const double wantDb = hp::responseDb (hd->bands.data(), (int) hd->bands.size(), fs, 1000.0) + 6.0 + st->eqPreampDb.load();
        t.check (maxAbs <= 1.0 && spread < 1e-12 && std::abs (lfeDb - wantDb) < 0.05,
                 "5.1 multicanal : préampli + EQ casque + EQ paramétrique identiques sur les 6 canaux (écart "_t
                     + juce::String (spread, 15) + "), LFE à " + juce::String (lfeDb, 2) + " dB (attendu " + juce::String (wantDb, 2)
                     + "), crête " + juce::String (maxAbs, 4) + " ≤ 0 dBFS");
    }

    // switching profiles while playing, at DXD: no allocation, no NaN, no click (the steepest step never above what
    // the music itself does), then off: bit-perfect again once faded out
    {
        auto st = std::make_shared<nx::StudioToolsState>();
        nx::StudioToolsProcessor proc (st);
        const double fs = 352800.0;
        proc.prepare (fs, 2, 512);
        std::vector<const nx::opra::Profile*> chosen;
        for (const auto& p : db.profiles) if (chosen.size() < 6 && p.bands.size() >= 8) chosen.push_back (&p);
        const int block = 512, blocks = (int) (fs * 1.4 / block);
        std::vector<double> L (block), R (block);
        double prev = 0.0, maxStep = 0.0, maxAmp = 0.0;
        bool finite = true;
        nxtest_allocationCount = 0;
        long phase = 0;
        for (int b = 0; b < blocks; ++b)
        {
            if (b % 60 == 10 && ! chosen.empty())        // every ~87 ms: another profile, on / off, bypass
            {
                const auto* p = chosen[(size_t) ((b / 60) % (int) chosen.size())];
                if ((b / 60) % 4 == 3) st->setHeadphoneProfile ({}, false);
                else st->setHeadphoneProfile ({ p->id, "", "", "", "", p->bands, p->preampDb }, (b / 60) % 5 == 4);
            }
            for (int i = 0; i < block; ++i, ++phase) L[(size_t) i] = R[(size_t) i] = 0.5 * std::sin (2.0 * pi * 997.0 * phase / fs);
            double* ch[2] = { L.data(), R.data() };
            nxtest_countAllocations = true;
            if (! proc.isBypassed()) proc.process (ch, 2, block);
            nxtest_countAllocations = false;
            for (int i = 0; i < block; ++i)
            {
                finite = finite && std::isfinite (L[(size_t) i]);
                maxStep = juce::jmax (maxStep, std::abs (L[(size_t) i] - prev));
                maxAmp = juce::jmax (maxAmp, std::abs (L[(size_t) i]));
                prev = L[(size_t) i];
            }
        }
        // a sine of amplitude A at f moves at most 2 pi f A / fs per sample; a click (filter memories cleared) jumps far more
        const double sineStep = 2.0 * pi * 997.0 * juce::jmax (0.5, maxAmp) / fs;
        st->setHeadphoneProfile ({}, false);
        for (int i = 0; i < 40; ++i) { double* ch[2] = { L.data(), R.data() }; if (! proc.isBypassed()) proc.process (ch, 2, block); }
        const bool offAgain = proc.isBypassed();
        t.check (finite && nxtest_allocationCount.load() == 0 && maxStep < sineStep * 1.6 && offAgain,
                 "OPRA en DXD : 16 changements de profil / marche-arrêt en lecture, fondu de 20 ms, 0 allocation, aucun NaN, pas de clic (pas max "_t
                     + juce::String (maxStep, 5) + " pour " + juce::String (sineStep, 5) + " de sinus), contourné une fois le fondu fini");
    }
}
