// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "FirFilter.h"
#include "Resampler.h"
#include "../Audio/RawPcmDecoder.h"
#include "../Core/Text.h"
#include <pffft_double.h>
#include <cmath>
#include <cstring>
#include <map>

namespace nx::fir
{

namespace
{
    constexpr juce::int64 maxFileFrames = 4 * 1024 * 1024;     // a .wav longer than this is refused before reading it

    juce::String hz (double rate) { return juce::String (rate / 1000.0, rate == std::floor (rate / 1000.0) * 1000.0 ? 0 : 1).replaceCharacter ('.', ',') + " kHz"; }

    /** Trailing samples below silenceDb relative to the peak, removed (one sample kept). */
    void trim (std::vector<double>& h)
    {
        double peak = 0.0;
        for (double v : h) peak = std::max (peak, std::abs (v));
        const double floor = peak * std::pow (10.0, silenceDb / 20.0);
        size_t n = h.size();
        while (n > 1 && std::abs (h[n - 1]) <= floor) --n;
        h.resize (n);
    }
}

//==============================================================================
bool readWav (std::unique_ptr<juce::InputStream> in, Ir& out, juce::String& error)
{
    if (in == nullptr) { error = "fichier illisible"_t; return false; }
    // the player accepts a WAV still being written; a filter cut short is refused (its RIFF size says more than is there)
    {
        uint8_t h[8];
        if (in->read (h, 8) == 8 && std::memcmp (h, "RIFF", 4) == 0)
        {
            const auto riff = (juce::int64) ((uint32_t) h[4] | ((uint32_t) h[5] << 8) | ((uint32_t) h[6] << 16) | ((uint32_t) h[7] << 24));
            if (in->getTotalLength() > 0 && riff + 8 > in->getTotalLength() + 1) { error = "fichier tronqué"_t; return false; }
        }
        in->setPosition (0);
    }
    auto dec = RawPcmDecoder::openWav (in, error);
    if (dec == nullptr) { if (error.isEmpty()) error = "ce n'est pas un fichier WAV"_t; return false; }
    const auto f = dec->getFormat();
    const auto frames = dec->getLength();
    if (f.numChannels < 1 || f.numChannels > maxChannels) { error = "nombre de canaux non pris en charge : "_t + juce::String (f.numChannels); return false; }
    if (f.sampleRate < 8000.0 || f.sampleRate > 768000.0) { error = "fréquence d'échantillonnage invalide"_t; return false; }
    if (frames < 1) { error = "fichier sans échantillons"_t; return false; }
    if (frames > maxFileFrames) { error = "réponse impulsionnelle trop longue ("_t + juce::String (frames) + " échantillons)"_t; return false; }
    const int nc = f.numChannels;
    out.rate = f.sampleRate;
    out.ch.assign ((size_t) nc, std::vector<double> ((size_t) frames, 0.0));
    const bool isFloat = f.kind == SampleKind::PcmFloat;
    std::vector<int32_t> bi;
    std::vector<double> bd;
    const int chunk = 16384;
    (isFloat ? (void) bd.resize ((size_t) chunk * nc) : (void) bi.resize ((size_t) chunk * nc));
    juce::int64 done = 0;
    while (done < frames)
    {
        const int want = (int) std::min<juce::int64> (chunk, frames - done);
        const int got = isFloat ? dec->readDouble (bd.data(), want) : dec->readInt (bi.data(), want);
        if (got <= 0) break;
        for (int i = 0; i < got; ++i)
            for (int c = 0; c < nc; ++c)
                out.ch[(size_t) c][(size_t) (done + i)] = isFloat ? bd[(size_t) i * nc + c] : bi[(size_t) i * nc + c] * (1.0 / 2147483648.0);   // exact
        done += got;
    }
    if (done < frames) { error = "fichier tronqué"_t; return false; }
    for (auto& c : out.ch)
        for (double v : c)
            if (! std::isfinite (v)) { error = "valeurs non finies (NaN / infini) dans le fichier"_t; return false; }
    return true;
}

bool fromWav (const Ir& ir, bool byOutputOrder, Variant& out, juce::String& error)
{
    const int n = (int) ir.ch.size();
    out = {};
    out.rate = ir.rate;
    if (n == 4)
    {
        // True Stereo: LL, LR, RL, RR (from input to output), or grouped by output: LL, RL, LR, RR
        const int order[2][4][2] = { { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } }, { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } } };
        out.numIn = out.numOut = 2;
        for (int k = 0; k < 4; ++k) out.paths.push_back ({ order[byOutputOrder ? 1 : 0][k][0], order[byOutputOrder ? 1 : 0][k][1], ir.ch[(size_t) k] });
    }
    else if (n >= 1 && n <= maxChannels)
    {
        out.numIn = out.numOut = n;
        for (int c = 0; c < n; ++c) out.paths.push_back ({ c, c, ir.ch[(size_t) c] });
    }
    else { error = "nombre de canaux non pris en charge : "_t + juce::String (n); return false; }
    return true;
}

