// TEAL TK84 — post-compressor transient processor (spec §3.5, §3.6, §6).
//
// Method: dual envelope-follower differential. A fast and a slow peak
// follower track the (stereo-link-blended) rectified signal; their ratio in
// the dB domain is a LEVEL-INDEPENDENT onset measure — scaling the input by
// any factor shifts both dB readings equally and leaves the differential
// unchanged, so the stage responds identically on a quiet drum bus and a hot
// 2-bus. An intensity-mapped crest-slope gate qualifies the differential as a
// transient; only that transient component is gained by Level, while sustain
// passes at exactly unity. Zero latency, no lookahead, per-sample smooth
// multiplicative gain.
#include "TransientShaper.h"

#include <cmath>

namespace tk84
{
namespace
{
    // ---- Detector time constants (spec §6) --------------------------------
    // Fast follower attack: 0.1 ms (Intensity 0) -> 2 ms (Intensity 1).
    // Slow follower attack: 20 ms (Intensity 0) -> 80 ms (Intensity 1).
    //
    // Releases (implementation choice — spec leaves them open):
    //   fast release = 50 ms  — long enough for the differential to track the
    //                           body of a hit, short enough to recover fully
    //                           between 1/16th notes at fast tempos.
    //   slow release = 150 ms — deliberately SLOWER than the fast release so
    //                           that on decays the fast envelope falls below
    //                           the slow one; the resulting negative
    //                           differential is clipped to zero by the onset
    //                           gate, keeping decays/sustain untouched.
    constexpr double kFastAttackMinMs = 0.1;
    constexpr double kFastAttackMaxMs = 2.0;
    constexpr double kSlowAttackMinMs = 20.0;
    constexpr double kSlowAttackMaxMs = 80.0;
    constexpr double kFastReleaseMs   = 50.0;
    constexpr double kSlowReleaseMs   = 150.0;

    // ---- Crest-slope gate (spec §3.6) --------------------------------------
    // Threshold on the fast/slow differential (dB) qualifying an event as a
    // transient, mapped from Intensity:
    //   Intensity 0   -> 12 dB (only the sharpest onsets are treated)
    //   Intensity 1   ->  3 dB (broader onset bodies are included)
    // A 6 dB soft knee above the gate ramps the transient weight 0 -> 1 so
    // the gate never switches discontinuously. The 3 dB floor sits safely
    // above the ~1.5 dB residual differential the two followers exhibit on
    // steady low-frequency tones (envelope ripple), so sustained material
    // never triggers the stage.
    constexpr double kGateHighDb = 12.0;
    constexpr double kGateLowDb  = 3.0;
    constexpr double kGateKneeDb = 6.0;

    // ~10 ms one-pole on the stepped parameters (Level, gate threshold):
    // detent changes land click-free, and the stage fades in over ~30 ms when
    // it re-engages from the bit-exact neutral state.
    constexpr double kParamSmoothMs = 10.0;

    // ---- Soft-saturating ceiling (spec §6 clip safety) ---------------------
    // Identity below +3 dBFS, tanh region above, asymptotic to +6 dBFS
    // (2.0 linear). Continuous with continuous first derivative at the knee,
    // so it is inaudible at and below normal working levels (-18 dBFS nominal
    // is ~21 dB below the knee) and only shapes runaway transient boosts.
    constexpr double kCeilLin  = 2.0;                // +6 dBFS asymptote
    constexpr double kCeilKnee = 1.4125375446227544; // 10^(3/20) = +3 dBFS

    // Detection floor: -140 dBFS. Below this the dB differential is pinned
    // (level-independence intentionally gives way to silence handling and
    // log(0) protection).
    constexpr double kEnvFloor = 1.0e-7;

    inline double onePoleCoeff(double ms, double fs) noexcept
    {
        return 1.0 - std::exp(-1000.0 / (juce::jmax(1.0e-3, ms) * fs));
    }
} // namespace

struct TransientShaper::Impl
{
    TransientSettings settings;

    double sampleRate    = 48000.0;
    double maxSampleRate = 192000.0 * 4.0;

    // Detector state — double precision (long release time constants).
    double envFast[2] { 0.0, 0.0 };
    double envSlow[2] { 0.0, 0.0 };

    // Smoothed parameter state.
    double levelSmDb = 0.0;
    double gateSmDb  = kGateHighDb;

    bool passThrough = true; // latched bit-exact neutral state (Level == 0)
    bool seedNext    = true; // (re)initialise detectors from the next sample

