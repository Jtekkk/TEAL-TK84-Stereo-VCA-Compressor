// MeterBallistics.cpp — GR LED-ladder ballistics (spec §4.1) and ANSI C16.5
// VU meter ballistics + true-peak LEDs (spec §4.2). Agent D3.
//
// RT-safety: prepare() may compute/reset; setters and process() perform no
// allocation, locking or exceptions. All ballistic state is double precision.

#include "MeterBallistics.h"

#include <algorithm>
#include <cmath>

namespace tk84
{
//==============================================================================
// GRMeterBallistics — 12-segment LED ladder (spec §4.1)
//
//  * Attack: instantaneous — sample-accurate peak GR (jump to any higher value).
//  * Release: 300 ms per 10 dB fallback = constant-rate 33.333 dB/s decay
//    toward the instantaneous signal (never below it).
//  * Peak hold: maximum GR, held 1.5 s, then released at the same 33.333 dB/s
//    (never below the live ballistic value). Defeatable.
//
//  Runs in the oversampled domain: setSampleRate() may be called with up to
//  192 kHz * 4. Hold time is tracked in SECONDS and decremented by 1/fs per
//  sample, so timing stays exact across rate changes.
//==============================================================================

namespace
{
    constexpr double kGrReleaseDbPerSec = 10.0 / 0.3; // 33.333... dB/s (spec §4.1)
    constexpr double kGrPeakHoldSecs    = 1.5;
}

struct GRMeterBallistics::Impl
{
    double dt      = 1.0 / 44100.0;                  // seconds per sample
    double relStep = kGrReleaseDbPerSec / 44100.0;   // dB per sample

    double current       = 0.0;  // ballistic ladder value (positive dB)
    double peak          = 0.0;  // held peak (positive dB)
    double holdRemainSec = 0.0;  // remaining hold time in seconds
    bool   holdEnabled   = true;

    void setRate (double sampleRate) noexcept
    {
        const double sr = std::max (1.0, sampleRate);
        dt      = 1.0 / sr;
        relStep = kGrReleaseDbPerSec * dt;
    }

    void reset() noexcept
    {
        current = peak = holdRemainSec = 0.0;
    }
};

GRMeterBallistics::GRMeterBallistics() : impl (std::make_unique<Impl>()) {}
GRMeterBallistics::~GRMeterBallistics() = default;

void GRMeterBallistics::prepare (double maxSampleRate)
{
    impl->setRate (maxSampleRate); // sane default until setSampleRate() is called
    impl->reset();
}

void GRMeterBallistics::setSampleRate (double effectiveSampleRate)
{
    // RT-safe (called on oversampling changes): coefficients only, state kept
    // continuous — it lives in dB / seconds, which are rate-invariant units.
    impl->setRate (effectiveSampleRate);
}

void GRMeterBallistics::reset()
{
    impl->reset();
}

void GRMeterBallistics::setPeakHoldEnabled (bool enabled)
{
    auto& s = *impl;
    if (s.holdEnabled != enabled)
    {
        s.holdEnabled   = enabled;
        s.peak          = enabled ? s.current : 0.0; // defeat clears the hold
        s.holdRemainSec = 0.0;
    }
}

void GRMeterBallistics::process (const float* grDb, int numSamples)
{
    auto& s = *impl;

    for (int i = 0; i < numSamples; ++i)
    {
        const double x = std::max (0.0, (double) grDb[i]);

        // Attack instantaneous; release at a constant 33.333 dB/s toward the
        // signal (the ballistic value never falls below the actual GR).
        if (x >= s.current)
            s.current = x;
        else
            s.current = std::max (x, s.current - s.relStep);

        if (s.holdEnabled)
        {
            if (x >= s.peak)
            {
                s.peak          = x;                 // new maximum: (re)arm hold
                s.holdRemainSec = kGrPeakHoldSecs;
            }
            else if (s.holdRemainSec > 0.0)
            {
                s.holdRemainSec -= s.dt;             // holding
            }
            else
            {
                // Hold expired: release at the same rate, never below the
                // live ballistic value.
                s.peak = std::max (s.current, s.peak - s.relStep);
            }
        }
    }
}

float GRMeterBallistics::currentDb() const
{
    return (float) impl->current;
}

float GRMeterBallistics::peakHoldDb() const
{
    return impl->holdEnabled ? (float) impl->peak : 0.0f;
}

//==============================================================================
// VUMeterBallistics — true VU per ANSI C16.5 (spec §4.2)
//
//  Meter model: 2nd-order underdamped low-pass driven by the full-wave
//  rectified signal u = |x|:
//
//      y'' + 2*zeta*wn*y' + wn^2*y = wn^2 * u
//
//  Constant derivation
//  -------------------
//  * Damping from the overshoot bound. For a 2nd-order step response,
//        Mp = exp(-pi*zeta / sqrt(1 - zeta^2)).
//    zeta = 0.80 gives Mp = 1.517 % (just over the 1.5 % limit), so we use
//        zeta = 0.802  ->  Mp = 1.468 %  (<= 1.5 %).
//  * Natural frequency from "99 % deflection at 300 ms": require the step
//    error envelope exp(-zeta*wn*t) to decay to 1 % at t = 0.3 s:
//        zeta*wn = ln(100) / 0.3   ->   wn = ln(100) / (0.3 * zeta)
//                                        = 19.1404 rad/s  (fn = 3.046 Hz).
//    Resulting step response: first crosses 99 % at ~206 ms, peaks at
//    +1.47 % at ~275 ms, reads 101.3 % at 300 ms — inside the ANSI
//    99..101.5 % window at the 300 ms checkpoint.
//
//  Discretization: TPT (trapezoidal / Zavalishin) state-variable filter with
//  double-precision states; g = tan(wn/(2*fs)). Unconditionally stable for
//  44.1k-192k, and the LP output has exactly unity DC gain, so the sine
//  calibration below is exact.
//
//  Calibration: a rectified steady sine of peak amplitude a settles the meter
//  at its rectified average (2/pi)*a (form factor folded into the reference).
//  With a = 10^(refDbFS/20),
//      referenceDeflection = (2/pi) * 10^(refDbFS/20)
//  and vuDb = 20*log10(y / referenceDeflection) reads exactly 0 VU for a
//  steady sine at refDbFS. Output clamped to [-20, +5] VU.
//
//  True-peak LED: 4-point Catmull-Rom interpolation between samples,
//  evaluated at t = 0.25 / 0.5 / 0.75 (alloc-free, 3-sample history per
//  channel). |CR(t)| <= 1.25 * max|p_i|, so interpolation is skipped whenever
//  all four points sit below half the threshold — nothing can cross from
//  there. Threshold -0.3 dBFS, 2 s hold at the base rate.
//==============================================================================

namespace
{
    constexpr double kVuZeta            = 0.802;
    constexpr double kVuClampLoDb       = -20.0;
    constexpr double kVuClampHiDb       = 5.0;   // display is -20..+3; small headroom
    constexpr double kTruePeakThreshDb  = -0.3;
    constexpr double kTruePeakHoldSecs  = 2.0;
    constexpr double kSineFormFactor    = 2.0 / juce::MathConstants<double>::pi;