bool fromCfg (const juce::String& text, const std::function<const Ir* (const juce::String&)>& wav, Variant& out, juce::String& error)
{
    // lines without comments ('#'), blank lines skipped
    juce::StringArray lines;
    for (auto l : juce::StringArray::fromLines (text))
        if (const auto s = l.upToFirstOccurrenceOf ("#", false, false).trim(); s.isNotEmpty()) lines.add (s);
    auto bad = [&error] (const juce::String& why) { error = "configuration .cfg invalide : "_t + why; return false; };
    if (lines.isEmpty()) return bad ("fichier vide"_t);
    const auto head = juce::StringArray::fromTokens (lines[0], " \t", {});
    if (head.size() < 3) return bad ("première ligne : fréquence, entrées, sorties"_t);
    out = {};
    out.rate = head[0].getDoubleValue();
    out.numIn = head[1].getIntValue();
    out.numOut = head[2].getIntValue();
    if (out.rate < 8000.0 || out.rate > 768000.0) return bad ("fréquence"_t);
    if (out.numIn < 1 || out.numOut < 1 || out.numIn > maxChannels || out.numOut > maxChannels) return bad ("nombre de canaux"_t);
    // the delays (ms): one per input then one per output, on one or two lines
    std::vector<double> delays;
    int li = 1;
    while (li < lines.size() && (int) delays.size() < out.numIn + out.numOut)
    {
        const auto tok = juce::StringArray::fromTokens (lines[li], " \t", {});
        if (tok.isEmpty() || ! (tok[0].containsOnly ("0123456789.-+eE"))) break;
        for (auto& t : tok) delays.push_back (t.getDoubleValue());
        ++li;
    }
    if ((int) delays.size() != out.numIn + out.numOut) return bad ("ligne des retards"_t);
    for (double d : delays) if (d < 0.0 || d > 1000.0) return bad ("retard hors limites"_t);
    // 4-line paths: file, its channel, inputs "c.w ...", outputs "c.w ..." (weight 0 = 1, negative = inverted)
    auto entries = [] (const juce::String& line, int limit, std::vector<std::pair<int, double>>& e)
    {
        for (auto& t : juce::StringArray::fromTokens (line, " \t", {}))
        {
            const double v = t.getDoubleValue();
            const int c = (int) std::abs (std::trunc (v));
            const double w = v - std::trunc (v);
            if (c >= limit || ! t.containsOnly ("0123456789.-+")) return false;
            e.push_back ({ c, w == 0.0 ? 1.0 : w });
        }
        return ! e.empty();
    };
    if ((lines.size() - li) % 4 != 0 || lines.size() == li) return bad ("les chemins de filtre vont par 4 lignes"_t);
    for (; li < lines.size(); li += 4)
    {
        const auto name = lines[li].unquoted();
        const auto* ir = wav (name);
        if (ir == nullptr) return bad ("fichier introuvable : "_t + name);
        if (ir->rate != out.rate) return bad (name + " est à "_t + hz (ir->rate) + ", la configuration à "_t + hz (out.rate));
        const int fc = lines[li + 1].getIntValue();
        if (fc < 0 || fc >= (int) ir->ch.size()) return bad ("canal "_t + juce::String (fc) + " absent de "_t + name);
        std::vector<std::pair<int, double>> ins, outs;
        if (! entries (lines[li + 2], out.numIn, ins) || ! entries (lines[li + 3], out.numOut, outs)) return bad ("canaux d'entrée / de sortie"_t);
        for (auto [i, wi] : ins)
            for (auto [o, wo] : outs)
            {
                const int delay = (int) std::lround ((delays[(size_t) i] + delays[(size_t) (out.numIn + o)]) * out.rate / 1000.0);
                std::vector<double> h ((size_t) delay, 0.0);
                for (double v : ir->ch[(size_t) fc]) h.push_back (v * wi * wo);
                out.paths.push_back ({ i, o, std::move (h) });
            }
    }
    return true;
}

