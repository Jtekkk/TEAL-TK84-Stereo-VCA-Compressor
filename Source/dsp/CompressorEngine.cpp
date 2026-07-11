// TEAL TK84 — CompressorEngine implementation (agent D1).
//
// Feed-forward stereo VCA sidechain + gain computer (spec §2, §5).
//
// Signal flow inside process():
//
//   inL/inR (post input-trim sidechain tap)
//     │
//     ├─ per-channel 12 dB/oct sidechain HPF (RBJ Butterworth biquad, §3.9)
//     │
//     ├─ [attack <= 0.1 ms only] 4x detector oversampling: zero-stuff + 6th-order
//     │  Butterworth IIR image filter (3 biquads), alloc-free (§3.3, §5.4)
//     │
//     ├─ hybrid RMS+peak detector, per channel, in dB (§5.2)
//     ├─ stereo link (dB-domain lerp toward max(L,R) composite)
//     ├─ soft-knee gain computer (static curve, §5.3)
//     ├─ log-domain ballistics: one-pole attack / dual-pole release, AUTO release
//     │  = parallel fast/slow integrators with crest-factor-weighted mix (§3.4)
//     │
//     └─ every 4th control value when oversampled → gainL/gainR (linear), grDbOut
//
// DETECTOR CALIBRATION (§5.2): the detector scale is "sine-peak dBFS": a
// full-scale-referenced sine at A dBFS must read A dB. The RMS path is a
// one-pole mean-square (5 ms equivalent window) reported as
// 10*log10(ms) + 3.0103 dB, so a sine's RMS reads its peak dBFS. The peak path
// is |x| through an asymmetric one-pole (near-instant 50 us attack, 50 ms
// decay) reported directly as 20*log10(env); the slow decay keeps steady-sine
// ripple under ~0.1 dB at 1 kHz so the dynamic path converges to the static
// curve. 0 dB detector reference = -18 dBFS sine RMS (params::kDetectorRefDbFS)
// is thus implicit: threshold values in dBFS compare directly against this
// detector level.
//
// RMS/PEAK BLEND (§5.2): tied to the Attack switch, interpolated in
// log(attack): peak weight = 1 for attack <= 0.3 ms, 0 for attack >= 30 ms,
// linear in log10(attackMs) between (e.g. 1 ms -> 0.74, 3 ms -> 0.50,
// 10 ms -> 0.26). Both paths read identical dB for a steady sine, so the blend
// does not disturb calibration.
//
// BALLISTICS 63 % CONVENTIONS (§3.3/§3.4): computed in the log (dB) domain on
// the positive-GR control value.
//  - ATTACK: plain one-pole with tau = attackMs. For a GR step the response is
//    1 - e^(-t/tau), i.e. 63 % (1 - 1/e) of the final gain reduction is reached
//    at t = attackMs, matching the spec definition for a 10 dB overshoot step.
//  - RELEASE: two cascaded identical one-poles ("dual-pole"), each with
//    tau = releaseMs / 2.15. The cascaded step recovery is
//    1 - (1 + t/tau) * e^(-t/tau), which passes 63 % at t ≈ 2.15 * tau, i.e. at
//    t = releaseMs — 63 % of the gain reduction is recovered in releaseMs. The
//    first stage state is re-synced to the output while attacking so every
//    release starts from a zero-slope (S-shaped, analog-like) corner.
//
// AUTO RELEASE (§3.4, §5.4) — exact behaviour implemented here:
//  - TWO complete release chains run in parallel per channel, sharing the
//    one-pole attack: a FAST chain (dual-pole, 63 % in 120 ms) and a SLOW chain
//    (dual-pole, 63 % in 1200 ms). Whenever the target GR exceeds a chain's
//    output the chain attacks with the panel attack coefficient, so both
//    chains are driven up together; they part ways only while releasing.
//  - The output CV is a crest-factor-weighted mix of the two chain outputs:
//        y = w * yFast + (1 - w) * ySlow
//    Crest factor is measured on the calibrated detector scale as
//    crestDb = peakDb - crestRmsDb of the (post-link) sidechain. A steady sine
//    reads exactly 0 dB, sustained density stays low, sharp onsets read high
//    (the near-instant peak path leads the 5 ms RMS rise by many dB). The
//    crest RMS is a dedicated mean-square follower (5 ms rise) whose fall time
//    (25 ms power tau) is dB-rate-matched to the peak follower's 50 ms
//    amplitude tau, so when the signal stops both readings fall at the same
//    dB/s and the crest FREEZES at the value the program had — the release
//    speed is decided by the material that caused the GR, and a signal simply
//    stopping cannot fake a "transient" reading.
//    The crest memory smooths crestDb (clamped to [0, 15] dB) asymmetrically —
//    2 ms rise / 800 ms fall — so an isolated hit registers its onset crest
//    immediately and keeps the fast chain dominant through that hit's own
//    recovery, while sustained level progressively pulls the memory back
//    toward 0 dB. Fast weight: w = clamp((crestMem - 1.5 dB) / (6 - 1.5 dB)).
//    => short peaks / percussive program (crest memory >= 6 dB) release with
//    the ~120 ms chain, sustained density (<= 1.5 dB) releases with the ~1.2 s
//    chain, smooth morph between; note onsets start fast and slow down as
//    density accumulates (classic program-dependent feel). For a steady sine
//    both chains converge to the same static GR, so AUTO also converges
//    exactly to computeStaticGainReductionDb().
//
// STEREO LINK (§5.2): per-channel detector dB; composite = max(L,R);
// effective per-channel detector = perChannel + link * (composite -
// perChannel). At 100 % both channels see one CV -> identical gains. Crest is
// linked the same way so AUTO stays image-stable.
//
// RT-SAFETY: prepare() allocates everything (worst case: maxBlockSize base +
// maxBlockSize*4 oversampled scratch per channel). setSampleRate(),
// setSettings() and process() never allocate, lock or throw; setSettings()
// recomputes coefficients only when a value actually changed. All detector /
// ballistics / filter state is double precision.

