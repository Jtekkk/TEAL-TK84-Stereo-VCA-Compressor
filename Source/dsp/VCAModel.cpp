// TEAL TK84 — THAT-2181-class VCA gain-cell colour model (spec §5.1, §7).
//
// A precision monolithic VCA driven hard (i.e. under gain reduction) adds
// small level-dependent low-order odd harmonics — predominantly 3rd. We model
// this with a gain-compensated cubic whose strength scales with the composite
// gain reduction, and provide a bit-exact Clean mode.
#include "VCAModel.h"

#include <cmath>

namespace tk84
{
namespace
{
    // ---- Gain-compensated cubic: y = comp(k) * (x - k*x^3) -----------------
    //
    // For x = A*sin(wt):  x^3 = A^3 * (3/4*sin(wt) - 1/4*sin(3wt)), so
    //
    //   y = comp * [ A*(1 - (3/4)*k*A^2) * sin(wt) + (k*A^3/4) * sin(3wt) ]
    //
    // A pure cubic produces ONLY a 3rd harmonic on a sine, hence
    //
    //   THD = H3/H1 = (k*A^2/4) / (1 - (3/4)*k*A^2)
    //
    // Calibration (spec §7: THD <= 0.05 % at 10 dB GR, 1 kHz, working point):
    // at the calibrated working point A0 = -18 dBFS sine,
    //   A0^2 = 10^(-18/10) = 1.5848932e-2,
    // we target THD = 0.040 % — comfortably inside <= 0.05 % with margin,
    // yet clearly non-zero. With e = k*A0^2 and D = 4.0e-4:
    //
    //   (e/4) / (1 - 0.75*e) = D   =>   e = 4D / (1 + 3D) = 1.5980823e-3
    //   kRef = e / A0^2 = 1.5980823e-3 / 1.5848932e-2 = 0.100832
    //
    // Level dependence (spec §5.1): k scales linearly with gain reduction,
    //
    //   k(gr) = kRef * clamp(grDb, 0, 40) / 10
    //
    // so no GR gives k = 0 and y == x bit-for-bit (x*(1-0)*1), 10 dB GR meets
    // the THD calibration above, and deeper GR colours proportionally more
    // (~0.16 % at the 40 dB GR ceiling). THD also scales with A^2, matching
    // the level-dependent behaviour of the real gain cell.
    //
    // comp(k) = 1 / (1 - (3/4)*k*A0^2) restores the fundamental lost to the
    // cubic at the calibrated working point, so engaging the colour never
    // alters perceived level (residual gain error < 0.01 dB over the whole
    // GR range). Being a pure output scale, it leaves THD (a ratio) intact.
    constexpr double kA0Sq    = 1.5848931924611134e-2; // 10^(-18/10)
    constexpr double kRef     = 0.100832;              // see derivation above
    constexpr double kGrRefDb = 10.0;                  // calibration GR point
    constexpr double kGrMaxDb = 40.0;                  // spec §5.3 max GR

    // Stability clamp: y = x*(1 - k*x^2) folds back once k*x^2 > 1/3
    // (dy/dx = 1 - 3*k*x^2 < 0). Clamping the correction term at 1/3 keeps
    // the transfer curve continuous and monotone (slope 2/3 beyond the clamp)
    // for any signal level / GR combination. At 10 dB GR the clamp only
    // engages above |x| = 1.82 (+5.2 dBFS) — far outside the working range.
    constexpr double kCubicClamp = 1.0 / 3.0;

    // grDb from the engine is already ballistically smoothed; an extra 0.5 ms
    // one-pole on k (double precision) guarantees a zipper-free harmonic
    // amount across block boundaries and Clean/VCA switches.
    constexpr double kSmoothMs = 0.5;
} // namespace

struct VCAModel::Impl
{
    bool   clean       = false;
    double sampleRate  = 48000.0;
    double smoothCoeff = 0.1;
    double kState      = 0.0;  // smoothed nonlinearity coefficient
    bool   seedNext    = true; // snap kState to target on first active sample

    void updateCoeff() noexcept
    {
        smoothCoeff = 1.0 - std::exp(-1000.0 / (kSmoothMs * juce::jmax(1.0, sampleRate)));
    }
};

VCAModel::VCAModel() : impl(std::make_unique<Impl>()) {}
VCAModel::~VCAModel() = default;

void VCAModel::prepare(double maxSampleRate)
{
    // Memoryless waveshaper + one double of smoother state: nothing to
    // allocate. Worst-case rate just primes the smoothing coefficient.
    impl->sampleRate = juce::jmax(1.0, maxSampleRate);
    impl->updateCoeff();
    impl->kState   = 0.0;
    impl->seedNext = true;
}

void VCAModel::setSampleRate(double effectiveSampleRate)
{
    // RT-safe: one exp, no allocation.
    impl->sampleRate = juce::jmax(1.0, effectiveSampleRate);
    impl->updateCoeff();
}

void VCAModel::reset()
{
    impl->kState   = 0.0;
    impl->seedNext = true;
}

void VCAModel::setClean(bool cleanMode)
{
    if (impl->clean && ! cleanMode)
        impl->seedNext = true; // re-engaging: snap k to target, no stale ramp
    impl->clean = cleanMode;
}

void VCAModel::process(float* left, float* right, const float* grDb, int numSamples)
{
    auto& s = *impl;

    // Clean mode: bit-exact pass-through — return before any arithmetic
    // touches the buffers (spec §5.1; end-to-end THD+N < 0.0001 %, spec §7).
    if (s.clean || numSamples <= 0 || left == nullptr || right == nullptr || grDb == nullptr)
        return;

    const double c = s.smoothCoeff;

    for (int i = 0; i < numSamples; ++i)
    {
        // Level-dependent harmonic amount, smoothly scaled by composite GR.
        const double gr      = juce::jlimit(0.0, kGrMaxDb, (double) grDb[i]);
        const double kTarget = kRef * (gr / kGrRefDb);

        if (s.seedNext)
        {
            s.kState   = kTarget;
            s.seedNext = false;
        }
        else
        {
            s.kState += c * (kTarget - s.kState);
        }

        const double k    = s.kState;
        const double comp = 1.0 / (1.0 - 0.75 * k * kA0Sq); // fundamental comp

        // Note: at k == 0 (no GR) this reduces to x * (1 - 0) * 1 == x, i.e.
        // exact pass-through — "no GR -> vanishing distortion".
        {
            const double x = (double) left[i];
            const double u = juce::jmin(k * x * x, kCubicClamp);
            left[i] = (float) (comp * (x * (1.0 - u)));
        }
        {
            const double x = (double) right[i];
            const double u = juce::jmin(k * x * x, kCubicClamp);
            right[i] = (float) (comp * (x * (1.0 - u)));
        }
    }
}
} // namespace tk84