//==============================================================================
namespace
{
    bool finish (Filter& f, juce::String& error)
    {
        if (f.variants.empty()) { error = "aucun filtre .wav ou .cfg trouvé"_t; return false; }
        std::sort (f.variants.begin(), f.variants.end(), [] (const Variant& a, const Variant& b) { return a.rate < b.rate; });
        for (size_t i = 0; i < f.variants.size(); ++i)
        {
            auto& v = f.variants[i];
            if (i > 0 && v.rate == f.variants[i - 1].rate) { error = "deux filtres pour la même fréquence ("_t + hz (v.rate) + ")"; return false; }
            if (v.numIn != f.variants[0].numIn || v.numOut != f.variants[0].numOut) { error = "les filtres du paquet n'ont pas les mêmes canaux"_t; return false; }
            for (auto& p : v.paths)
            {
                trim (p.ir);
                if ((int) p.ir.size() > maxTaps)
                    { error = "filtre trop long : "_t + juce::String ((int) p.ir.size()) + " taps à "_t + hz (v.rate) + " (maximum "_t + juce::String (maxTaps) + ")"; return false; }
            }
        }
        f.numIn = f.variants[0].numIn;
        f.numOut = f.variants[0].numOut;
        bool diagonal = true;
        for (auto& p : f.variants[0].paths) diagonal = diagonal && p.in == p.out;
        f.topology = f.numIn == 1 && f.numOut == 1 ? Topology::Mono
                   : f.numIn == 2 && f.numOut == 2 ? (diagonal ? Topology::Stereo : Topology::TrueStereo)
                   : Topology::Multichannel;
        return true;
    }

    bool isWav (const juce::String& n) { return n.endsWithIgnoreCase (".wav"); }
    bool isCfg (const juce::String& n) { return n.endsWithIgnoreCase (".cfg"); }
}

bool load (const juce::File& file, bool byOutputOrder, Filter& out, juce::String& error)
{
    out = {};
    if (! file.existsAsFile()) { error = "fichier introuvable"_t; return false; }
    const auto name = file.getFileName();
    if (isWav (name))
    {
        Ir ir;
        Variant v;
        if (! readWav (file.createInputStream(), ir, error) || ! fromWav (ir, byOutputOrder, v, error)) return false;
        out.fourChannelWav = ir.ch.size() == 4;
        out.variants.push_back (std::move (v));
        return finish (out, error);
    }
    if (isCfg (name))
    {
        std::map<juce::String, Ir> files;
        auto find = [&] (const juce::String& n) -> const Ir*
        {
            // relative to the .cfg; a Windows / other-folder path: the file of that name next to it
            const auto rel = n.unquoted().replaceCharacter ('\\', '/');
            auto f = juce::File::isAbsolutePath (rel) ? juce::File() : file.getParentDirectory().getChildFile (rel);
            if (! f.existsAsFile()) f = file.getParentDirectory().getChildFile (rel.fromLastOccurrenceOf ("/", false, false));
            const auto key = f.getFullPathName();
            if (auto it = files.find (key); it != files.end()) return &it->second;
            Ir ir;
            juce::String e;
            if (! f.existsAsFile() || ! readWav (f.createInputStream(), ir, e)) return nullptr;
            return &(files[key] = std::move (ir));
        };
        Variant v;
        if (! fromCfg (file.loadFileAsString(), find, v, error)) return false;
        out.variants.push_back (std::move (v));
        return finish (out, error);
    }
    if (name.endsWithIgnoreCase (".zip"))
    {
        juce::ZipFile zip (file);
        if (zip.getNumEntries() == 0) { error = "archive .zip illisible ou vide"_t; return false; }
        // entries by file name (folders and macOS resource forks ignored)
        std::map<juce::String, int> byName;
        juce::StringArray wavs, cfgs;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* e = zip.getEntry (i);
            const auto path = e->filename;
            if (path.contains ("__MACOSX") || path.endsWith ("/")) continue;
            const auto base = path.fromLastOccurrenceOf ("/", false, false);
            if (base.startsWith (".")) continue;
            if (e->uncompressedSize > (juce::int64) 300 * 1024 * 1024) { error = base + " : fichier trop gros"_t; return false; }
            byName[base.toLowerCase()] = i;
            if (isWav (base)) wavs.add (base);
            if (isCfg (base)) cfgs.add (base);
        }
        std::map<juce::String, Ir> cache;
        auto read = [&] (const juce::String& n, juce::String& e) -> const Ir*
        {
            const auto key = n.fromLastOccurrenceOf ("\\", false, false).fromLastOccurrenceOf ("/", false, false).toLowerCase();
            if (auto it = cache.find (key); it != cache.end()) return &it->second;
            const auto at = byName.find (key);
            if (at == byName.end()) return nullptr;
            std::unique_ptr<juce::InputStream> s (zip.createStreamForEntry (at->second));
            if (s == nullptr) { e = n + " : illisible dans l'archive"_t; return nullptr; }
            juce::MemoryBlock mb;
            s->readIntoMemoryBlock (mb);
            Ir ir;
            if (! readWav (std::make_unique<juce::MemoryInputStream> (std::move (mb), false), ir, e)) { e = n + " : " + e; return nullptr; }
            return &(cache[key] = std::move (ir));
        };
        if (! cfgs.isEmpty())
        {
            for (auto& c : cfgs)
            {
                std::unique_ptr<juce::InputStream> s (zip.createStreamForEntry (byName[c.toLowerCase()]));
                if (s == nullptr) { error = c + " : illisible dans l'archive"_t; return false; }
                juce::String readError;
                Variant v;
                const bool ok = fromCfg (s->readEntireStreamAsString(), [&] (const juce::String& n) { return read (n, readError); }, v, error);
                if (! ok) { if (readError.isNotEmpty()) error = readError; error = c + " : " + error; return false; }
                out.variants.push_back (std::move (v));
            }
        }
        else
        {
            for (auto& w : wavs)
            {
                juce::String e;
                const auto* ir = read (w, e);
                if (ir == nullptr) { error = e.isNotEmpty() ? e : w; return false; }
                Variant v;
                if (! fromWav (*ir, byOutputOrder, v, error)) { error = w + " : " + error; return false; }
                out.fourChannelWav = out.fourChannelWav || ir->ch.size() == 4;
                out.variants.push_back (std::move (v));
            }
        }
        return finish (out, error);
    }
    error = "format non pris en charge (.wav, .zip ou .cfg)"_t;
    return false;
}

