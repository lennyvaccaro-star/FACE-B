#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>
#include "signalsmith-linear/fft.h"
#include "signalsmith-stretch.h"

namespace faceb
{
static constexpr double pi = 3.14159265358979;

std::string KeyInfo::name() const
{
    static const char* n[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return std::string (n[(root % 12 + 12) % 12]) + (minor ? " minor" : " major");
}

template <class Fn> // calls fn(frame, power[fftSize/2])
static int eachFrame (const std::vector<float>& x, int size, int hop, Fn&& fn)
{
    signalsmith::linear::RealFFT<float> fft ((size_t) size);
    std::vector<float> w ((size_t) size), b ((size_t) size), p ((size_t) size / 2);
    std::vector<std::complex<float>> s ((size_t) size / 2 + 1);
    for (int i = 0; i < size; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * pi * i / size));
    const int n = (int) x.size() / hop + 1;
    for (int f = 0; f < n; ++f)
    {
        for (int i = 0; i < size; ++i) { const int q = f * hop + i - size / 2; b[(size_t) i] = q >= 0 && q < (int) x.size() ? x[(size_t) q] * w[(size_t) i] : 0.0f; }
        fft.fft (b.data(), s.data());
        for (int i = 0; i < size / 2; ++i) p[(size_t) i] = i == 0 ? 0.0f : std::norm (s[(size_t) i]);
        fn (f, p);
    }
    return n;
}

static std::vector<float> toMono (const Stereo& s) { std::vector<float> m (s[0].size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s[0][i] + s[1][i]); return m; }

// spectral flux in log bands; split in low / rest
static void onsetEnvelope (const std::vector<float>& x, int hop, std::vector<float>& all, std::vector<float>& low)
{
    constexpr int size = 2048, bands = 40;
    std::vector<int> edge (bands + 1);
    for (int b = 0; b <= bands; ++b) edge[(size_t) b] = std::max (b + 1, (int) (30.0 * std::pow (14000.0 / 30.0, (double) b / bands) * size / kRate));
    std::vector<float> prev (bands, 0.0f), prev2 (bands, 0.0f);
    all.clear(); low.clear();
    eachFrame (x, size, hop, [&] (int f, const std::vector<float>& p)
    {
        float a = 0, l = 0;
        for (int b = 0; b < bands; ++b)
        {
            float e = 0; const int lo = edge[(size_t) b], hi = std::max (lo + 1, edge[(size_t) b + 1]);
            for (int i = lo; i < hi && i < size / 2; ++i) e += p[(size_t) i];
            e = std::log1p (e * 0.1f);
            const float d = f > 1 ? std::max (0.0f, e - std::max (prev[(size_t) b], prev2[(size_t) b] * 0.98f)) : 0.0f;
            a += d; if (b < 12) l += d;
            prev2[(size_t) b] = prev[(size_t) b]; prev[(size_t) b] = e;
        }
        all.push_back (a); low.push_back (l);
    });
    // remove the slow trend
    auto detrend = [] (std::vector<float>& v)
    {
        const int w = 40; std::vector<float> c (v.size() + 1, 0.0f), o (v.size());
        for (size_t i = 0; i < v.size(); ++i) c[i + 1] = c[i] + v[i];
        for (int i = 0; i < (int) v.size(); ++i) { const int a = std::max (0, i - w), b = std::min ((int) v.size(), i + w); o[(size_t) i] = std::max (0.0f, v[(size_t) i] - (c[(size_t) b] - c[(size_t) a]) / (float) (b - a)); }
        double s = 0; for (auto q : o) s += q * q; const float g = s > 0 ? (float) std::sqrt ((double) o.size() / s) : 0.0f;
        for (auto& q : o) q *= g; v = o;
    };
    detrend (all); detrend (low);
}

double pickExcerpt (const Stereo& tr, double seconds, std::mt19937& rng)
{
    const double total = (double) tr[0].size() / kRate;
    if (total <= seconds + 1) return 0;
    const int nSec = (int) total; std::vector<double> e ((size_t) nSec, 0.0);
    for (int s = 0; s < nSec; ++s) { double q = 0; for (int i = 0; i < 44100; i += 4) { const float v = tr[0][(size_t) (s * 44100 + i)]; q += v * v; } e[(size_t) s] = std::sqrt (q / 11025); }
    auto sorted = e; std::sort (sorted.begin(), sorted.end()); const double med = sorted[sorted.size() / 2] + 1e-9;
    std::vector<double> w; const int span = (int) seconds;
    for (int s = 0; s + span < nSec; ++s)
    {
        double ok = 0; for (int i = 0; i < span; ++i) ok += std::min (1.0, e[(size_t) (s + i)] / (med * 0.7));
        ok /= span;
        const double rel = (double) s / nSec; // avoid the very start and the fade out
        w.push_back (std::pow (ok, 12) * (rel < 0.03 || rel > 0.8 ? 0.3 : 1.0));
    }
    if (w.empty()) return 0;
    std::discrete_distribution<int> d (w.begin(), w.end());
    return d (rng);
}

Grid findGrid (const Stereo& x)
{
    Grid g; constexpr int hop = 256; const double fps = kRate / hop;
    std::vector<float> env, low; onsetEnvelope (toMono (x), hop, env, low);
    const int n = (int) env.size();
    // tempo: autocorrelation, reinforced by multiples, weighted towards musical tempi
    const int maxLag = (int) (fps * 60 / 40 * 4) + 2;
    std::vector<double> ac ((size_t) maxLag + 1, 0.0);
    for (int l = 1; l <= maxLag && l < n; ++l) { double s = 0; for (int i = l; i < n; ++i) s += env[(size_t) i] * env[(size_t) (i - l)]; ac[(size_t) l] = s / (n - l); }
    auto at = [&] (double l) { const int i = (int) l; const double f = l - i; return i + 1 <= maxLag ? ac[(size_t) i] * (1 - f) + ac[(size_t) i + 1] * f : 0.0; };
    double best = -1, bestBpm = 90;
    for (double bpm = 55; bpm <= 185; bpm *= 1.002)
    {
        const double lag = fps * 60 / bpm, o = std::log2 (bpm / 95.0);
        const double s = (0.8 * at (lag) + 0.8 * at (lag * 2) + at (lag * 4) + 0.2 * at (lag * 0.5)) * std::exp (-0.5 * o * o / (0.85 * 0.85));
        if (s > best) { best = s; bestBpm = bpm; }
    }
    // dynamic programming beat tracking
    const double period = fps * 60 / bestBpm; const double tight = 300;
    std::vector<double> score ((size_t) n); std::vector<int> from ((size_t) n, -1);
    for (int i = 0; i < n; ++i)
    {
        double m = 0; int b = -1;
        for (int j = std::max (0, i - (int) (period * 1.8)); j <= i - (int) (period * 0.55); ++j)
        {
            const double r = std::log ((i - j) / period), v = score[(size_t) j] - tight * r * r;
            if (b < 0 || v > m) { m = v; b = j; }
        }
        const double loc = env[(size_t) i] + 0.5 * ((i ? env[(size_t) i - 1] : 0) + (i + 1 < n ? env[(size_t) i + 1] : 0));
        score[(size_t) i] = loc + (b >= 0 ? std::max (0.0, m) : 0.0); from[(size_t) i] = b >= 0 && m > 0 ? b : -1;
    }
    int end = n - 1; for (int i = std::max (0, n - (int) (period * 1.5)); i < n; ++i) if (score[(size_t) i] > score[(size_t) end]) end = i;
    std::vector<double> bt; for (int i = end; i >= 0; i = from[(size_t) i]) { bt.push_back (i); if (from[(size_t) i] < 0) break; }
    std::reverse (bt.begin(), bt.end());
    if (bt.size() < 6) { bt.clear(); for (double p = 0; p < n; p += period) bt.push_back (p); }
    // steady record? then use the straight line through the beats, else follow the band
    const int m = (int) bt.size(); double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < m; ++i) { sx += i; sy += bt[(size_t) i]; sxx += (double) i * i; sxy += i * bt[(size_t) i]; }
    double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx), icpt = (sy - slope * sx) / m, err = 0;
    for (int i = 0; i < m; ++i) err += std::pow (bt[(size_t) i] - icpt - slope * i, 2);
    err = std::sqrt (err / m) / fps;
    const bool steady = err < 0.022;
    if (steady)
    {   // polish the line against the envelope itself
        double bs = -1, b0 = icpt, b1 = slope;
        for (double ds = -0.004; ds <= 0.004; ds += 0.00025) for (double o = -5; o <= 5; o += 0.5)
        {
            const double sl = slope * (1 + ds), c = icpt + slope * m / 2 - sl * m / 2 + o; double s = 0;
            for (int i = 0; i < m; ++i) { const double q = c + sl * i; const int k = (int) q; if (k >= 0 && k + 1 < n) s += env[(size_t) k] * (1 - (q - k)) + env[(size_t) k + 1] * (q - k); }
            if (s > bs) { bs = s; b0 = c; b1 = sl; }
        }
        while (b0 - b1 >= 0) b0 -= b1;
        while (b0 < 0) b0 += b1;
        bt.clear(); for (double p = b0; p < n - 1; p += b1) bt.push_back (p);
        slope = b1;
    }
    else
    {
        auto c = bt; for (int i = 1; i + 1 < m; ++i) bt[(size_t) i] = (c[(size_t) i - 1] + 2 * c[(size_t) i] + c[(size_t) i + 1]) / 4;
        while (bt.front() - slope > 0) bt.insert (bt.begin(), bt.front() - slope);
        while (bt.back() + slope < n - 1) bt.push_back (bt.back() + slope);
    }
    double on = 0, all = 0; for (double p : bt) { const int k = (int) std::lround (p); float v = 0; for (int q = k - 2; q <= k + 2; ++q) if (q >= 0 && q < n) v = std::max (v, env[(size_t) q]); on += v; }
    for (auto v : env) all += v;
    g.confidence = all > 0 ? (float) ((on / (double) bt.size()) / (all / n + 1e-9) / 5.0) : 0.0f;
    g.bpm = fps * 60 / slope;
    if (g.bpm > 128 && bt.size() > 12) // fast records are felt in half time: bars stay musical
    {
        double s0 = 0, s1 = 0;
        for (size_t i = 0; i < bt.size(); ++i) { const int k = (int) bt[i]; float v = 0; for (int q = k - 2; q <= k + 3; ++q) if (q >= 0 && q < n) v = std::max (v, low[(size_t) q]); (i % 2 ? s1 : s0) += v; }
        std::vector<double> h; for (size_t i = s1 > s0 ? 1 : 0; i < bt.size(); i += 2) h.push_back (bt[i]);
        bt = std::move (h); g.bpm /= 2;
    }
    for (double p : bt) g.beats.push_back (std::max (0.0, p * hop - 220)); // sit just ahead of the attack
    return g;
}

