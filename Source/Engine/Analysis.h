#pragma once
// Listening part of FACE B: finds the beat, the bars, the key and the chops.
#include "Net.h"
#include <cstdint>
#include <random>
#include <string>

namespace faceb
{
constexpr double kRate = 44100.0;
constexpr int numPads = 7;

struct Grid
{
    std::vector<double> beats;   // sample positions (44.1 kHz) of every beat
    int downbeat = 0;            // index of the first beat that starts a bar
    double bpm = 90.0;
    float confidence = 0;        // how clear the pulse is
};

struct KeyInfo { int root = 0; bool minor = false; float confidence = 0; float cents = 0; std::string name() const; };

struct Chop
{
    int startBeat = 0;           // index in Grid::beats
    double startOffset = 0;      // extra fraction of a beat
    double beats = 4;            // length in record beats
    int kind = 0;                // 0 loop, 1 drums, 2 wild
    bool vox = false, reverse = false;
};

struct Record                     // everything known about the excerpt on the platter
{
    Stereo mix; Stems stems; Grid grid; KeyInfo key;
    std::array<Chop, numPads> chops;
    bool hasDrums = false;
    std::vector<float> overview; // 600 peaks
};

// picks the start (seconds) of a good excerpt in a whole track
double pickExcerpt (const Stereo& track, double seconds, std::mt19937& rng);
Grid findGrid (const Stereo& x);
void findDownbeat (Grid& g, const Stems& s);
KeyInfo findKey (const Stems& s);
void chopRecord (Record& r, std::mt19937& rng);
void rechop (Record& r, int pad, std::mt19937& rng);

struct RenderSettings
{
    double bpm = 90;             // tempo to play at
    double sampleRate = 44100;
    double semitones = 0;
    bool tape = false;
    double speed = 1.0;          // extra slow-down, only used when not following the DAW
    bool operator== (const RenderSettings& o) const { return bpm == o.bpm && sampleRate == o.sampleRate && semitones == o.semitones && tape == o.tape && speed == o.speed; }
};

struct RenderedPad               // the four stems, stretched, ready to loop
{
    Stems stems;
    int length = 0;
    double hostBeats = 4;
};

// how many DAW beats one record beat is worth (0.5, 1 or 2), to keep stretching gentle
double beatFactor (double recordBpm, double targetBpm);
double stretchNeeded (double recordBpm, double targetBpm); // 1 = none, 1.1 = 10 %
void resample (const std::vector<float>& in, std::vector<float>& out, double step, int length);
RenderedPad renderPad (const Record& r, const Chop& c, const RenderSettings& s);

struct DrumHit { float beat; int note; float velocity; };
std::vector<DrumHit> findDrumHits (const Record& r, const Chop& c);
struct MidiNote { double start, length; int pitch; float velocity; bool drum; }; // in DAW beats
std::vector<MidiNote> chopToMidi (const Models& m, const Record& r, const Chop& c, const std::array<bool, 4>& audible, double targetBpm, double semitones);

int keyShift (const KeyInfo& from, int targetRoot, bool targetMinor); // -6..+5 semitones
}