juce::String topologyName (const Filter& f)
{
    switch (f.topology)
    {
        case Topology::Mono:         return "Mono"_t;
        case Topology::Stereo:       return "Stéréo"_t;
        case Topology::TrueStereo:   return juce::String::fromUTF8 ("True Stereo 2\xc3\x97" "2");
        case Topology::Multichannel: default: return "Multicanal"_t + " (" + juce::String (f.numIn) + juce::String::fromUTF8 (" \xe2\x86\x92 ") + juce::String (f.numOut) + ")";
    }
}

//==============================================================================
std::vector<double> resample (const std::vector<double>& ir, double from, double to)
{
    if (from == to) return ir;
    dsp::Resampler r;
    r.prepare (from, to, 1);
    // the resampler's group delay (linear phase) taken out, so the filter keeps its timing
    const double delayOut = r.getLatencyInputSamples() * to / from;
    const int pad = (int) std::ceil (r.getLatencyInputSamples()) + r.getTapsPerPhase() + 8;
    std::vector<double> in (ir);
    in.resize (ir.size() + (size_t) pad, 0.0);
    std::vector<double> out ((size_t) r.maxOutputFor ((int) in.size()));
    const int n = r.process (in.data(), (int) in.size(), out.data(), (int) out.size());
    const auto skip = (size_t) std::lround (delayOut);
    const auto len = (size_t) std::ceil ((double) ir.size() * to / from);
    std::vector<double> h (len, 0.0);
    const double gain = from / to;
    for (size_t i = 0; i < len && skip + i < (size_t) n; ++i) h[i] = out[skip + i] * gain;
    return h;
}

namespace
{
    /** |H| of one path on the FFT grid (n / 2 + 1 bins). */
    std::vector<double> magnitude (const std::vector<double>& h, int n)
    {
        auto* setup = pffftd_new_setup (n, PFFFT_REAL);
        auto* a = static_cast<double*> (pffftd_aligned_malloc ((size_t) n * sizeof (double)));
        auto* b = static_cast<double*> (pffftd_aligned_malloc ((size_t) n * sizeof (double)));
        auto* w = static_cast<double*> (pffftd_aligned_malloc ((size_t) n * sizeof (double)));
        std::fill (a, a + n, 0.0);
        std::copy (h.begin(), h.begin() + (std::ptrdiff_t) std::min (h.size(), (size_t) n), a);
        pffftd_transform_ordered (setup, a, b, w, PFFFT_FORWARD);
        std::vector<double> m ((size_t) n / 2 + 1);
        m[0] = std::abs (b[0]);
        m[(size_t) n / 2] = std::abs (b[1]);
        for (int k = 1; k < n / 2; ++k) m[(size_t) k] = std::hypot (b[2 * k], b[2 * k + 1]);
        pffftd_aligned_free (a); pffftd_aligned_free (b); pffftd_aligned_free (w);
        pffftd_destroy_setup (setup);
        return m;
    }

