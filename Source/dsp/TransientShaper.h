#pragma once

#include <juce_dsp/juce_dsp.h>

namespace tk84
{
struct TransientSettings
{
    float levelDb    = 0.0f;  // -12..+12 dB applied to the isolated transient component
    float intensity  = 0.5f;  // 0..1 — maps detector windows & crest-slope gate (spec §3.6)
    float linkAmount = 1.0f;  // follows Stereo Link; linked detection preserves imaging
};

// Post-compressor transient processor (spec §6).
//
// - Dual envelope-follower differential: fast follower 0.1–2 ms attack and
//   slow follower 20–80 ms attack, both mapped from Intensity.
// - Level-independent onset detection (slope/differential based): identical
//   response at any input level.
// - Sustain passes at unity; only the transient differential is gained.
// - Smooth multiplicative gain envelope, zero added latency, no lookahead.
// - Soft-saturating ceiling at +6 dBFS internal (clip safety for boosts).
// - At levelDb == 0 the stage must be mathematically transparent (unity gain,
//   bit-exact pass-through).
//
// PUBLIC API FROZEN — implementation owns the private section.
class TransientShaper
{
public:
    TransientShaper();
    ~TransientShaper();

    void prepare(double maxSampleRate, int maxBlockSize); // worst-case alloc
    void setSampleRate(double effectiveSampleRate);       // cheap, RT-safe
    void reset();
    void setSettings(const TransientSettings& s);

    void process(float* left, float* right, int numSamples); // in-place

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransientShaper)
};
} // namespace tk84
