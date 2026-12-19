#pragma once
// Tiny neural-network runtime for FACE B: stem separation (Spleeter 4 stems) and
// audio-to-MIDI (Basic Pitch). No JUCE in here so it can be tested on its own.
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace faceb
{
struct Tensor { std::vector<int> dims; std::vector<float> data; };
using Stereo = std::array<std::vector<float>, 2>;
using Stems  = std::array<Stereo, 4>; // vocals, drums, bass, music

struct Note { float start, end; int pitch; float velocity; }; // seconds

void politeThread (bool background);

class Models
{
public:
    bool load (const std::string& path);
    bool isLoaded() const { return ! tensors.empty(); }

    // 44.1 kHz stereo in. The four stems always add back up to the input.
    // progress gets 0..1 ; returns false if cancelled
    bool separate (const Stereo& in, Stems& out, const std::function<bool()>& cancel = {},
                   std::function<void (float)> progress = {}, bool fullBand = true, bool background = false) const;

    // 22.05 kHz mono in
    std::vector<Note> transcribe (const std::vector<float>& mono, float minNoteSeconds = 0.09f) const;

    // raw network pass on one 43844-sample window (exposed for tests)
    void pitchNet (const float* window, std::vector<float>& notes, std::vector<float>& onsets) const;

private:
    const Tensor& t (const std::string& n) const { return tensors.at (n); }
    bool unet (const std::string& stem, const std::vector<float>& mag, std::vector<float>& out, const std::function<bool()>& cancel) const;
    std::map<std::string, Tensor> tensors;
};
}
