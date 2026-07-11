#pragma once

#include <juce_dsp/juce_dsp.h>
#include <atomic>

namespace tk84
{
// Audio-thread -> GUI telemetry. Audio writes once per block; GUI timer reads.
struct MeterTelemetry
{
    std::atomic<float> grDb      { 0.0f };   // ballistic GR ladder value (positive dB)
    std::atomic<float> grPeakDb  { 0.0f };   // held peak (0 when disabled/expired)
    std::atomic<float> vuDbL     { -20.0f }; // needle position, VU dB (0 = 0 VU)
    std::atomic<float> vuDbR     { -20.0f };
    std::atomic<bool>  peakL     { false };  // true-peak LED (-0.3 dBFS, 2 s hold)
    std::atomic<bool>  peakR     { false };
};

// 12-segment LED GR ladder ballistics (spec §4.1):
// attack instantaneous (sample-accurate peak GR within the block),
// release 300 ms per 10 dB fallback, top-segment peak hold 1.5 s (defeatable).
// PUBLIC API FROZEN — implementation owns the private section.
class GRMeterBallistics
{
public:
    GRMeterBallistics();
    ~GRMeterBallistics();

    void prepare(double maxSampleRate);
    void setSampleRate(double effectiveSampleRate); // GR runs in the OS domain
    void reset();
    void setPeakHoldEnabled(bool enabled);

    void process(const float* grDb, int numSamples); // per-sample positive dB

    float currentDb() const;   // ballistic ladder value
    float peakHoldDb() const;  // 0 when disabled or expired

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GRMeterBallistics)
};

// Illuminated stereo VU (spec §4.2): true VU per ANSI C16.5 — 300 ms
// integration, 99 % deflection at 300 ms, <= 1.5 % overshoot (2nd-order
// underdamped meter model). Reference switchable (0 VU = -20/-18/-14 dBFS).
// Range -20..+3 VU. Per-channel true-peak LED at -0.3 dBFS with 2 s hold.
// Runs at the base (host) sample rate on the post-output-gain signal.
// PUBLIC API FROZEN — implementation owns the private section.
class VUMeterBallistics
{
public:
    VUMeterBallistics();
    ~VUMeterBallistics();

    void prepare(double sampleRate);
    void reset();
    void setReferenceDbFS(float refDbFS);

    void process(const float* postL, const float* postR, int numSamples);

    float vuDbL() const;      // needle position in VU dB
    float vuDbR() const;
    bool  peakLedL() const;
    bool  peakLedR() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VUMeterBallistics)
};
} // namespace tk84