    inline double vuOmegaN() noexcept
    {
        return std::log (100.0) / (0.3 * kVuZeta); // 19.1404 rad/s
    }

    // Catmull-Rom cubic through p0..p3, evaluated on the (p1, p2) interval.
    inline double catmullRom (double p0, double p1, double p2, double p3, double t) noexcept
    {
        const double a = 0.5 * (3.0 * (p1 - p2) + (p3 - p0));
        const double b = p0 - 2.5 * p1 + 2.0 * p2 - 0.5 * p3;
        const double c = 0.5 * (p2 - p0);
        return ((a * t + b) * t + c) * t + p1;
    }
}

struct VUMeterBallistics::Impl
{
    // TPT SVF coefficients (set in prepare)
    double g = 0.0;                 // tan(wn / (2*fs))
    double d = 1.0;                 // 1 / (1 + 2*zeta*g + g^2)

    // Ballistic states (doubles)
    double s1L = 0.0, s2L = 0.0, deflL = 0.0;
    double s1R = 0.0, s2R = 0.0, deflR = 0.0;

    // Reference calibration
    float  refDbFS       = -18.0f;
    double refDeflection = kSineFormFactor * 0.125892541179416728; // 10^(-18/20)

    // True-peak detection
    double truePeakThresh = 0.96605087737631823; // 10^(-0.3/20), refreshed in prepare
    double holdSamples    = 2.0 * 44100.0;
    double holdRemainL    = 0.0, holdRemainR = 0.0;
    double h0L = 0.0, h1L = 0.0, h2L = 0.0;      // Catmull-Rom history (p0,p1,p2)
    double h0R = 0.0, h1R = 0.0, h2R = 0.0;

    // Block-end readouts
    float vuL = -20.0f, vuR = -20.0f;
    bool  ledL = false, ledR = false;

    void prepareRate (double sampleRate) noexcept
    {
        const double sr = std::max (1.0, sampleRate);
        const double wn = vuOmegaN();

        g = std::tan (wn / (2.0 * sr));
        d = 1.0 / (1.0 + 2.0 * kVuZeta * g + g * g);

        truePeakThresh = std::pow (10.0, kTruePeakThreshDb / 20.0);
        holdSamples    = kTruePeakHoldSecs * sr;
    }