    void resetState() noexcept
    {
        envFast[0] = envFast[1] = 0.0;
        envSlow[0] = envSlow[1] = 0.0;
        levelSmDb   = 0.0;
        gateSmDb    = kGateHighDb;
        passThrough = true;
        seedNext    = true;
    }
};

TransientShaper::TransientShaper() : impl(std::make_unique<Impl>()) {}
TransientShaper::~TransientShaper() = default;

void TransientShaper::prepare(double maxSampleRate, int /*maxBlockSize*/)
{
    // Strictly per-sample, zero-latency processing: no lookahead and no
    // internal buffering, so nothing block-sized to allocate here.
    impl->maxSampleRate = maxSampleRate;
    impl->sampleRate    = juce::jmax(1.0, maxSampleRate);
    impl->resetState();
}

void TransientShaper::setSampleRate(double effectiveSampleRate)
{
    // RT-safe: coefficients are derived from this rate at block start.
    impl->sampleRate = juce::jmax(1.0, effectiveSampleRate);
}

void TransientShaper::reset()
{
    impl->resetState();
}

void TransientShaper::setSettings(const TransientSettings& s)
{
    impl->settings = s;
}

void TransientShaper::process(float* left, float* right, int numSamples)
{
    auto& s = *impl;
    if (numSamples <= 0 || left == nullptr || right == nullptr)
        return;

    const float targetLevelDb = s.settings.levelDb;

    // ---- Mathematical transparency at Level = 0 dB (spec §3.5) ------------
    // Once the smoothed level has fully settled at 0 we latch pass-through
    // and return before ANY arithmetic touches the buffers: bit-exact.
    if (s.passThrough)
    {
        if (targetLevelDb == 0.0f)
            return;

        s.passThrough = false;
        s.seedNext    = true; // detector state is stale — reseed
        s.levelSmDb   = 0.0;  // fade the stage in from unity
    }

    const double fs   = s.sampleRate;
    const double I    = (double) juce::jlimit(0.0f, 1.0f, s.settings.intensity);
    const double link = (double) juce::jlimit(0.0f, 1.0f, s.settings.linkAmount);

    // Intensity-mapped detector windows (spec §3.6 / §6).
    const double cAF = onePoleCoeff(kFastAttackMinMs + I * (kFastAttackMaxMs - kFastAttackMinMs), fs);
    const double cAS = onePoleCoeff(kSlowAttackMinMs + I * (kSlowAttackMaxMs - kSlowAttackMinMs), fs);
    const double cRF = onePoleCoeff(kFastReleaseMs, fs);
    const double cRS = onePoleCoeff(kSlowReleaseMs, fs);
    const double cP  = onePoleCoeff(kParamSmoothMs, fs);

    const double gateTargetDb = kGateHighDb + I * (kGateLowDb - kGateHighDb);
    constexpr double invKnee  = 1.0 / kGateKneeDb;
    constexpr double dbToLn   = 2.302585092994046 / 20.0; // ln(10)/20

    float* chans[2] { left, right };

    for (int i = 0; i < numSamples; ++i)
    {
        const double aL     = std::abs((double) left[i]);
        const double aR     = std::abs((double) right[i]);
        const double linked = juce::jmax(aL, aR);

        // Stereo-linked detection per linkAmount (spec §6): at 1.0 both
        // channels see max(|L|,|R|) -> identical gain -> imaging preserved;
        // at 0.0 detection is fully per-channel.
        const double det[2] { link * linked + (1.0 - link) * aL,
                              link * linked + (1.0 - link) * aR };

        if (s.seedNext)
        {
            // Seed fast == slow so the differential (and thus the applied
            // gain deviation) starts at exactly zero — click-free engage.
            s.envFast[0] = s.envSlow[0] = det[0];
            s.envFast[1] = s.envSlow[1] = det[1];
            s.seedNext = false;
        }

        s.levelSmDb += cP * ((double) targetLevelDb - s.levelSmDb);
        s.gateSmDb  += cP * (gateTargetDb - s.gateSmDb);

        for (int ch = 0; ch < 2; ++ch)
        {
            double& eF = s.envFast[ch];
            double& eS = s.envSlow[ch];
            eF += (det[ch] > eF ? cAF : cRF) * (det[ch] - eF);
            eS += (det[ch] > eS ? cAS : cRS) * (det[ch] - eS);

            // LEVEL-INDEPENDENT onset measure: envelope differential in dB.
            // (Negative values — decays — fall below the gate and are ignored.)
            const double onsetDb = 20.0 * std::log10(juce::jmax(eF, kEnvFloor)
                                                   / juce::jmax(eS, kEnvFloor));

            // Crest-slope gate with soft knee -> transient weight 0..1.
            const double w = juce::jlimit(0.0, 1.0, (onsetDb - s.gateSmDb) * invKnee);

            // Only the transient differential is gained; sustain (w == 0)
            // passes at exactly unity gain. The gain trajectory is a
            // continuous function of the (continuous) envelopes and smoothed
            // parameters — no zipper.
            const double g = std::exp(s.levelSmDb * w * dbToLn);
            double y = (double) chans[ch][i] * g;

            // Soft-saturating ceiling (spec §6): unity below +3 dBFS, tanh
            // knee above, asymptotic to +6 dBFS so boosts cannot blow up
            // downstream stages.
            const double ay = std::abs(y);
            if (ay > kCeilKnee)
            {
                constexpr double span = kCeilLin - kCeilKnee;
                const double lim = kCeilKnee + span * std::tanh((ay - kCeilKnee) / span);
                y = (y < 0.0 ? -lim : lim);
            }

            chans[ch][i] = (float) y;
        }
    }

    // Re-latch bit-exact neutrality once the fade to 0 dB has fully settled
    // (< 0.001 dB residual on transient peaks only — inaudible to snap).
    if (targetLevelDb == 0.0f && std::abs(s.levelSmDb) < 1.0e-3)
    {
        s.levelSmDb   = 0.0;
        s.passThrough = true;
    }
}
} // namespace tk84
