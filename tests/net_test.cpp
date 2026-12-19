// Checks the C++ networks against reference outputs (TensorFlow / ONNX Runtime).
#include "../Source/Engine/Net.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
using namespace faceb;
static std::vector<float> rd (std::string p) { std::ifstream f (p, std::ios::binary | std::ios::ate); std::vector<float> v ((size_t) f.tellg() / 4); f.seekg (0); f.read ((char*) v.data(), (std::streamsize) v.size() * 4); return v; }
int main (int, char** a)
{
    Models m; if (! m.load (a[1])) { puts ("load failed"); return 1; }
    const std::string r = a[2]; bool ok = true;
    auto x = rd (r + "/ex.f32"); Stereo in; for (size_t i = 0; i < x.size(); ++i) in[i % 2].push_back (x[i]);
    Stems s; auto t0 = std::chrono::steady_clock::now();
    m.separate (in, s, nullptr, {}, false);
    printf ("separate: %.2fs for %.1fs of audio\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(), in[0].size() / 44100.0);
    for (int k = 0; k < 4; ++k)
    {
        auto y = rd (r + "/stem" + std::to_string (k) + ".f32"); double e = 0, p = 0;
        for (size_t i = 0; i < y.size(); ++i) { double d = y[i] - s[(size_t) k][i % 2][i / 2]; e += d * d; p += y[i] * y[i]; }
        const double snr = 10 * std::log10 (p / e); ok &= snr > 25; printf ("stem %d: %.1f dB match\n", k, snr);
    }
    m.separate (in, s); double worst = 0;
    for (size_t i = 0; i < in[0].size(); ++i) worst = std::max (worst, (double) std::abs (in[0][i] - s[0][0][i] - s[1][0][i] - s[2][0][i] - s[3][0][i]));
    printf ("sum of stems vs input, worst error: %g\n", worst); ok &= worst < 1e-3;
    auto w = rd (r + "/bp_in.f32"); std::vector<float> n, o; m.pitchNet (w.data(), n, o);
    auto rn = rd (r + "/bp_1.f32"), ro = rd (r + "/bp_2.f32"); double en = 0, eo = 0;
    for (size_t i = 0; i < n.size(); ++i) { en = std::max (en, (double) std::abs (n[i] - rn[i])); eo = std::max (eo, (double) std::abs (o[i] - ro[i])); }
    printf ("pitch net max error: notes %g onsets %g\n", en, eo); ok &= en < 1e-2 && eo < 1e-2;
    printf ("%zu notes\n", m.transcribe (w).size());
    puts (ok ? "OK" : "FAILED"); return ok ? 0 : 1;
}