#include "CompressorEngine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tk84
{
namespace
{
    constexpr double kLn10Over20   = 0.11512925464970229;   // ln(10)/20
    constexpr double kSineRmsCompDb = 3.0102999566398120;   // 20*log10(sqrt(2))
    constexpr double kMsFloor      = 1.0e-24;               // -240 dB mean-square floor
    constexpr double kPkFloor      = 1.0e-12;               // -240 dB peak floor

    constexpr double kRmsWindowSec = 0.005;   // 5 ms equivalent RMS window (§5.2)
    constexpr double kPeakAttSec   = 0.00005; // 50 us "very fast" peak smoothing
    constexpr double kPeakRelSec   = 0.050;   // 50 ms peak decay (calibration, see header)
    constexpr double kRelease63    = 2.15;    // per-stage tau divisor for dual-pole 63 %

    constexpr double kAutoFastMs   = 120.0;   // AUTO fast integrator (§3.4)
    constexpr double kAutoSlowMs   = 1200.0;  // AUTO slow integrator (§3.4)
    // Crest RMS fall: 25 ms power tau == 50 ms amplitude tau in dB/s, matching
    // the peak follower so crest freezes (not explodes) when the signal stops.
    constexpr double kCrestMsFallSec = 0.025;
    constexpr double kCrestRiseSec = 0.002;   // crest memory rise (captures onset crest)
    constexpr double kCrestFallSec = 0.800;   // crest memory fall (density accumulation)
    constexpr double kCrestClampDb = 15.0;    // crest input clamp
    constexpr double kCrestLoDb    = 1.5;     // crest at/below this -> fully slow
    constexpr double kCrestHiDb    = 6.0;     // crest at/above this -> fully fast

    constexpr float  kOsAttackMs   = 0.100001f; // attack <= 0.1 ms engages 4x SC OS

    // Peak/RMS blend endpoints in log-attack (§5.2): peak-weighted at fast
    // attacks (<= 0.3 ms), RMS-weighted at slow attacks (>= 30 ms).
    constexpr double kBlendFastMs  = 0.3;
    constexpr double kBlendSlowMs  = 30.0;

    // Measured dB-domain step lag of the 5 ms RMS path (empirical, 48k-192k):
    // used to calibrate the panel attack times against the §3.3 definition.
    constexpr double kDetectorLagMs = 4.2;

    inline double onePoleCoeff(double tauSec, double fs) noexcept
    {
        if (tauSec <= 0.0 || fs <= 0.0)
            return 1.0;
        return 1.0 - std::exp(-1.0 / (tauSec * fs));
    }

    inline double grDbToLinearGain(double grDb) noexcept
    {
        return std::exp(-grDb * kLn10Over20); // 10^(-gr/20)
    }

    inline bool settingsEqual(const CompressorSettings& a, const CompressorSettings& b) noexcept
    {
        return a.thresholdDb == b.thresholdDb
            && a.ratio       == b.ratio
            && a.attackMs    == b.attackMs
            && a.releaseMs   == b.releaseMs
            && a.autoRelease == b.autoRelease
            && a.scHpfHz     == b.scHpfHz
            && a.linkAmount  == b.linkAmount;
    }

    // Static soft-knee gain computer (§5.3). x = detector level (dBFS scale),
    // returns positive gain reduction in dB, clamped to kMaxGainReduction.
    inline double staticGainReductionDb(double xDb, double thresholdDb,
                                        double invRatio, double kneeWidthDb) noexcept
    {
        const double over  = xDb - thresholdDb;
        const double slope = 1.0 - invRatio; // GR per dB above threshold
        const double halfW = 0.5 * kneeWidthDb;

        double gr = 0.0;
        if (over <= -halfW)
            gr = 0.0;
        else if (over >= halfW)
            gr = slope * over;                                        // linear region
        else
        {
            const double t = over + halfW;                            // 0 .. kneeWidth
            gr = slope * t * t / (2.0 * kneeWidthDb);                 // quadratic knee
        }
        return std::min(gr, (double) params::kMaxGainReduction);
    }
} // namespace

//==============================================================================
struct CompressorEngine::Impl
{
    //-------------------------------------------------------------- settings
    CompressorSettings settings;
    bool haveSettings = false;
    bool prepared     = false;

    double fs = 44100.0;   // effective engine rate (includes host-side OS factor)
    int    baseCapacity = 0;

    //------------------------------------------------------ derived (static)
    double thresholdDb = -10.0;
    double invRatio    = 0.25;   // 1/ratio; 0 for limit (ratio >= kLimitRatio)
    double kneeWidthDb = 2.875;

    //--------------------------------------------- detector-rate coefficients
    bool   osActive   = false;   // 4x internal detector rate engaged
    double detFs      = 44100.0; // fs * (osActive ? 4 : 1)
    double aRms       = 0.0;     // mean-square one-pole (5 ms)
    double aPkAtt     = 1.0;     // peak follower attack (50 us)
    double aPkRel     = 0.0;     // peak follower decay (50 ms)
    double aAttack    = 0.0;     // GR attack one-pole (tau = attackMs)
    double aRelStage  = 0.0;     // fixed release, per cascaded stage (releaseMs/2.15)
    double aFastStage = 0.0;     // AUTO fast chain, per stage (120 ms / 2.15)
    double aSlowStage = 0.0;     // AUTO slow chain, per stage (1200 ms / 2.15)
    double aCrestMsFall = 0.0;   // crest RMS fall (25 ms power tau)
    double aCrestRise = 0.0;     // crest memory rise (2 ms)
    double aCrestFall = 0.0;     // crest memory fall (500 ms)
    double peakWeight = 0.0;     // RMS/peak blend from the Attack switch

    //------------------------------------------------- sidechain HPF (biquad)
    bool   hpfOn = false;
    double hb0 = 1.0, hb1 = 0.0, hb2 = 0.0, ha1 = 0.0, ha2 = 0.0;
    double hpfZ1[2] { 0.0, 0.0 };
    double hpfZ2[2] { 0.0, 0.0 };

    //------------------------- 4x upsampler image filter (3 biquads @ 4*fs)
    // 6th-order Butterworth low-pass, cutoff 0.45 * (fs/2), gain 4 folded into
    // the zero-stuffed input. Coefficients per section; DF2T state per
    // section/channel.
    double ub[3][5] {};          // b0 b1 b2 a1 a2
    double uz[3][2][2] {};       // [section][channel][z1,z2]

    //------------------------------------------------------- detector state
    double meanSq[2] { 0.0, 0.0 };
    double peakEnv[2] { 0.0, 0.0 };
    double crestMs[2] { 0.0, 0.0 };   // dedicated crest RMS (AUTO release)

    //------------------------------------------------------ ballistics state
    // Fixed release chain (stage s -> output y), per channel.
    double relS[2] { 0.0, 0.0 };
    double relY[2] { 0.0, 0.0 };
    // AUTO release parallel chains, per channel.
    double fastS[2] { 0.0, 0.0 };
    double fastY[2] { 0.0, 0.0 };
    double slowS[2] { 0.0, 0.0 };
    double slowY[2] { 0.0, 0.0 };
    double crestSm[2] { 0.0, 0.0 };
    double lastY[2] { 0.0, 0.0 };   // last emitted GR per channel (for mode hand-off)

    //--------------------------------------------------------------- scratch
    std::vector<float> scL, scR;     // HPF'd sidechain, base rate  (maxBlock)
    std::vector<float> os4L, os4R;   // 4x oversampled sidechain    (maxBlock*4)

    //==========================================================================
    void allocate(double maxSampleRate, int maxBlockSize)
    {
        baseCapacity = std::max(1, maxBlockSize);
        scL.assign((size_t) baseCapacity, 0.0f);
        scR.assign((size_t) baseCapacity, 0.0f);
        os4L.assign((size_t) baseCapacity * 4, 0.0f);
        os4R.assign((size_t) baseCapacity * 4, 0.0f);
        fs = std::max(1000.0, maxSampleRate);
        prepared = true;
    }

    //------------------------------------------------------------ coefficients
    void updateStaticCurve() noexcept
    {
        thresholdDb = (double) settings.thresholdDb;
        invRatio    = settings.ratio >= params::kLimitRatio ? 0.0
                                                            : 1.0 / (double) settings.ratio;
        // Knee width auto-scaled with 1/ratio: 6 dB at 1.5:1 -> 1 dB at inf:1
        // (linear in the slope domain: W = 1 + 7.5 * invRatio). (§5.3)
        kneeWidthDb = 1.0 + 7.5 * invRatio;
    }

    void updateDetectorCoeffs() noexcept
    {
        osActive = settings.attackMs <= kOsAttackMs;
        detFs    = fs * (osActive ? 4.0 : 1.0);

        aRms         = onePoleCoeff(kRmsWindowSec,   detFs);
        aPkAtt       = onePoleCoeff(kPeakAttSec,     detFs);
        aPkRel       = onePoleCoeff(kPeakRelSec,     detFs);
        aCrestMsFall = onePoleCoeff(kCrestMsFallSec, detFs);
        aCrestRise   = onePoleCoeff(kCrestRiseSec,   detFs);
        aCrestFall   = onePoleCoeff(kCrestFallSec,   detFs);

        aRelStage  = onePoleCoeff((double) settings.releaseMs * 0.001 / kRelease63, detFs);
        aFastStage = onePoleCoeff(kAutoFastMs * 0.001 / kRelease63, detFs);
        aSlowStage = onePoleCoeff(kAutoSlowMs * 0.001 / kRelease63, detFs);

        // RMS/peak blend, linear in log10(attackMs) between the endpoints.
        const double a = (double) settings.attackMs;
        if (a <= kBlendFastMs)
            peakWeight = 1.0;
        else if (a >= kBlendSlowMs)
            peakWeight = 0.0;
        else
            peakWeight = (std::log10(kBlendSlowMs) - std::log10(a))
                       / (std::log10(kBlendSlowMs) - std::log10(kBlendFastMs));

        // Panel calibration: the 5 ms RMS window (§5.2) adds its own dB-domain
        // lag (~kDetectorLagMs at full RMS weighting) to any measured GR step.
        // Subtract the blend-weighted lag from the ballistic tau so the
        // MEASURED 63 % attack time matches the panel value (§3.3 definition).
        // Floor at a quarter of the panel value: when the blended detector's
        // own rise already dominates (fast settings), full subtraction would
        // overcorrect — the residual tau keeps the measured time on target.
        const double lagMs = (1.0 - peakWeight) * kDetectorLagMs;
        aAttack = onePoleCoeff(std::max(0.25 * a, a - lagMs) * 0.001, detFs);
    }

    void updateHpf(bool clearState) noexcept
    {
        const double f = (double) settings.scHpfHz;
        hpfOn = f > 0.0;
        if (hpfOn)
        {
            // RBJ high-pass, Q = 1/sqrt(2) -> 12 dB/oct Butterworth (§3.9).
            const double w0    = 2.0 * 3.14159265358979323846 * std::min(f, 0.45 * fs) / fs;
            const double cw    = std::cos(w0);
            const double sw    = std::sin(w0);
            const double alpha = sw / (2.0 * 0.70710678118654752);
            const double a0    = 1.0 + alpha;
            hb0 = (1.0 + cw) * 0.5 / a0;
            hb1 = -(1.0 + cw) / a0;
            hb2 = hb0;
            ha1 = (-2.0 * cw) / a0;
            ha2 = (1.0 - alpha) / a0;
        }
        if (clearState)
            hpfZ1[0] = hpfZ1[1] = hpfZ2[0] = hpfZ2[1] = 0.0;
    }

    void updateUpsampler() noexcept
    {
        // 6th-order Butterworth LP at 0.45 * (fs/2), running at 4*fs.
        static constexpr double q[3] = { 0.51763809020504153,
                                         0.70710678118654752,
                                         1.93185165257813657 };
        const double fc = 0.45 * (fs * 0.5);
        const double w0 = 2.0 * 3.14159265358979323846 * fc / (fs * 4.0);
        const double cw = std::cos(w0);
        const double sw = std::sin(w0);
        for (int sct = 0; sct < 3; ++sct)
        {
            const double alpha = sw / (2.0 * q[sct]);
            const double a0    = 1.0 + alpha;
            ub[sct][0] = (1.0 - cw) * 0.5 / a0;
            ub[sct][1] = (1.0 - cw) / a0;
            ub[sct][2] = ub[sct][0];
            ub[sct][3] = (-2.0 * cw) / a0;
            ub[sct][4] = (1.0 - alpha) / a0;
        }
    }

    void clearUpsamplerState() noexcept
    {
        for (auto& sct : uz)
            for (auto& ch : sct)
                ch[0] = ch[1] = 0.0;
    }

    void resetState() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            meanSq[ch] = 0.0;  peakEnv[ch] = 0.0;  crestMs[ch] = 0.0;
            relS[ch] = relY[ch] = 0.0;
            fastS[ch] = fastY[ch] = slowS[ch] = slowY[ch] = 0.0;
            crestSm[ch] = 0.0; lastY[ch] = 0.0;
            hpfZ1[ch] = hpfZ2[ch] = 0.0;
        }
        clearUpsamplerState();
    }

    //---------------------------------------------------------------- helpers
    // One cascaded-release / shared-attack chain step (log-domain, positive GR).
    // Attack: one-pole toward target, first release stage re-synced to the
    // output so the next release starts with zero slope. Release: two cascaded
    // identical one-poles (dual-pole, 63 % recovery at 2.15 * tauStage).
    inline void stepChain(double& stage, double& out, double target, double aStage) const noexcept
    {
        if (target > out)
        {
            out  += aAttack * (target - out);
            stage = out;
        }
        else
        {
            stage += aStage * (target - stage);
            out   += aStage * (stage - out);
        }
    }

    inline double advanceBallistics(int ch, double targetGrDb, double crestDb) noexcept
    {
        double y;
        if (settings.autoRelease)
        {
            // Crest memory: fast rise / slow fall asymmetric smoothing
            // (see the AUTO RELEASE block at the top of this file).
            const double cIn = std::min(kCrestClampDb, std::max(0.0, crestDb));
            crestSm[ch] += (cIn > crestSm[ch] ? aCrestRise : aCrestFall)
                         * (cIn - crestSm[ch]);
            double w = (crestSm[ch] - kCrestLoDb) / (kCrestHiDb - kCrestLoDb);
            w = std::min(1.0, std::max(0.0, w));

            stepChain(fastS[ch], fastY[ch], targetGrDb, aFastStage);
            stepChain(slowS[ch], slowY[ch], targetGrDb, aSlowStage);
            y = w * fastY[ch] + (1.0 - w) * slowY[ch];
        }
        else
        {
            stepChain(relS[ch], relY[ch], targetGrDb, aRelStage);
            y = relY[ch];
        }
        lastY[ch] = y;
        return y;
    }

    // Push one sample through the 3-section image filter for one channel.
    inline double upsampleFilter(int ch, double x) noexcept
    {
        for (int sct = 0; sct < 3; ++sct)
        {
            double* z = uz[sct][ch];
            const double* c = ub[sct];
            const double y = c[0] * x + z[0];
            z[0] = c[1] * x - c[3] * y + z[1];
            z[1] = c[2] * x - c[4] * y;
            x = y;
        }
        return x;
    }

    //------------------------------------------------------------ core chunk
    void processChunk(const float* inL, const float* inR,
                      float* gainL, float* gainR, float* grDbOut, int n) noexcept
    {
        const float* det[2] = { inL, inR };

        // 1) Sidechain HPF (12 dB/oct), per channel, before detection.
        if (hpfOn)
        {
            float* dst[2] = { scL.data(), scR.data() };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = det[ch];
                for (int i = 0; i < n; ++i)
                {
                    const double x = (double) src[i];
                    const double y = hb0 * x + hpfZ1[ch];
                    hpfZ1[ch] = hb1 * x - ha1 * y + hpfZ2[ch];
                    hpfZ2[ch] = hb2 * x - ha2 * y;
                    dst[ch][i] = (float) y;
                }
                det[ch] = dst[ch];
            }
        }

        // 2) Optional 4x detector oversampling (fast attacks): zero-stuff by 4
        //    (input scaled by 4 to preserve level) + IIR image filter.
        const float* dbuf[2] = { det[0], det[1] };
        int detN  = n;
        int decim = 1;
        if (osActive)
        {
            float* dst[2] = { os4L.data(), os4R.data() };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = det[ch];
                float* d = dst[ch];
                for (int i = 0; i < n; ++i)
                {
                    d[4 * i]     = (float) upsampleFilter(ch, 4.0 * (double) src[i]);
                    d[4 * i + 1] = (float) upsampleFilter(ch, 0.0);
                    d[4 * i + 2] = (float) upsampleFilter(ch, 0.0);
                    d[4 * i + 3] = (float) upsampleFilter(ch, 0.0);
                }
                dbuf[ch] = d;
            }
            detN  = n * 4;
            decim = 4;
        }

        // 3) Detection + gain computer + ballistics at the detector rate;
        //    emit one control value per output sample (the last of each group
        //    of 4 when oversampled, so the control reflects all subsamples).
        const double link = (double) settings.linkAmount;
        int j = 0;
        for (int i = 0; i < detN; ++i)
        {
            double rmsDb[2], pkDb[2], crDb[2], detDb[2];
            for (int ch = 0; ch < 2; ++ch)
            {
                const double x  = (double) dbuf[ch][i];
                const double x2 = x * x;

                meanSq[ch] += aRms * (x2 - meanSq[ch]);
                const double ax = std::abs(x);
                peakEnv[ch] += (ax > peakEnv[ch] ? aPkAtt : aPkRel) * (ax - peakEnv[ch]);
                // Crest RMS: 5 ms rise, fall dB-rate-matched to the peak decay.
                crestMs[ch] += (x2 > crestMs[ch] ? aRms : aCrestMsFall) * (x2 - crestMs[ch]);

                rmsDb[ch] = 10.0 * std::log10(meanSq[ch] + kMsFloor) + kSineRmsCompDb;
                pkDb[ch]  = 20.0 * std::log10(peakEnv[ch] + kPkFloor);
                crDb[ch]  = 10.0 * std::log10(crestMs[ch] + kMsFloor) + kSineRmsCompDb;
                detDb[ch] = peakWeight * pkDb[ch] + (1.0 - peakWeight) * rmsDb[ch];
            }

            const double compDet = std::max(detDb[0], detDb[1]);
            const double compCr  = std::max(crDb[0],  crDb[1]);
            const double compPk  = std::max(pkDb[0],  pkDb[1]);

            for (int ch = 0; ch < 2; ++ch)
            {
                const double eff    = detDb[ch] + link * (compDet - detDb[ch]);
                const double target = staticGainReductionDb(eff, thresholdDb,
                                                            invRatio, kneeWidthDb);
                // Linked crest factor (peak - crest-RMS on the calibrated
                // scale; steady sine = 0 dB) drives the AUTO fast/slow mix.
                const double crest = (pkDb[ch] + link * (compPk - pkDb[ch]))
                                   - (crDb[ch] + link * (compCr - crDb[ch]));
                advanceBallistics(ch, target, crest);
            }

            if (i % decim == decim - 1)
            {
                gainL[j] = (float) grDbToLinearGain(lastY[0]);
                gainR[j] = (float) grDbToLinearGain(lastY[1]);
                if (grDbOut != nullptr)
                    grDbOut[j] = (float) std::max(lastY[0], lastY[1]);
                ++j;
            }
        }
    }
};

