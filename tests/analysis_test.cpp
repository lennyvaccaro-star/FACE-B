#include "../Source/Engine/Analysis.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
using namespace faceb;
static double now() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void wav (std::string p, const std::vector<float>& l, const std::vector<float>& r, int sr) { std::ofstream f (p, std::ios::binary); uint32_t n = (uint32_t) l.size() * 8; auto u4 = [&] (uint32_t v) { f.write ((char*) &v, 4); }; auto u2 = [&] (uint16_t v) { f.write ((char*) &v, 2); }; f << "RIFF"; u4 (36 + n); f << "WAVEfmt "; u4 (16); u2 (3); u2 (2); u4 ((uint32_t) sr); u4 ((uint32_t) sr * 8); u2 (8); u2 (32); f << "data"; u4 (n); for (size_t i = 0; i < l.size(); ++i) { f.write ((char*) &l[i], 4); f.write ((char*) &r[i], 4); } }
int main (int, char** a)
{
    Models m; m.load (a[1]); std::ifstream f (a[2], std::ios::binary | std::ios::ate); std::vector<float> x ((size_t) f.tellg() / 4); f.seekg (0); f.read ((char*) x.data(), (std::streamsize) x.size() * 4);
    Stereo tr; for (size_t i = 0; i < x.size(); ++i) tr[i % 2].push_back (x[i]);
    std::mt19937 rng (5); const double st = pickExcerpt (tr, 36, rng); Record r; const auto o = (size_t) (st * kRate), n = std::min (tr[0].size() - o, (size_t) (36 * kRate));
    for (size_t c = 0; c < 2; ++c) r.mix[c].assign (tr[c].begin() + (long) o, tr[c].begin() + (long) (o + n));
    double t = now(); r.grid = findGrid (r.mix); const double tg = now() - t; t = now(); m.separate (r.mix, r.stems); const double ts = now() - t;
    findDownbeat (r.grid, r.stems); r.key = findKey (r.stems); chopRecord (r, rng);
    printf ("start %.0fs bpm %.2f conf %.2f beats %zu down %d key %s (%.0f cents, %.2f) drums %d | grid %.2fs stems %.1fs\n", st, r.grid.bpm, r.grid.confidence, r.grid.beats.size(), r.grid.downbeat, r.key.name().c_str(), r.key.cents, r.key.confidence, r.hasDrums, tg, ts);
    const double target = a[4] ? atof (a[4]) : 90; t = now();
    for (int p = 0; p < 7; ++p)
    {
        auto& c = r.chops[(size_t) p]; RenderSettings s; s.bpm = target; s.sampleRate = 48000; auto q = renderPad (r, c, s); std::vector<float> l, rr; for (int rep = 0; rep < 2; ++rep) for (size_t i = 0; i < (size_t) q.length; ++i) { float u = 0, v = 0; for (size_t k = 0; k < 4; ++k) if (c.kind != 1 || k == 1) { u += q.stems[k][0][i]; v += q.stems[k][1][i]; } l.push_back (u); rr.push_back (v); }
        float jump = 0; const size_t e = (size_t) q.length; jump = std::abs (l[e] - l[e - 1]); double rms = 0; for (auto v : l) rms += v * v;
        wav (std::string (a[3]) + "_pad" + std::to_string (p + 1) + ".wav", l, rr, 48000);
        auto midi = chopToMidi (m, r, c, { c.kind != 1, true, c.kind != 1, c.kind != 1 }, target, 0); int dr = 0; for (auto& z : midi) dr += z.drum;
        printf ("  pad %d beat %d+%.1f len %.0f host %.1f vox %d rev %d rms %.3f seam %.4f midi %zu (%d drums)\n", p + 1, c.startBeat, c.startOffset, c.beats, q.hostBeats, c.vox, c.reverse, std::sqrt (rms / l.size()), jump, midi.size(), dr);
    }
    printf ("  render+midi %.1fs\n", now() - t);
}
