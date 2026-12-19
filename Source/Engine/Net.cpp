#include "Net.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

#if defined(__APPLE__)
 #define ACCELERATE_NEW_LAPACK 1
 #include <Accelerate/Accelerate.h>
#else
 #include <Eigen/Core>
#endif
#include "signalsmith-linear/fft.h"

#if defined(__APPLE__)
 #include <pthread/qos.h>
#elif defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace faceb
{
void politeThread (bool background) // the DAW's audio always comes first
{
   #if defined(__APPLE__)
    pthread_set_qos_class_self_np (background ? QOS_CLASS_UTILITY : QOS_CLASS_DEFAULT, 0);
   #elif defined(_WIN32)
    SetThreadPriority (GetCurrentThread(), background ? THREAD_PRIORITY_LOWEST : THREAD_PRIORITY_BELOW_NORMAL);
   #else
    (void) background;
   #endif
}
// C = A(m,k) * B(k,n), row major ; transB: B is (n,k)
static void gemm (int m, int n, int k, const float* A, const float* B, float* C, bool transB)
{
   #if defined(__APPLE__)
    cblas_sgemm (CblasRowMajor, CblasNoTrans, transB ? CblasTrans : CblasNoTrans, m, n, k, 1.0f, A, k, B, transB ? k : n, 0.0f, C, n);
   #else
    using M = Eigen::Matrix<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
    Eigen::Map<const M> a (A, m, k);
    Eigen::Map<M> c (C, m, n);
    if (transB) c.noalias() = a * Eigen::Map<const M> (B, n, k).transpose();
    else        c.noalias() = a * Eigen::Map<const M> (B, k, n);
   #endif
}

bool Models::load (const std::string& path)
{
    std::ifstream f (
       #if defined(_WIN32)
        std::filesystem::u8path (path),
       #else
        path,
       #endif
        std::ios::binary);
    char magic[4];
    if (! f.read (magic, 4) || std::memcmp (magic, "FBW1", 4) != 0) return false;
    auto u32 = [&] { uint32_t v = 0; f.read ((char*) &v, 4); return v; };
    const auto count = u32();
    std::map<std::string, Tensor> loaded;
    for (uint32_t i = 0; i < count && f; ++i)
    {
        std::string name (u32(), ' ');
        f.read (name.data(), (std::streamsize) name.size());
        const auto type = u32(), nd = u32();
        Tensor x; size_t total = 1;
        for (uint32_t d = 0; d < nd; ++d) { x.dims.push_back ((int) u32()); total *= (size_t) x.dims.back(); }
        x.data.resize (total);
        if (type == 1)
        {
            const size_t ch = (size_t) x.dims.back();
            std::vector<float> scale (ch); std::vector<int8_t> q (total);
            f.read ((char*) scale.data(), (std::streamsize) ch * 4);
            f.read ((char*) q.data(), (std::streamsize) total);
            for (size_t j = 0; j < total; ++j) x.data[j] = (float) q[j] * scale[j % ch];
        }
        else f.read ((char*) x.data.data(), (std::streamsize) total * 4);
        loaded[name] = std::move (x);
    }
    if (! f || loaded.size() != count) return false;
    tensors = std::move (loaded);
    return true;
}

//==============================================================================
// images are H x W x C, row major
struct Img { int h = 0, w = 0, c = 0; std::vector<float> d; Img() = default; Img (int H, int W, int C) : h (H), w (W), c (C), d ((size_t) H * (size_t) W * (size_t) C) {} };

static Img conv (const Img& x, const Tensor& K, const Tensor& b, int strideH, int strideW, int padT, int padL, int outH, int outW, int dil = 1)
{
    const int kh = K.dims[0], kw = K.dims[1], ci = K.dims[2], co = K.dims[3];
    Img y (outH, outW, co);
    std::vector<float> patch ((size_t) outW * (size_t) (kh * kw * ci));
    for (int r = 0; r < outH; ++r)
    {
        std::fill (patch.begin(), patch.end(), 0.0f);
        for (int a = 0; a < kh; ++a)
        {
            const int sy = r * strideH - padT + a * dil;
            if (sy < 0 || sy >= x.h) continue;
            const float* row = x.d.data() + (size_t) sy * (size_t) (x.w * ci);
            for (int q = 0; q < outW; ++q)
                for (int e = 0; e < kw; ++e)
                {
                    const int sx = q * strideW - padL + e * dil;
                    if (sx >= 0 && sx < x.w)
                        std::memcpy (patch.data() + (size_t) q * (size_t) (kh * kw * ci) + (a * kw + e) * ci, row + sx * ci, sizeof (float) * (size_t) ci);
                }
        }
        float* o = y.d.data() + (size_t) r * (size_t) (outW * co);
        gemm (outW, co, kh * kw * ci, patch.data(), K.data.data(), o, false);
        for (int q = 0; q < outW; ++q) for (int c = 0; c < co; ++c) o[q * co + c] += b.data[(size_t) c];
    }
    return y;
}

static Img deconv2 (const Img& x, const Tensor& K, const Tensor& b) // 5x5, stride 2, SAME
{
    const int kh = K.dims[0], kw = K.dims[1], co = K.dims[2], ci = K.dims[3];
    Img y (x.h * 2, x.w * 2, co);
    std::vector<float> tmp ((size_t) x.w * (size_t) (kh * kw * co));
    for (int r = 0; r < x.h; ++r)
    {
        gemm (x.w, kh * kw * co, ci, x.d.data() + (size_t) r * (size_t) (x.w * ci), K.data.data(), tmp.data(), true);
        for (int a = 0; a < kh; ++a)
        {
            const int oy = r * 2 - 1 + a;
            if (oy < 0 || oy >= y.h) continue;
            float* row = y.d.data() + (size_t) oy * (size_t) (y.w * co);
            for (int q = 0; q < x.w; ++q)
                for (int e = 0; e < kw; ++e)
                {
                    const int ox = q * 2 - 1 + e;
                    if (ox < 0 || ox >= y.w) continue;
                    const float* s = tmp.data() + (size_t) q * (size_t) (kh * kw * co) + (a * kw + e) * co;
                    for (int c = 0; c < co; ++c) row[ox * co + c] += s[c];
                }
        }
    }
    for (size_t i = 0; i < y.d.size(); ++i) y.d[i] += b.data[i % (size_t) co];
    return y;
}

static void norm (Img& x, const Tensor& s, const Tensor& o) { const auto c = (size_t) x.c; for (size_t i = 0; i < x.d.size(); ++i) x.d[i] = x.d[i] * s.data[i % c] + o.data[i % c]; }
static void elu (Img& x) { for (auto& v : x.d) if (v < 0) v = std::expm1 (v); }
static void relu (Img& x) { for (auto& v : x.d) v = std::max (0.0f, v); }
static void sigmoid (Img& x) { for (auto& v : x.d) v = 1.0f / (1.0f + std::exp (-v)); }
static Img concat (const Img& a, const Img& b)
{
    Img y (a.h, a.w, a.c + b.c);
    for (size_t i = 0, n = (size_t) a.h * (size_t) a.w; i < n; ++i)
    {
        std::memcpy (y.d.data() + i * (size_t) y.c, a.d.data() + i * (size_t) a.c, sizeof (float) * (size_t) a.c);
        std::memcpy (y.d.data() + i * (size_t) y.c + a.c, b.d.data() + i * (size_t) b.c, sizeof (float) * (size_t) b.c);
    }
    return y;
}

bool Models::unet (const std::string& s, const std::vector<float>& mag, std::vector<float>& out, const std::function<bool()>& cancel) const
{
    Img h (512, 1024, 2); h.d = mag;
    std::array<Img, 6> skip;
    auto n = [&] (const char* k, int i, const char* e) { return s + "/" + k + std::to_string (i) + "/" + e; };
    for (int j = 0; j < 6; ++j)
    {
        if (cancel && cancel()) return false;
        skip[(size_t) j] = conv (h, t (n ("c", j, "k")), t (n ("c", j, "b")), 2, 2, 1, 1, h.h / 2, h.w / 2);
        if (j == 5) break;
        h = skip[(size_t) j];
        norm (h, t (n ("n", j, "s")), t (n ("n", j, "o"))); elu (h);
    }
    h = std::move (skip[5]);
    for (int j = 0; j < 6; ++j)
    {
        if (cancel && cancel()) return false;
        h = deconv2 (h, t (n ("d", j, "k")), t (n ("d", j, "b")));
        elu (h); norm (h, t (n ("n", 6 + j, "s")), t (n ("n", 6 + j, "o")));
        if (j < 5) h = concat (skip[(size_t) (4 - j)], h);
    }
    h = conv (h, t (n ("c", 6, "k")), t (n ("c", 6, "b")), 1, 1, 3, 3, 512, 1024, 2);
    sigmoid (h);
    out.resize (mag.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = h.d[i] * mag[i];
    return true;
}

bool Models::separate (const Stereo& in, Stems& out, const std::function<bool()>& cancel, std::function<void (float)> progress, bool fullBand, bool background) const
{
    constexpr int N = 4096, hop = 1024, bins = N / 2 + 1, F = 1024, T = 512;
    using C = std::complex<float>;
    const int len = (int) in[0].size();
    const int frames = (len + N + hop - 1) / hop, segs = (frames + T - 1) / T;
    std::vector<float> win (N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * (float) i / N);

    std::array<std::vector<C>, 2> spec;
    {
        signalsmith::linear::RealFFT<float> fft (N);
        std::vector<float> buf (N); std::vector<C> fr (N / 2 + 1);
        for (int c = 0; c < 2; ++c)
        {
            spec[(size_t) c].resize ((size_t) frames * bins);
            for (int f = 0; f < frames; ++f)
            {
                for (int i = 0; i < N; ++i)
                {
                    const int p = f * hop + i - N;
                    buf[(size_t) i] = p >= 0 && p < len ? in[(size_t) c][(size_t) p] * win[(size_t) i] : 0.0f;
                }
                fft.fft (buf.data(), fr.data());
                auto* d = spec[(size_t) c].data() + (size_t) f * bins;
                std::copy (fr.begin(), fr.begin() + N / 2, d);
                d[N / 2] = C (fr[0].imag(), 0.0f); d[0] = C (fr[0].real(), 0.0f); // packed Nyquist
            }
        }
    }

    static const char* names[] = { "vocals", "drums", "bass", "other" };
    std::array<std::vector<float>, 4> est; // frames*F*2
    for (auto& e : est) e.assign ((size_t) (segs * T) * F * 2, 0.0f);
    std::atomic<int> next { 0 }, done { 0 };
    const int jobs = segs * 4;
    auto worker = [&]
    {
        politeThread (background);
        std::vector<float> mag ((size_t) T * F * 2), o;
        for (int j; (j = next++) < jobs;)
        {
            if (cancel && cancel()) return;
            const int seg = j / 4, st = j % 4;
            std::fill (mag.begin(), mag.end(), 0.0f);
            for (int f = 0; f < T && seg * T + f < frames; ++f)
                for (int b = 0; b < F; ++b) for (int c = 0; c < 2; ++c)
                    mag[(size_t) ((f * F + b) * 2 + c)] = std::abs (spec[(size_t) c][(size_t) (seg * T + f) * bins + (size_t) b]);
            if (! unet (names[st], mag, o, cancel)) return;
            std::copy (o.begin(), o.end(), est[(size_t) st].begin() + (std::ptrdiff_t) ((size_t) (seg * T) * F * 2));
            ++done;
            if (progress) progress ((float) done.load() / (float) jobs);
        }
    };
    {
        std::vector<std::thread> pool;
        const int nThreads = background ? std::clamp ((int) std::thread::hardware_concurrency() / 4, 1, 2) : std::clamp ((int) std::thread::hardware_concurrency() / 2, 1, 4);
        for (int i = 1; i < nThreads; ++i) pool.emplace_back (worker);
        worker();
        for (auto& th : pool) th.join();
    }
    if (cancel && cancel()) return false;

    // soft masks, then back to audio
    auto render = [&] (int st)
    {
        politeThread (background);
        signalsmith::linear::RealFFT<float> fft (N);
        std::vector<float> buf (N); std::vector<C> fr (N / 2 + 1);
        for (int c = 0; c < 2; ++c)
        {
            std::vector<float> y ((size_t) (frames * hop + N), 0.0f);
            for (int f = 0; f < frames; ++f)
            {
                float top = 0; const C* s = spec[(size_t) c].data() + (size_t) f * bins;
                for (int b = 0; b < F; ++b)
                {
                    const size_t ix = ((size_t) f * F + (size_t) b) * 2 + (size_t) c;
                    float sum = 1e-10f, me = 0;
                    for (int k = 0; k < 4; ++k) { const float v = est[(size_t) k][ix] * est[(size_t) k][ix]; sum += v; if (k == st) me = v; }
                    const float m = (me + 0.25e-10f) / sum;
                    fr[(size_t) b] = s[b] * m;
                    if (b >= F - 160) top += m / 160.0f;
                }
                // above 11 kHz the network is blind: share the air using the top of its range
                for (int b = F; b < N / 2; ++b) fr[(size_t) b] = fullBand ? s[b] * top : C();
                fr[0] = C (fr[0].real(), fullBand ? s[N / 2].real() * top : 0.0f);
                fft.ifft (fr.data(), buf.data());
                for (int i = 0; i < N; ++i) y[(size_t) (f * hop + i)] += buf[(size_t) i] * win[(size_t) i] * (2.0f / 3.0f / N);
            }
            out[(size_t) st][(size_t) c].assign (y.begin() + N, y.begin() + N + len);
        }
    };
    std::vector<std::thread> pool;
    for (int st = 0; st < 4; ++st) pool.emplace_back (render, st);
    for (auto& th : pool) th.join();
    return true;
}

//==============================================================================
static constexpr int bpLen = 43844, bpFrames = 172;

void Models::pitchNet (const float* window, std::vector<float>& notesOut, std::vector<float>& onsetsOut) const
{
    const auto &A = t ("bp/cqA").data, &B = t ("bp/cqB").data, &lp = t ("bp/lp").data, &L = t ("bp/len").data;
    std::vector<float> x (window, window + bpLen), full ((size_t) bpFrames * 324);
    for (int oct = 0, hop = 256; oct < 9; ++oct, hop /= 2)
    {
        const int n = (int) x.size();
        std::vector<float> p ((size_t) n + 256); // reflect padding
        for (int i = 0; i < 128; ++i) { p[(size_t) i] = x[(size_t) (128 - i)]; p[(size_t) (n + 128 + i)] = x[(size_t) (n - 2 - i)]; }
        std::copy (x.begin(), x.end(), p.begin() + 128);
        for (int f = 0; f < bpFrames; ++f)
        {
            if (f * hop + 256 > (int) p.size()) break;
            const float* s = p.data() + f * hop;
            for (int k = 0; k < 36; ++k)
            {
                float re = 0, im = 0; const float *a = A.data() + k * 256, *b = B.data() + k * 256;
                for (int i = 0; i < 256; ++i) { re += s[i] * a[i]; im += s[i] * b[i]; }
                full[(size_t) (f * 324 + (8 - oct) * 36 + k)] = re * re + im * im;
            }
        }
        if (oct == 8) break;
        std::vector<float> q ((size_t) n + 254, 0.0f); std::copy (x.begin(), x.end(), q.begin() + 127);
        std::vector<float> d ((size_t) ((n + 254 - 256) / 2 + 1));
        for (size_t i = 0; i < d.size(); ++i) { float v = 0; for (size_t k = 0; k < 256; ++k) v += q[i * 2 + k] * lp[k]; d[i] = v; }
        x = std::move (d);
    }
    std::vector<float> cq ((size_t) bpFrames * 309);
    float lo = 1e9f, hi = -1e9f;
    for (int f = 0; f < bpFrames; ++f) for (int k = 0; k < 309; ++k)
    {
        const float v = 10.0f * std::log10 (full[(size_t) (f * 324 + 15 + k)] * L[(size_t) k] * L[(size_t) k] + 1e-10f);
        cq[(size_t) (f * 309 + k)] = v; lo = std::min (lo, v); hi = std::max (hi, v);
    }
    static const int shift[] = { -36, 0, 36, 57, 72, 84, 93, 101 };
    const float off = -0.8769183158874512f, gain = 2.480741024017334f;
    Img h (bpFrames, 264, 8);
    for (int f = 0; f < bpFrames; ++f) for (int k = 0; k < 264; ++k) for (int c = 0; c < 8; ++c)
    {
        const int s = k + shift[c];
        h.d[(size_t) ((f * 264 + k) * 8 + c)] = s >= 0 && s < 309 ? (hi > lo ? (cq[(size_t) (f * 309 + s)] - lo) / (hi - lo) : 0.0f) * gain + off : 0.0f;
    }
    Img a = conv (h, t ("bp/a/k"), t ("bp/a/b"), 1, 3, 2, 1, bpFrames, 88); relu (a);
    Img b = conv (h, t ("bp/b/k"), t ("bp/b/b"), 1, 1, 1, 19, bpFrames, 264); relu (b);
    Img contour = conv (b, t ("bp/contour/k"), t ("bp/contour/b"), 1, 1, 2, 2, bpFrames, 264); sigmoid (contour);
    Img c = conv (contour, t ("bp/c/k"), t ("bp/c/b"), 1, 3, 3, 2, bpFrames, 88); relu (c);
    Img note = conv (c, t ("bp/note/k"), t ("bp/note/b"), 1, 1, 3, 1, bpFrames, 88); sigmoid (note);
    Img onset = conv (concat (note, a), t ("bp/onset/k"), t ("bp/onset/b"), 1, 1, 1, 1, bpFrames, 88); sigmoid (onset);
    notesOut = std::move (note.d); onsetsOut = std::move (onset.d);
}

std::vector<Note> Models::transcribe (const std::vector<float>& mono, float minNoteSeconds) const
{
    constexpr int overlap = 30 * 256, step = bpLen - overlap, P = 88;
    constexpr float frameSec = 256.0f / 22050.0f;
    std::vector<Note> result;
    const int len = (int) mono.size(), nF = len / 256 + 1;
    if (len < 512) return result;
    float peak = 0; for (auto v : mono) peak = std::max (peak, std::abs (v));
    if (peak < 1e-3f) return result;
    std::vector<float> fr ((size_t) (nF * P), 0.0f), on ((size_t) (nF * P), 0.0f);
    std::vector<float> w ((size_t) bpLen), n, o;
    for (int start = -overlap / 2; start < len; start += step)
    {
        for (int i = 0; i < bpLen; ++i) { const int p = start + i; w[(size_t) i] = p >= 0 && p < len ? mono[(size_t) p] : 0.0f; }
        pitchNet (w.data(), n, o);
        for (int g = 0; g < nF; ++g)
        {
            const int pos = g * 256 - start;
            if (pos < overlap / 2 || pos >= overlap / 2 + step) continue;
            const int f = std::min (bpFrames - 1, (pos + 128) / 256);
            std::copy_n (n.begin() + f * P, P, fr.begin() + g * P);
            std::copy_n (o.begin() + f * P, P, on.begin() + g * P);
        }
    }
    // note creation, after Basic Pitch's own post-processing
    const float onThr = 0.5f, frThr = 0.3f; const int tol = 11, minLen = std::max (3, (int) (minNoteSeconds / frameSec));
    float maxOn = 0, maxD = 0; for (auto v : on) maxOn = std::max (maxOn, v);
    std::vector<float> diff (fr.size(), 0.0f);
    for (int f = 2; f < nF; ++f) for (int p = 0; p < P; ++p)
    {
        const float v = fr[(size_t) (f * P + p)], d = std::max (0.0f, std::min (v - fr[(size_t) ((f - 1) * P + p)], v - fr[(size_t) ((f - 2) * P + p)]));
        diff[(size_t) (f * P + p)] = d; maxD = std::max (maxD, d);
    }
    if (maxD > 0) for (size_t i = 0; i < on.size(); ++i) on[i] = std::max (on[i], diff[i] * maxOn / maxD);
    auto rem = fr;
    auto R = [&] (int f, int p) -> float& { return rem[(size_t) (f * P + p)]; };
    auto wipe = [&] (int f, int p) { R (f, p) = 0; if (p < P - 1) R (f, p + 1) = 0; if (p > 0) R (f, p - 1) = 0; };
    auto add = [&] (int s, int e, int p)
    {
        float amp = 0; for (int f = s; f < e; ++f) amp += fr[(size_t) (f * P + p)];
        result.push_back ({ (float) s * frameSec, (float) e * frameSec, p + 21, amp / (float) (e - s) });
    };
    for (int f = nF - 2; f >= 0; --f) for (int p = P - 1; p >= 0; --p)
    {
        const float v = on[(size_t) (f * P + p)];
        const float prev = f > 0 ? on[(size_t) ((f - 1) * P + p)] : 0.0f;
        if (v < onThr || v <= prev || v <= on[(size_t) ((f + 1) * P + p)]) continue;
        int i = f + 1, k = 0;
        while (i < nF - 1 && k < tol) { k = R (i, p) < frThr ? k + 1 : 0; ++i; }
        i -= k;
        if (i - f <= minLen) continue;
        for (int q = f; q < i; ++q) wipe (q, p);
        add (f, i, p);
    }
    std::vector<std::pair<float, int>> seeds;
    for (int i = 0; i < (int) rem.size(); ++i) if (rem[(size_t) i] > frThr) seeds.push_back ({ rem[(size_t) i], i });
    std::sort (seeds.rbegin(), seeds.rend());
    for (auto& s : seeds)
    {
        const int mid = s.second / P, p = s.second % P;
        if (R (mid, p) <= frThr) continue;
        R (mid, p) = 0;
        int i = mid + 1, k = 0;
        for (; i < nF - 1 && k < tol; ++i) { k = R (i, p) < frThr ? k + 1 : 0; wipe (i, p); }
        const int e = i - 1 - k;
        for (i = mid - 1, k = 0; i > 0 && k < tol; --i) { k = R (i, p) < frThr ? k + 1 : 0; wipe (i, p); }
        const int b = i + 1 + k;
        if (e - b > minLen) add (b, e, p);
    }
    std::sort (result.begin(), result.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return result;
}
}