    int gridFor (const std::vector<dsp::FirPath>& paths)
    {
        size_t len = 1;
        for (auto& p : paths) len = std::max (len, p.ir.size());
        int n = 4096;
        while ((size_t) n < 2 * len && n < (1 << 21)) n <<= 1;
        return n;
    }
}

std::vector<double> responseDb (const std::vector<dsp::FirPath>& paths, int out, double rate, const std::vector<double>& freqs, double* peak, double* peakHz)
{
    const int n = gridFor (paths);
    std::vector<double> sum ((size_t) n / 2 + 1, 0.0);
    for (auto& p : paths)
        if (p.out == out)
        {
            const auto m = magnitude (p.ir, n);
            for (size_t k = 0; k < sum.size(); ++k) sum[k] += m[k];
        }
    auto db = [] (double v) { return 20.0 * std::log10 (std::max (v, 1e-12)); };
    const auto top = std::max_element (sum.begin(), sum.end());
    if (peak != nullptr) *peak = db (*top);
    if (peakHz != nullptr) *peakHz = (double) (top - sum.begin()) * rate / n;
    std::vector<double> r;
    for (double f : freqs) r.push_back (db (sum[(size_t) juce::jlimit (0, n / 2, (int) std::lround (f / rate * n))]));
    return r;
}

double peakDb (const std::vector<dsp::FirPath>& paths, double rate)
{
    double worst = -240.0;
    std::vector<int> outs;
    for (auto& p : paths) if (std::find (outs.begin(), outs.end(), p.out) == outs.end()) outs.push_back (p.out);
    for (int o : outs)
    {
        double pk = 0.0;
        responseDb (paths, o, rate, {}, &pk);
        worst = std::max (worst, pk);
    }
    return worst;
}

//==============================================================================
Prepared prepare (const Filter& f, double rate, int streamChannels)
{
    Prepared p;
    p.rate = rate;
    if (f.variants.empty()) { p.error = "filtre vide"_t; return p; }
    // the exact rate; otherwise the lowest one above it (resampled down, full band), else the highest below
    const Variant* src = nullptr;
    for (auto& v : f.variants) if (v.rate == rate) src = &v;
    if (src == nullptr) for (auto& v : f.variants) if (v.rate > rate && src == nullptr) src = &v;
    if (src == nullptr) src = &f.variants.back();
    p.sourceRate = src->rate;
    p.resampled = src->rate != rate;

    // the paths for the stream's channels
    std::vector<const dsp::FirPath*> use;
    if (f.numIn == 1 && f.numOut == 1)
        for (int c = 0; c < streamChannels; ++c) use.push_back (&src->paths[0]);
    else if (f.numIn == streamChannels && f.numOut == streamChannels)
        for (auto& q : src->paths) use.push_back (&q);
    else if (streamChannels == 1 && f.topology == Topology::Stereo)
        use.push_back (&src->paths[0]);                                         // a mono stream: the left filter
    else if (streamChannels == 1 && f.topology == Topology::TrueStereo)
    {
        // a mono stream through a 2x2 filter: the same signal on both inputs, so the left output is LL + RL, both fed
        // by the one channel (an exact reduction, no needless cut: the preamp sees that sum's own peak)
        for (auto& q : src->paths) if (q.out == 0) use.push_back (&q);
    }
    else
    {
        p.error = "non appliqué : filtre "_t + juce::String (f.numIn) + (f.numIn == 1 ? " canal"_t : " canaux"_t) + ", flux "_t
                  + juce::String (streamChannels) + (streamChannels == 1 ? " canal"_t : " canaux"_t);
        return p;
    }
    for (size_t i = 0; i < use.size(); ++i)
    {
        dsp::FirPath q = *use[i];
        if (f.numIn == 1 && f.numOut == 1) q.in = q.out = (int) i;
        if (streamChannels == 1) q.in = q.out = 0;                              // mono: every path from / to the one channel
        if (p.resampled) { q.ir = resample (q.ir, src->rate, rate); trim (q.ir); }
        if ((int) q.ir.size() > maxTaps)
        {
            p.error = "trop long à "_t + hz (rate) + " : "_t + juce::String ((int) q.ir.size()) + " taps (maximum "_t + juce::String (maxTaps) + ")";
            p.paths.clear();
            return p;
        }
        p.taps = std::max (p.taps, (int) q.ir.size());
        p.paths.push_back (std::move (q));
    }
    p.peakDb = peakDb (p.paths, rate);
    return p;
}

} // namespace nx::fir