//==============================================================================
struct BeatFeatures { std::array<float, 12> chroma {}; std::array<float, 4> level {}; float low = 0, onset = 0; };

static void addChroma (const std::vector<float>& x, double tuneCents, std::vector<std::array<float, 12>>& out, int hop)
{
    constexpr int size = 8192; std::vector<int> bin (size / 2, -1);
    for (int i = 1; i < size / 2; ++i) { const double f = i * kRate / size; if (f > 60 && f < 2000) bin[(size_t) i] = ((int) std::lround (12 * std::log2 (f / 440.0) - tuneCents / 100) + 69 + 1200) % 12; }
    out.clear();
    eachFrame (x, size, hop, [&] (int, const std::vector<float>& p)
    {
        std::array<float, 12> c {};
        for (int i = 2; i < size / 2 - 1; ++i) if (bin[(size_t) i] >= 0 && p[(size_t) i] > p[(size_t) i - 1] && p[(size_t) i] >= p[(size_t) i + 1]) c[(size_t) bin[(size_t) i]] += std::sqrt (p[(size_t) i]);
        out.push_back (c);
    });
}

static std::vector<float> harmonic (const Stems& s) { std::vector<float> m (s[0][0].size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s[2][0][i] + s[2][1][i] + s[3][0][i] + s[3][1][i]) + 0.25f * (s[0][0][i] + s[0][1][i]); return m; }