    void reset() noexcept
    {
        s1L = s2L = deflL = 0.0;
        s1R = s2R = deflR = 0.0;
        h0L = h1L = h2L = 0.0;
        h0R = h1R = h2R = 0.0;
        holdRemainL = holdRemainR = 0.0;
        vuL = vuR = -20.0f;
        ledL = ledR = false;
    }

    void setReference (float newRefDbFS) noexcept
    {
        refDbFS       = newRefDbFS;
        refDeflection = kSineFormFactor * std::pow (10.0, (double) newRefDbFS / 20.0);
    }

    // One TPT SVF step; returns the LP output (needle deflection).
    inline double tick (double u, double& s1, double& s2) const noexcept
    {
        const double hp = (u - (2.0 * kVuZeta + g) * s1 - s2) * d;
        const double bp = g * hp + s1;
        const double lp = g * bp + s2;
        s1 = bp + g * hp;   // 2*bp - s1_old
        s2 = lp + g * bp;   // 2*lp - s2_old
        return lp;
    }

    inline void checkTruePeak (double x, double& h0, double& h1, double& h2,
                               double& holdRemain) const noexcept
    {
        const double p0 = h0, p1 = h1, p2 = h2, p3 = x;

        double m = std::abs (p2); // every sample value is checked once, as p2

        // |CR(t)| <= 1.25 * max|p_i| — interpolate only near the threshold.
        const double maxAbs = std::max (std::max (std::abs (p0), std::abs (p1)),
                                        std::max (std::abs (p2), std::abs (p3)));
        if (maxAbs > 0.5 * truePeakThresh)
        {
            m = std::max (m, std::abs (catmullRom (p0, p1, p2, p3, 0.25)));
            m = std::max (m, std::abs (catmullRom (p0, p1, p2, p3, 0.50)));
            m = std::max (m, std::abs (catmullRom (p0, p1, p2, p3, 0.75)));
        }

        if (m >= truePeakThresh)
            holdRemain = holdSamples;
        else if (holdRemain > 0.0)
            holdRemain -= 1.0;

        h0 = h1; h1 = h2; h2 = x;
    }

    inline float toVuDb (double y) const noexcept
    {
        if (y <= 0.0 || refDeflection <= 0.0)
            return (float) kVuClampLoDb;

        const double db = 20.0 * std::log10 (y / refDeflection);
        return (float) std::clamp (db, kVuClampLoDb, kVuClampHiDb);
    }
};

VUMeterBallistics::VUMeterBallistics() : impl (std::make_unique<Impl>())
{
    impl->prepareRate (44100.0); // sane defaults; prepare() sets the real rate
}

VUMeterBallistics::~VUMeterBallistics() = default;

void VUMeterBallistics::prepare (double sampleRate)
{
    // VU runs at the BASE (host) rate on the post-output-gain signal.
    impl->prepareRate (sampleRate);
    impl->setReference (impl->refDbFS);
    impl->reset();
}

void VUMeterBallistics::reset()
{
    impl->reset();
}

void VUMeterBallistics::setReferenceDbFS (float refDbFS)
{
    // Called once per block; only recompute on an actual change (RT-safe).
    if (impl->refDbFS != refDbFS)
        impl->setReference (refDbFS);
}

void VUMeterBallistics::process (const float* postL, const float* postR, int numSamples)
{
    auto& s = *impl;

    for (int i = 0; i < numSamples; ++i)
    {
        const double xl = (double) postL[i];
        const double xr = (double) postR[i];

        // Full-wave-rectified drive into the 2nd-order meter model.
        s.deflL = s.tick (std::abs (xl), s.s1L, s.s2L);
        s.deflR = s.tick (std::abs (xr), s.s1R, s.s2R);

        s.checkTruePeak (xl, s.h0L, s.h1L, s.h2L, s.holdRemainL);
        s.checkTruePeak (xr, s.h0R, s.h1R, s.h2R, s.holdRemainR);
    }

    // Latch block-end readouts for the once-per-block getters.
    s.vuL  = s.toVuDb (s.deflL);
    s.vuR  = s.toVuDb (s.deflR);
    s.ledL = s.holdRemainL > 0.0;
    s.ledR = s.holdRemainR > 0.0;
}

float VUMeterBallistics::vuDbL() const   { return impl->vuL; }
float VUMeterBallistics::vuDbR() const   { return impl->vuR; }
bool  VUMeterBallistics::peakLedL() const { return impl->ledL; }
bool  VUMeterBallistics::peakLedR() const { return impl->ledR; }
} // namespace tk84
