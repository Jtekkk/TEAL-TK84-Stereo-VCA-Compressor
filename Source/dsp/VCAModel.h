#pragma once

#include <juce_dsp/juce_dsp.h>

namespace tk84
{
// THAT-2181-class VCA gain-cell colour model (spec §5.1, §7).
//
// - Level-dependent low-order odd harmonics under gain reduction:
//   THD <= 0.05 % (predominantly 3rd harmonic) at 10 dB GR, 1 kHz, at the
//   calibrated working point (-18 dBFS sine).
// - No gain reduction -> vanishing distortion; Clean mode -> bit-exact
//   pass-through (THD+N < 0.0001 % end to end).
// - Must not alter perceived level (gain-compensated nonlinearity).
//
// PUBLIC API FROZEN — implementation owns the private section.
class VCAModel
{
public:
    VCAModel();
    ~VCAModel();

    void prepare(double maxSampleRate);
    void setSampleRate(double effectiveSampleRate);
    void reset();
    void setClean(bool cleanMode);

    // grDb: composite gain reduction per sample (positive dB) from the
    // compressor engine — drives the level-dependent harmonic amount.
    void process(float* left, float* right, const float* grDb, int numSamples);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VCAModel)
};
} // namespace tk84
