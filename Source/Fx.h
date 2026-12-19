#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>

// Output colour: tone tilt, vinyl dust, and the "slowed" haze. Used live and for exported WAVs.
struct FxChain
{
    void prepare (double rate)
    {
        sr = rate; toneNow = 99; reverb.reset(); reverb.setSampleRate (rate); juce::Reverb::Parameters p; p.roomSize = 0.78f; p.damping = 0.55f; p.width = 1.0f; p.wetLevel = 0.30f; p.dryLevel = 0.0f; reverb.setParameters (p);
        for (auto* f : { &low, &high }) for (auto& x : *f) { x.coefficients = new juce::dsp::IIR::Coefficients<float> (1.0f, 0.0f, 1.0f, 0.0f); x.reset(); }
        for (auto& w : wow) w.assign ((size_t) (rate * 0.03) + 8, 0.0f);
        wowPos = 0; slow.reset (rate, 0.08); dust.reset (rate, 0.08); pop = popLp = 0; hiss = {}; lp = {}; phase = 0;
        wet.setSize (2, 8192);
    }
    void process (juce::AudioBuffer<float>& b, int start, int n, float tone, float dustTarget, bool slowed, bool playing)
    {
        while (n > 8192) { process (b, start, 8192, tone, dustTarget, slowed, playing); start += 8192; n -= 8192; }
        if (std::abs (tone - toneNow) > 0.004f)
        {
            toneNow = std::abs (toneNow) > 2 ? tone : toneNow + (tone - toneNow) * 0.4f;
            auto l = juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (sr, 320.0f, 0.6f, juce::Decibels::decibelsToGain (-9.0f * toneNow));
            auto h = juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (sr, 2600.0f, 0.6f, juce::Decibels::decibelsToGain (toneNow < 0 ? 16.0f * toneNow : 8.0f * toneNow));
            for (auto& f : low) *f.coefficients = l; for (auto& f : high) *f.coefficients = h;
        }
        if (std::abs (toneNow) > 0.01f) for (int c = 0; c < 2; ++c) { auto* d = b.getWritePointer (c, start); for (int i = 0; i < n; ++i) d[i] = high[(size_t) c].processSample (low[(size_t) c].processSample (d[i])); }
        slow.setTargetValue (slowed ? 1.0f : 0.0f); dust.setTargetValue (dustTarget);
        auto *L = b.getWritePointer (0, start), *R = b.getWritePointer (1, start);
        const bool doDust = dust.getTargetValue() > 0.001f || dust.isSmoothing(), doSlow = slow.getTargetValue() > 0 || slow.isSmoothing() || tail > 0;
        const int size = (int) wow[0].size(); const float k = 1.0f - std::exp (-6.2832f * 5200.0f / (float) sr);
        for (int i = 0; i < n; ++i)
        {
            // pitch drift of a warped record ; the delay line always runs so switching on is click free
            const float a = dust.getNextValue(); phase += 1.0 / sr; if (phase > 1800) phase -= 1800;
            wow[0][(size_t) wowPos] = L[i]; wow[1][(size_t) wowPos] = R[i];
            if (doDust)
            {
                const float del = a * (float) (sr * (0.0021 + 0.0016 * std::sin (6.2832 * 0.5556 * phase) + 0.00022 * std::sin (6.2832 * 5.1 * phase)));
                float q = (float) wowPos - del; if (q < 0) q += (float) size; const int j = (int) q; const float f = q - (float) j; const auto j1 = (size_t) ((j + 1) % size);
                L[i] = wow[0][(size_t) j] * (1 - f) + wow[0][j1] * f; R[i] = wow[1][(size_t) j] * (1 - f) + wow[1][j1] * f;
                if (playing)
                {
                    if (rnd.nextFloat() < a * 14.0f / (float) sr) pop += (rnd.nextBool() ? 1.0f : -1.0f) * (0.05f + 0.30f * std::pow (rnd.nextFloat(), 5.0f));
                    if (rnd.nextFloat() < a * 190.0f / (float) sr) pop += (rnd.nextFloat() - 0.5f) * 0.035f;
                }
                pop *= 0.72f; popLp += 0.45f * (pop - popLp);
                for (size_t c = 0; c < 2; ++c) { const float w = rnd.nextFloat() - 0.5f; hiss[c] += 0.35f * (w - hiss[c]); }
                const float g = a * (playing ? 0.011f : 0.0f);
                L[i] += popLp * a * 0.8f + hiss[0] * g; R[i] += popLp * a * 0.65f + hiss[1] * g;
            }
            if (++wowPos >= size) wowPos = 0;
        }
        if (doSlow)
        {
            tail = slowed ? (int) (sr * 3) : juce::jmax (0, tail - n);
            for (int i = 0; i < n; ++i)
            {
                const float s = slow.getNextValue(); lp[0] += k * (L[i] - lp[0]); lp[1] += k * (R[i] - lp[1]);
                wet.setSample (0, i, L[i] * s); wet.setSample (1, i, R[i] * s);
                L[i] += s * 0.75f * (lp[0] - L[i]); R[i] += s * 0.75f * (lp[1] - R[i]);
            }
            reverb.processStereo (wet.getWritePointer (0), wet.getWritePointer (1), n);
            b.addFrom (0, start, wet, 0, 0, n); b.addFrom (1, start, wet, 1, 0, n);
        }
    }
    double sr = 44100;
private:
    std::array<juce::dsp::IIR::Filter<float>, 2> low, high; float toneNow = 99;
    juce::Reverb reverb; juce::AudioBuffer<float> wet; juce::SmoothedValue<float> slow, dust; int tail = 0;
    std::array<std::vector<float>, 2> wow; int wowPos = 0; double phase = 0; float pop = 0, popLp = 0; std::array<float, 2> hiss {}, lp {}; juce::Random rnd;
};
