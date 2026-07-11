#pragma once

#include <juce_dsp/juce_dsp.h>
#include "../Parameters.h"

namespace tk84
{
// Settings snapshot, updated once per block from the APVTS by the processor.
struct CompressorSettings
{
    float thresholdDb = -10.0f;   // dBFS, calibrated against detector ref (-18 dBFS = 0 dB det)
    float ratio       = 4.0f;     // params::kLimitRatio means inf:1 (limit)
    float attackMs    = 10.0f;    // 63% definition, spec §3.3
    float releaseMs   = 400.0f;   // ignored when autoRelease
    bool  autoRelease = true;     // dual time-constant program-dependent release
    float scHpfHz     = 0.0f;     // 0 = off
    float linkAmount  = 1.0f;     // 1 = fully linked (max of L/R), 0 = dual mono
};

// Feed-forward stereo VCA compressor sidechain + gain computer (spec §2, §5).
//
// - Hybrid RMS+peak detector, blend tied to the Attack switch (RMS-weighted at
//   slow attacks, peak-weighted at fast attacks). RMS window 5 ms equivalent.
// - Detector reference: 0 dB = -18 dBFS sine RMS (params::kDetectorRefDbFS).
// - Soft knee auto-scaled 6 dB (1.5:1) -> 1 dB (inf:1).
// - One-pole attack / dual-pole release ballistics computed in the log domain.
// - AUTO release: parallel 120 ms / 1.2 s integrators, crest-factor weighted.
// - Attack positions <= 0.1 ms run the sidechain detector at 4x internal rate
//   (engaged automatically from attackMs).
// - Stereo link: composite control voltage = max(L,R) detector at 100 %,
//   per-channel at 0 %, morph in dB domain at 50 %.
// - Max gain reduction clamped to params::kMaxGainReduction (40 dB).
//
// PUBLIC API FROZEN — implementation owns the private section.
class CompressorEngine
{
public:
    CompressorEngine();
    ~CompressorEngine();

    // Allocates for the worst case (maxSampleRate includes any host-side
    // oversampling factor, e.g. 192k * 4). Real-time safe after this call.
    void prepare(double maxSampleRate, int maxBlockSize);

    // Cheap, allocation-free: sets the current effective sample rate and
    // recomputes coefficients. Called from the audio thread on OS changes.
    void setSampleRate(double effectiveSampleRate);

    void reset();

    void setSettings(const CompressorSettings& s);

    // inL/inR: sidechain tap (post input trim, pre-VCA — feed-forward).
    // gainL/gainR out: linear VCA gain per sample (<= 1).
    // grDbOut (may be null): composite post-link gain reduction, positive dB,
    // per sample — feeds the GR meter and the VCA nonlinearity model.
    void process(const float* inL, const float* inR,
                 float* gainL, float* gainR,
                 float* grDbOut, int numSamples);

    // Static transfer curve helper for tests/UI: input level (dBFS, sine RMS)
    // -> steady-state gain reduction in positive dB for the current settings.
    float computeStaticGainReductionDb(float inputDbFS) const;

private:
    // ---- implementation-owned; add whatever members/helpers you need ----
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CompressorEngine)
};
} // namespace tk84