static std::vector<BeatFeatures> beatFeatures (const Stems& s, const Grid& g)
{
    std::vector<std::array<float, 12>> ch; constexpr int hop = 2048; addChroma (harmonic (s), 0, ch, hop);
    std::vector<float> env, low; std::vector<float> mix (s[0][0].size());
    for (size_t i = 0; i < mix.size(); ++i) mix[i] = 0.5f * (s[0][0][i] + s[1][0][i] + s[2][0][i] + s[3][0][i]);
    onsetEnvelope (mix, 256, env, low);
    std::vector<BeatFeatures> r;
    for (size_t b = 0; b + 1 < g.beats.size(); ++b)
    {
        BeatFeatures f; const auto a = (size_t) g.beats[b], e = std::min (mix.size(), (size_t) g.beats[b + 1]);
        for (size_t k = a / hop; k <= e / hop && k < ch.size(); ++k) for (size_t c = 0; c < 12; ++c) f.chroma[c] += ch[k][c];
        float nrm = 1e-9f; for (auto v : f.chroma) nrm += v * v; nrm = std::sqrt (nrm); for (auto& v : f.chroma) v /= nrm;
        for (size_t k = 0; k < 4; ++k) { double q = 0; for (size_t i = a; i < e; i += 2) q += s[k][0][i] * s[k][0][i] + s[k][1][i] * s[k][1][i]; f.level[k] = (float) std::sqrt (q / std::max<double> (1, (double) (e - a))); }
        const int p = (int) (g.beats[b] + 220) / 256;
        for (int q = p - 2; q <= p + 3; ++q) if (q >= 0 && q < (int) env.size()) { f.onset = std::max (f.onset, env[(size_t) q]); f.low = std::max (f.low, low[(size_t) q]); }
        r.push_back (f);
    }
    return r;
}
static float dot (const std::array<float, 12>& a, const std::array<float, 12>& b) { float s = 0; for (size_t i = 0; i < 12; ++i) s += a[i] * b[i]; return s; }