//==============================================================================
CompressorEngine::CompressorEngine() : impl(std::make_unique<Impl>()) {}
CompressorEngine::~CompressorEngine() = default;

void CompressorEngine::prepare(double maxSampleRate, int maxBlockSize)
{
    auto& s = *impl;
    s.allocate(maxSampleRate, maxBlockSize);   // the only allocating call
    s.updateStaticCurve();
    s.updateDetectorCoeffs();
    s.updateHpf(true);
    s.updateUpsampler();
    s.resetState();
}

void CompressorEngine::setSampleRate(double effectiveSampleRate)
{
    auto& s = *impl;
    if (effectiveSampleRate > 0.0)
        s.fs = effectiveSampleRate;
    // Allocation-free: recompute every rate-dependent coefficient. State is
    // held in the dB / envelope domain and carries across rate changes.
    s.updateDetectorCoeffs();
    s.updateHpf(false);
    s.updateUpsampler();
}

void CompressorEngine::reset()
{
    impl->resetState();
}

void CompressorEngine::setSettings(const CompressorSettings& ns)
{
    auto& s = *impl;
    if (s.haveSettings && settingsEqual(ns, s.settings))
        return; // called every block — nothing changed, nothing recomputed

    const bool first          = ! s.haveSettings;
    const bool relModeChanged = first || ns.autoRelease != s.settings.autoRelease;
    const bool hpfChanged     = first || ns.scHpfHz     != s.settings.scHpfHz;
    const bool hpfTurnedOn    = hpfChanged && ns.scHpfHz > 0.0f
                                && (first || s.settings.scHpfHz <= 0.0f);
    const bool wasOs          = s.osActive;

    s.settings     = ns;
    s.haveSettings = true;

    s.updateStaticCurve();
    s.updateDetectorCoeffs();          // also re-evaluates osActive from attackMs
    if (hpfChanged)
        s.updateHpf(hpfTurnedOn);      // clear filter state only off -> on

    if (s.osActive != wasOs)
        s.clearUpsamplerState();       // fresh image filter when 4x SC OS engages

    if (relModeChanged)
    {
        // Hand the current CV over so switching release mode is click-free.
        for (int ch = 0; ch < 2; ++ch)
        {
            const double y = s.lastY[ch];
            s.relS[ch] = s.relY[ch] = y;
            s.fastS[ch] = s.fastY[ch] = s.slowS[ch] = s.slowY[ch] = y;
        }
    }
}

void CompressorEngine::process(const float* inL, const float* inR,
                               float* gainL, float* gainR,
                               float* grDbOut, int numSamples)
{
    auto& s = *impl;
    if (numSamples <= 0)
        return;

    if (! s.prepared || inL == nullptr || inR == nullptr)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            gainL[i] = 1.0f;
            gainR[i] = 1.0f;
        }
        if (grDbOut != nullptr)
            for (int i = 0; i < numSamples; ++i)
                grDbOut[i] = 0.0f;
        return;
    }

    // Chunk to the prepared scratch capacity (defensive; hosts should not
    // exceed the prepared block size, but never trust them).
    int done = 0;
    while (done < numSamples)
    {
        const int n = std::min(numSamples - done, s.baseCapacity);
        s.processChunk(inL + done, inR + done,
                       gainL + done, gainR + done,
                       grDbOut != nullptr ? grDbOut + done : nullptr, n);
        done += n;
    }
}

float CompressorEngine::computeStaticGainReductionDb(float inputDbFS) const
{
    const auto& s = *impl;
    return (float) staticGainReductionDb((double) inputDbFS, s.thresholdDb,
                                         s.invRatio, s.kneeWidthDb);
}
} // namespace tk84