void findDownbeat (Grid& g, const Stems& s)
{
    const auto f = beatFeatures (s, g); std::array<double, 4> sc {}; std::array<int, 4> cnt {};
    for (size_t b = 1; b < f.size(); ++b) { sc[b % 4] += 1.0 * f[b].low * 0.35 + 2.2 * (1 - dot (f[b].chroma, f[b - 1].chroma)) + 0.1 * f[b].onset; ++cnt[b % 4]; }
    for (size_t i = 0; i < 4; ++i) sc[i] /= std::max (1, cnt[i]);
    g.downbeat = (int) (std::max_element (sc.begin(), sc.end()) - sc.begin());
}

KeyInfo findKey (const Stems& s)
{
    const auto h = harmonic (s); KeyInfo k;
    // tuning: how far spectral peaks sit from the 440 grid
    double re = 0, im = 0;
    eachFrame (h, 8192, 8192, [&] (int, const std::vector<float>& p)
    {
        for (int i = 20; i < 400; ++i) if (p[(size_t) i] > p[(size_t) i - 1] && p[(size_t) i] > p[(size_t) i + 1])
        {
            const double a = std::log (p[(size_t) i - 1] + 1e-9), b = std::log (p[(size_t) i] + 1e-9), c = std::log (p[(size_t) i + 1] + 1e-9);
            const double q = i + 0.5 * (a - c) / (a - 2 * b + c - 1e-9), cents = 12 * std::log2 (q * kRate / 8192 / 440.0), w = std::sqrt (p[(size_t) i]);
            re += w * std::cos (2 * pi * cents); im += w * std::sin (2 * pi * cents);
        }
    });
    k.cents = (float) (std::atan2 (im, re) / (2 * pi) * 100);
    std::vector<std::array<float, 12>> ch; addChroma (h, k.cents, ch, 4096);
    std::array<double, 12> c {};
    for (auto& f : ch) { float n = 1e-6f; for (auto v : f) n += v; for (size_t i = 0; i < 12; ++i) c[i] += f[i] / n; }
    static const double maj[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 }, min[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    double best = -2, second = -2; const double mc = std::accumulate (c.begin(), c.end(), 0.0) / 12;
    for (int m = 0; m < 2; ++m) for (int r = 0; r < 12; ++r)
    {
        const double* t = m ? min : maj; double mt = 0; for (int i = 0; i < 12; ++i) mt += t[i] / 12;
        double ab = 0, aa = 0, bb = 0; for (int i = 0; i < 12; ++i) { const double a = c[(size_t) ((i + r) % 12)] - mc, b = t[i] - mt; ab += a * b; aa += a * a; bb += b * b; }
        const double v = ab / std::sqrt (aa * bb + 1e-12);
        if (v > best) { second = best; best = v; k.root = r; k.minor = m == 1; } else second = std::max (second, v);
    }
    k.confidence = (float) (best - second);
    return k;
}

//==============================================================================
static double barsBeat (const Grid& g, int bar) { return g.downbeat + bar * 4; }
static bool fits (const Record& r, double start, double len) { return start >= 0 && start + len < (double) r.grid.beats.size() - 1; }

static float loopScore (const std::vector<BeatFeatures>& f, int b, int L)
{
    float s = 0; const int cmp = std::min (4, L);
    for (int i = 0; i < cmp; ++i) // what would have come next should sound like the start
    {
        const size_t a = (size_t) (b + i), n = (size_t) (b + L + i); if (n >= f.size()) { s += 0.5f; continue; }
        float la = 0, ln = 0, d = 0; for (size_t k = 0; k < 4; ++k) { la += f[a].level[k]; ln += f[n].level[k]; d += std::abs (f[a].level[k] - f[n].level[k]); }
        s += dot (f[a].chroma, f[n].chroma) - 0.6f * d / (la + ln + 1e-6f);
    }
    s /= (float) cmp;
    float e = 0; for (int i = b; i < b + L; ++i) for (auto v : f[(size_t) i].level) e += v; e /= (float) L;
    return s + 0.12f * std::min (4.0f, f[(size_t) b].onset) + 0.25f * std::min (1.0f, e * 6);
}

static bool isVocal (const std::vector<BeatFeatures>& f, int b, int L)
{
    float v = 0, all = 1e-6f; for (int i = b; i < b + L && i < (int) f.size(); ++i) { v += f[(size_t) i].level[0]; for (auto q : f[(size_t) i].level) all += q; }
    return v / all > 0.22f;
}

static Chop pickLoop (const Record& r, const std::vector<BeatFeatures>& f, int self, int L, std::mt19937& rng, bool loose)
{
    std::vector<std::pair<float, int>> c; std::uniform_real_distribution<float> jit (0.0f, loose ? 0.5f : 0.12f);
    for (int b = r.grid.downbeat; b + L < (int) f.size(); b += loose ? 2 : 4)
    {
        float s = loopScore (f, b, L) + jit (rng);
        for (int p = 0; p < 5; ++p) if (p != self && r.chops[(size_t) p].beats > 0)
        {
            const double a0 = r.chops[(size_t) p].startBeat, a1 = a0 + r.chops[(size_t) p].beats;
            s -= 0.7f * (float) (std::max (0.0, std::min<double> (a1, b + L) - std::max<double> (a0, b)) / L);
            if ((int) a0 == b) s -= 0.6f;
        }
        c.push_back ({ s, b });
    }
    Chop out; out.beats = L;
    if (c.empty()) { out.startBeat = 0; return out; }
    out.startBeat = std::max_element (c.begin(), c.end())->second; out.vox = isVocal (f, out.startBeat, L);
    return out;
}

static Chop pickDrums (const Record& r, const std::vector<BeatFeatures>& f, std::mt19937& rng, bool loose)
{
    Chop c; c.kind = 1; c.beats = 4; float best = -1; std::uniform_real_distribution<float> jit (0.8f, loose ? 1.6f : 1.05f);
    for (int b = r.grid.downbeat; b + 4 < (int) f.size(); b += 4)
    {
        float d = 0, o = 1e-3f; for (int i = b; i < b + 4; ++i) { d += f[(size_t) i].level[1]; o += f[(size_t) i].level[0] + f[(size_t) i].level[3] * 0.6f + f[(size_t) i].level[2] * 0.4f; }
        const float s = d * (0.5f + d / (d + o)) * jit (rng); if (s > best) { best = s; c.startBeat = b; }
    }
    return c;
}

static Chop pickWild (const Record& r, const std::vector<BeatFeatures>& f, std::mt19937& rng)
{
    Chop c; c.kind = 2; static const int L[] = { 2, 2, 4, 4, 8, 16 }; c.beats = L[rng() % 6];
    const int room = std::max (1, (int) f.size() - (int) c.beats - 1);
    c.startBeat = (int) (rng() % (unsigned) room); c.startOffset = rng() % 3 == 0 ? 0.5 : 0.0; c.reverse = rng() % 4 == 0;
    c.vox = isVocal (f, c.startBeat, (int) c.beats); (void) r; return c;
}

static int fittedLength (const Record& r, int L) { while (L > 2 && ! fits (r, barsBeat (r.grid, 0), L)) L /= 2; return L; }

void chopRecord (Record& r, std::mt19937& rng)
{
    const auto f = beatFeatures (r.stems, r.grid);
    double d = 0, all = 1e-9; for (auto& b : f) { d += b.level[1]; for (auto v : b.level) all += v; }
    r.hasDrums = d / all > 0.08;
    int L[5] = { 16, 8, 8, 4, 4 }; std::array<int, 5> order { 0, 3, 1, 2, 4 };
    for (auto& c : r.chops) c.beats = 0;
    for (int i = 0; i < 5; ++i) { const auto p = (size_t) order[(size_t) i]; r.chops[p] = pickLoop (r, f, (int) p, fittedLength (r, L[i]), rng, false); }
    r.chops[5] = r.hasDrums ? pickDrums (r, f, rng, false) : pickLoop (r, f, 5, fittedLength (r, 8), rng, true);
    r.chops[6] = pickWild (r, f, rng);
    r.overview.assign (600, 0.0f); const size_t n = r.mix[0].size(); float pk = 1e-4f;
    for (size_t i = 0; i < 600; ++i) { for (size_t q = i * n / 600; q < (i + 1) * n / 600; q += 3) r.overview[i] = std::max (r.overview[i], std::abs (r.mix[0][q])); pk = std::max (pk, r.overview[i]); }
    for (auto& v : r.overview) v /= pk;
}

void rechop (Record& r, int pad, std::mt19937& rng)
{
    const auto f = beatFeatures (r.stems, r.grid); auto& c = r.chops[(size_t) pad]; const auto old = c;
    for (int t = 0; t < 8 && c.startBeat == old.startBeat && c.startOffset == old.startOffset; ++t)
    {
        if (pad == 6) c = pickWild (r, f, rng);
        else if (pad == 5 && r.hasDrums) c = pickDrums (r, f, rng, true);
        else { static const int L[] = { 4, 8, 8, 16 }; c = pickLoop (r, f, pad, fittedLength (r, L[rng() % 4]), rng, true); }
    }
}

//==============================================================================
double beatFactor (double rec, double target) { double f = 1; const double r = target / rec; if (r > 1.41421) f = 2; else if (r < 0.70711) f = 0.5; return f; }
double stretchNeeded (double rec, double target) { const double q = std::abs (std::log2 (target / (rec * beatFactor (rec, target)))); return std::pow (2.0, q); }

static double beatPos (const Grid& g, double b)
{
    const int n = (int) g.beats.size(); if (n < 2) return 0;
    const int i = std::clamp ((int) std::floor (b), 0, n - 2);
    return g.beats[(size_t) i] + (b - i) * (g.beats[(size_t) i + 1] - g.beats[(size_t) i]);
}

// 32-point windowed sinc, so resampling adds no digital fizz on top of the record.
// step = input samples per output sample ; above 1 the filter closes to avoid aliasing
struct Sinc
{
    static constexpr int half = 16, phases = 1024; std::vector<float> t;
    explicit Sinc (double step) : t ((size_t) (phases + 1) * 2 * half)
    {
        const double cut = 0.97 / std::max (1.0, step);
        for (int f = 0; f <= phases; ++f)
        {
            double sum = 0; float* o = t.data() + (size_t) f * 2 * half;
            for (int k = 0; k < 2 * half; ++k) { const double d = k - half + 1 - (double) f / phases, w = std::abs (d) >= half ? 0.0 : 0.42 + 0.5 * std::cos (pi * d / half) + 0.08 * std::cos (2 * pi * d / half), v = (std::abs (d) < 1e-9 ? 1.0 : std::sin (pi * d * cut) / (pi * d * cut)) * w; o[k] = (float) v; sum += v; }
            for (int k = 0; k < 2 * half; ++k) o[k] /= (float) sum;
        }
    }
    float operator() (const std::vector<float>& x, double p) const
    {
        const long i = (long) std::floor (p), n = (long) x.size(); const double fr = (p - (double) i) * phases; const int f = std::min ((int) fr, phases - 1); const float m = (float) (fr - f);
        const float *a = t.data() + (size_t) f * 2 * half, *b = a + 2 * half; float s0 = 0, s1 = 0; const long from = i - half + 1;
        if (from >= 0 && from + 2 * half <= n) { const float* q = x.data() + from; for (int k = 0; k < 2 * half; ++k) { s0 += q[k] * a[k]; s1 += q[k] * b[k]; } }
        else for (int k = 0; k < 2 * half; ++k) { const long q = from + k; if (q >= 0 && q < n) { s0 += x[(size_t) q] * a[k]; s1 += x[(size_t) q] * b[k]; } }
        return s0 + (s1 - s0) * m;
    }
};

void resample (const std::vector<float>& in, std::vector<float>& out, double step, int n) { const Sinc s (step); out.resize ((size_t) n); for (int i = 0; i < n; ++i) out[(size_t) i] = s (in, i * step); }

RenderedPad renderPad (const Record& r, const Chop& c, const RenderSettings& s)
{
    RenderedPad out;
    const double factor = beatFactor (r.grid.bpm, s.bpm);        // DAW beats per record beat
    const double bpm = s.bpm * s.speed;
    out.hostBeats = c.beats * factor;
    const double secPerRecBeat = 60.0 / bpm * factor;
    out.length = std::max (64, (int) std::lround (c.beats * secPerRecBeat * s.sampleRate));
    const double b0 = c.startBeat + c.startOffset;
    const int xf = (int) (0.010 * s.sampleRate);                 // loop crossfade
    const int total = out.length + xf;                           // starts xf early
    // time in seconds (0 = chop start) -> position in the record
    auto recPos = [&] (double sec) { return beatPos (r.grid, b0 + sec / secPerRecBeat); };
    const double stretchRatio = r.grid.bpm / (bpm / factor);     // >1 : slower than the record
    double semis = s.semitones;
    if (s.tape) semis -= 12 * std::log2 (stretchRatio);
    const bool direct = (s.tape && std::abs (s.semitones) < 0.01) || (std::abs (stretchRatio - 1) < 0.0015 && std::abs (semis) < 0.01);

    std::array<std::vector<float>, 8> buf; for (auto& b : buf) b.assign ((size_t) total, 0.0f);
    if (direct)
    {
        const Sinc sinc (kRate / s.sampleRate / stretchRatio);
        for (int i = 0; i < total; ++i)
        {
            const double p = recPos ((i - xf) / s.sampleRate);
            for (size_t k = 0; k < 8; ++k) buf[k][(size_t) i] = sinc (r.stems[k / 2][k % 2], p);
        }
    }
    else
    {
        signalsmith::stretch::SignalsmithStretch<float> st (1234);
        st.presetDefault (8, (float) kRate);
        // pitch = stretch a little more or less, then resample: measured far cleaner than shifting inside the stretcher
        const double rk = kRate * std::pow (2.0, semis / 12);
        const int inLat = st.inputLatency(), outLat = st.outputLatency();
        const int n44 = (int) std::ceil (total / s.sampleRate * rk) + 40;
        std::array<std::vector<float>, 8> o; for (auto& v : o) v.assign ((size_t) (outLat + n44), 0.0f);
        const double lead = xf / s.sampleRate;
        auto feed = [&] (long from, long to, std::array<std::vector<float>, 8>& tmp)
        {
            for (size_t k = 0; k < 8; ++k) { tmp[k].resize ((size_t) std::max (0L, to - from)); const auto& src = r.stems[k / 2][k % 2];
                for (long i = from; i < to; ++i) tmp[k][(size_t) (i - from)] = i >= 0 && i < (long) src.size() ? src[(size_t) i] : 0.0f; }
        };
        std::array<std::vector<float>, 8> tmp; std::array<float*, 8> ip, op;
        long inPos = std::lround (recPos (-lead)) + inLat;
        const long pre = st.blockSamples() + st.intervalSamples();
        feed (inPos - pre, inPos, tmp); for (size_t k = 0; k < 8; ++k) ip[k] = tmp[k].data();
        st.seek (ip, (int) pre, kRate / rk / stretchRatio);
        for (int done = 0; done < outLat + n44;)
        {
            const int n = std::min (512, outLat + n44 - done);
            const long to = std::max (inPos, std::lround (recPos ((done + n) / rk - lead)) + (long) inLat);
            feed (inPos, to, tmp);
            for (size_t k = 0; k < 8; ++k) { ip[k] = tmp[k].data(); op[k] = o[k].data() + done; }
            st.process (ip, (int) (to - inPos), op, n);
            inPos = to; done += n;
        }
        const double step = rk / s.sampleRate; const Sinc sinc (step);
        for (size_t k = 0; k < 8; ++k)
        {
            if (std::abs (step - 1) < 1e-9) std::copy_n (o[k].begin() + outLat, total, buf[k].begin());
            else for (int i = 0; i < total; ++i) buf[k][(size_t) i] = sinc (o[k], outLat + i * step);
        }
    }
    for (size_t k = 0; k < 8; ++k)
    {
        auto& d = out.stems[k / 2][k % 2]; d.assign (buf[k].begin() + xf, buf[k].end());
        if (c.reverse) std::reverse (d.begin(), d.end());
        else for (int i = 0; i < xf && i < out.length; ++i) // the end melts into what came just before the start
        {
            const float g = (float) (i + 1) / (float) (xf + 1); auto& v = d[(size_t) (out.length - xf + i)];
            v = v * std::cos (g * 1.5708f) + buf[k][(size_t) i] * std::sin (g * 1.5708f);
        }
        if (c.reverse) for (int i = 0; i < xf && i < out.length; ++i) { const float g = (float) i / (float) xf; d[(size_t) i] *= g; d[(size_t) (out.length - 1 - i)] *= g; }
    }
    return out;
}

int keyShift (const KeyInfo& k, int root, bool minor)
{
    int from = k.root; if (k.minor != minor) from += k.minor ? 3 : 9; // go through the relative key
    int d = ((root - from) % 12 + 12) % 12; return d > 5 ? d - 12 : d;
}

std::vector<DrumHit> findDrumHits (const Record& r, const Chop& c)
{
    std::vector<DrumHit> hits; const double a = beatPos (r.grid, c.startBeat + c.startOffset), b = beatPos (r.grid, c.startBeat + c.startOffset + c.beats);
    const long from = (long) a - 2048, to = (long) b + 2048; const auto& L = r.stems[1][0]; const auto& R = r.stems[1][1];
    std::vector<float> x; for (long i = from; i < to; ++i) x.push_back (i >= 0 && i < (long) L.size() ? 0.5f * (L[(size_t) i] + R[(size_t) i]) : 0.0f);
    constexpr int hop = 256, size = 1024; struct B { int lo, hi, note; float thr; }; static const B bands[] = { { 1, 3, 36, 2.2f }, { 5, 60, 38, 2.0f }, { 160, 340, 42, 1.8f } };
    std::array<std::vector<float>, 3> fl, en; std::array<float, 3> prev {};
    eachFrame (x, size, hop, [&] (int, const std::vector<float>& p) { for (size_t k = 0; k < 3; ++k) { float e = 0; for (int i = bands[k].lo; i <= bands[k].hi; ++i) e += p[(size_t) i]; const float l = std::log (e + 1e-3f); fl[k].push_back (std::max (0.0f, l - prev[k])); prev[k] = l; en[k].push_back (e); } });
    for (size_t k = 0; k < 3; ++k)
    {
        const int n = (int) fl[k].size(); float pk = 1e-6f; for (auto e : en[k]) pk = std::max (pk, e); int last = -100;
        for (int i = 2; i + 3 < n; ++i)
        {
            const float f = fl[k][(size_t) i] + fl[k][(size_t) i - 1]; float e = 0; for (int q = 0; q < 4; ++q) e = std::max (e, en[k][(size_t) (i + q)]);
            const float rel = std::sqrt (e / pk);
            if (f < bands[k].thr || rel < (k == 1 ? 0.22f : 0.14f) || i - last < 12 || fl[k][(size_t) i + 1] > fl[k][(size_t) i]) continue;
            last = i; const double pos = (double) from + i * hop - a; const double beat = pos / (b - a) * c.beats;
            if (beat > -0.06 && beat < c.beats - 0.06) hits.push_back ({ (float) std::max (0.0, beat), bands[k].note, std::clamp (0.35f + 0.65f * rel, 0.0f, 1.0f) });
        }
    }
    return hits;
}

std::vector<MidiNote> chopToMidi (const Models& m, const Record& r, const Chop& c, const std::array<bool, 4>& on, double bpm, double semis)
{
    std::vector<MidiNote> out; const double fac = beatFactor (r.grid.bpm, bpm), total = c.beats * fac;
    const double b0 = c.startBeat + c.startOffset, a = beatPos (r.grid, b0), b = beatPos (r.grid, b0 + c.beats); const int tr = (int) std::lround (semis);
    if (c.kind != 1 && (on[0] || on[2] || on[3]))
    {
        std::vector<float> mono; mono.reserve ((size_t) ((b - a) / 2) + 1); // simple 2:1 decimation with a short low-pass
        static const float h[] = { -0.0318f, 0.0f, 0.2818f, 0.5f, 0.2818f, 0.0f, -0.0318f };
        for (double p = a; p < b; p += 2) { float v = 0; for (int t = -3; t <= 3; ++t) { const long i = (long) p + t; if (i < 0 || i >= (long) r.mix[0].size()) continue; float q = 0; for (size_t k = 0; k < 4; ++k) if (k != 1 && on[k]) q += r.stems[k][0][(size_t) i] + r.stems[k][1][(size_t) i]; v += 0.5f * q * h[t + 3]; } mono.push_back (v); }
        for (auto& n : m.transcribe (mono))
        {
            auto toBeat = [&] (double sec) { const double p = a + sec * kRate; int i = c.startBeat; while (i + 2 < (int) r.grid.beats.size() && r.grid.beats[(size_t) i + 1] <= p) ++i; return (i + (p - r.grid.beats[(size_t) i]) / (r.grid.beats[(size_t) i + 1] - r.grid.beats[(size_t) i]) - b0) * fac; };
            double s = std::max (0.0, toBeat (n.start)), e = std::min (total, toBeat (n.end));
            if (c.reverse) { const double t = s; s = total - e; e = total - t; }
            const int pitch = n.pitch + tr;
            if (e - s > 0.03 && pitch >= 0 && pitch < 128) out.push_back ({ s, e - s, pitch, std::clamp (0.3f + 0.9f * n.velocity, 0.2f, 1.0f), false });
        }
    }
    if (on[1] && r.hasDrums) for (auto& h : findDrumHits (r, c)) { double s = h.beat * fac; if (c.reverse) s = std::max (0.0, total - s - 0.1); out.push_back ({ s, 0.12, h.note, h.velocity, true }); }
    return out;
}
}
