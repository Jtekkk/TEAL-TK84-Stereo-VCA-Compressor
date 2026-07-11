// TEAL TK84 — offline DSP validation suite (agent T1).
//
// Acceptance gate for the spec numbers in TEAL-TK84-SPEC.md (§3–§7).
// Tests are written against the frozen public headers and the spec —
// tolerances encode the spec, not the current state of the implementation.
//
// Build: CMake target tk84_tests (JUCE console app linking all plugin
// sources). Exit code 0 only when every check passes.

#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace P = tk84::params;

// ============================================================================
// Tiny test framework
// ============================================================================
namespace tk84test
{
static int g_passed = 0;
static int g_failed = 0;

static bool checkTrue(const std::string& name, bool ok, int line, const std::string& detail = {})
{
    if (ok)
    {
        ++g_passed;
        std::printf("  PASS  %s\n", name.c_str());
    }
    else
    {
        ++g_failed;
        std::printf("  FAIL  %s (line %d)%s%s\n", name.c_str(), line,
                    detail.empty() ? "" : " — ", detail.c_str());
    }
    std::fflush(stdout);
    return ok;
}

static bool checkNear(const std::string& name, double actual, double expected, double tol, int line)
{
    const bool ok = std::isfinite(actual) && std::abs(actual - expected) <= tol;
    char buf[256];
    std::snprintf(buf, sizeof(buf), "expected %.6g +/- %.4g, actual %.6g (delta %.4g)",
                  expected, tol, actual, actual - expected);
    return checkTrue(name, ok, line, buf);
}

// NaN/Inf scan helper — used on every buffer the DSP produces.
static bool scanFinite(const std::string& name, const float* data, int n, int line)
{
    for (int i = 0; i < n; ++i)
        if (! std::isfinite(data[i]))
            return checkTrue(name, false, line,
                             "non-finite sample at index " + std::to_string(i));
    return checkTrue(name + " (finite)", true, line);
}

static bool scanFinite(const std::string& name, const std::vector<float>& v, int line)
{
    return scanFinite(name, v.data(), (int) v.size(), line);
}
} // namespace tk84test

#define CHECK(name, cond)                        tk84test::checkTrue((name), (cond), __LINE__)
#define CHECK_NEAR(name, actual, expected, tol)  tk84test::checkNear((name), (double) (actual), (double) (expected), (double) (tol), __LINE__)
#define CHECK_FINITE(name, buf)                  tk84test::scanFinite((name), (buf), __LINE__)

// ============================================================================
// Signal / measurement helpers (double precision)
// ============================================================================
namespace
{
constexpr double kSR = 48000.0;
constexpr int    kBlock = 512;

double dbToAmp(double db)   { return std::pow(10.0, db / 20.0); }
double ampToDb(double a)    { return 20.0 * std::log10(std::max(a, 1e-30)); }

struct SineGen
{
    SineGen(double freqHz, double sr)
        : inc(juce::MathConstants<double>::twoPi * freqHz / sr) {}

    float next(double amp)
    {
        const float v = (float) (amp * std::sin(phase));
        phase += inc;
        if (phase > juce::MathConstants<double>::twoPi)
            phase -= juce::MathConstants<double>::twoPi;
        return v;
    }

    double phase = 0.0, inc;
};

// Phase-continuous sine built from (durationSeconds, levelDbFS) segments.
// Returns the signal; segment start indices are appended to startIndices.
std::vector<float> sineSegments(double freqHz, double sr,
                                const std::vector<std::pair<double, double>>& segments,
                                std::vector<int>* startIndices = nullptr)
{
    SineGen gen(freqHz, sr);
    std::vector<float> out;
    for (const auto& seg : segments)
    {
        if (startIndices != nullptr)
            startIndices->push_back((int) out.size());
        const int n = (int) std::llround(seg.first * sr);
        const double amp = dbToAmp(seg.second);
        for (int i = 0; i < n; ++i)
            out.push_back(gen.next(amp));
    }
    return out;
}

std::vector<float> makeSine(double freqHz, double levelDbFS, double sr, double seconds)
{
    return sineSegments(freqHz, sr, { { seconds, levelDbFS } });
}

double meanOf(const std::vector<float>& v, int start, int n)
{
    double acc = 0.0;
    start = juce::jlimit(0, (int) v.size(), start);
    n = juce::jmin(n, (int) v.size() - start);
    for (int i = 0; i < n; ++i)
        acc += (double) v[(size_t) (start + i)];
    return n > 0 ? acc / n : 0.0;
}

double rmsOf(const std::vector<float>& v, int start, int n)
{
    double acc = 0.0;
    start = juce::jlimit(0, (int) v.size(), start);
    n = juce::jmin(n, (int) v.size() - start);
    for (int i = 0; i < n; ++i)
    {
        const double s = (double) v[(size_t) (start + i)];
        acc += s * s;
    }
    return n > 0 ? std::sqrt(acc / n) : 0.0;
}

double energyOf(const std::vector<float>& v, int start, int n)
{
    double acc = 0.0;
    start = juce::jlimit(0, (int) v.size(), start);
    n = juce::jmin(n, (int) v.size() - start);
    for (int i = 0; i < n; ++i)
    {
        const double s = (double) v[(size_t) (start + i)];
        acc += s * s;
    }
    return acc;
}

// Goertzel single-bin amplitude estimate (double precision throughout).
double goertzelAmp(const float* x, int n, double freqHz, double sr)
{
    const double w = juce::MathConstants<double>::twoPi * freqHz / sr;
    const double c = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double s0 = (double) x[i] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double power = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 2.0 * std::sqrt(std::max(0.0, power)) / (double) n;
}

// ---------------------------------------------------------------------------
// CompressorEngine drivers
// ---------------------------------------------------------------------------
struct EngineTrace
{
    std::vector<float> gainL, gainR, grDb;
};

void setupEngine(tk84::CompressorEngine& e, const tk84::CompressorSettings& s, double sr = kSR)
{
    e.prepare(sr, kBlock);
    e.setSampleRate(sr);
    e.setSettings(s);
    e.reset();
}

EngineTrace runEngine(tk84::CompressorEngine& e, const std::vector<float>& in)
{
    EngineTrace t;
    t.gainL.resize(in.size());
    t.gainR.resize(in.size());
    t.grDb.resize(in.size());

    for (int pos = 0; pos < (int) in.size(); pos += kBlock)
    {
        const int n = juce::jmin(kBlock, (int) in.size() - pos);
        e.process(in.data() + pos, in.data() + pos,
                  t.gainL.data() + pos, t.gainR.data() + pos,
                  t.grDb.data() + pos, n);
    }
    return t;
}

// GR from the mean linear gain over the last `seconds` of the trace.
double steadyGrFromGain(const std::vector<float>& gain, double sr, double seconds = 0.2)
{
    const int n = (int) std::llround(seconds * sr);
    const double meanGain = meanOf(gain, (int) gain.size() - n, n);
    return -ampToDb(meanGain);
}

// Seconds from startIdx until the trace first rises to >= target; -1 if never.
double timeToCrossUp(const std::vector<float>& v, int startIdx, double target, double sr)
{
    for (int i = startIdx; i < (int) v.size(); ++i)
        if ((double) v[(size_t) i] >= target)
            return (i - startIdx) / sr;
    return -1.0;
}

// Seconds from startIdx until the trace first falls to <= target; -1 if never.
double timeToCrossDown(const std::vector<float>& v, int startIdx, double target, double sr)
{
    for (int i = startIdx; i < (int) v.size(); ++i)
        if ((double) v[(size_t) i] <= target)
            return (i - startIdx) / sr;
    return -1.0;
}

// ---------------------------------------------------------------------------
// Processor drivers
// ---------------------------------------------------------------------------
void setChoiceParam(TK84AudioProcessor& p, const char* paramId, int index)
{
    auto* raw = p.apvts.getParameter(paramId);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(raw))
    {
        const int numChoices = choice->choices.size();
        choice->setValueNotifyingHost((float) index / (float) (numChoices - 1));
    }
    else if (auto* b = dynamic_cast<juce::AudioParameterBool*>(raw))
    {
        b->setValueNotifyingHost(index > 0 ? 1.0f : 0.0f);
    }
    else
    {
        jassertfalse; // unknown parameter id in test
    }
}

int rawIndex(TK84AudioProcessor& p, const char* paramId)
{
    return (int) std::lround(p.apvts.getRawParameterValue(paramId)->load());
}

// Feeds `in` (stereo, same signal both channels unless inR given) through the
// processor in kBlock chunks; returns the output (left, right).
void runProcessor(TK84AudioProcessor& p,
                  const std::vector<float>& inL, const std::vector<float>& inR,
                  std::vector<float>& outL, std::vector<float>& outR)
{
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    outL.resize(inL.size());
    outR.resize(inR.size());

    for (int pos = 0; pos < (int) inL.size(); pos += kBlock)
    {
        const int n = juce::jmin(kBlock, (int) inL.size() - pos);
        buf.clear();
        for (int i = 0; i < n; ++i)
        {
            buf.setSample(0, i, inL[(size_t) (pos + i)]);
            buf.setSample(1, i, inR[(size_t) (pos + i)]);
        }
        p.processBlock(buf, midi);
        for (int i = 0; i < n; ++i)
        {
            outL[(size_t) (pos + i)] = buf.getSample(0, i);
            outR[(size_t) (pos + i)] = buf.getSample(1, i);
        }
    }
}

std::vector<float> makeNoise(juce::Random& rng, double peakAmp, int numSamples)
{
    std::vector<float> v((size_t) numSamples);
    for (auto& s : v)
        s = (float) (peakAmp * (rng.nextDouble() * 2.0 - 1.0));
    return v;
}

// Configures a processor for a mathematically transparent path:
// threshold +10 dBFS, transient level 0 dB, output 0 dB, Clean, OS off, trim 0.
void makeTransparent(TK84AudioProcessor& p)
{
    setChoiceParam(p, P::bypass, 0);
    setChoiceParam(p, P::threshold, 25);      // +10 dBFS
    setChoiceParam(p, P::transLevel, 12);     // 0 dB
    setChoiceParam(p, P::transIntensity, 10); // 50 % (irrelevant at level 0)
    setChoiceParam(p, P::output, 20);         // 0 dB
    setChoiceParam(p, P::vcaMode, 1);         // Clean
    setChoiceParam(p, P::oversampling, 0);    // Off
    setChoiceParam(p, P::inputTrim, 12);      // 0 dB
    setChoiceParam(p, P::scHpf, 0);
}
} // namespace

// ============================================================================
// 1. STATIC CURVE
// ============================================================================
static void testStaticCurve()
{
    tk84::CompressorEngine eng;
    tk84::CompressorSettings s;
    s.thresholdDb = -20.0f;
    s.ratio       = 4.0f;
    s.attackMs    = 10.0f;
    s.releaseMs   = 200.0f;
    s.autoRelease = false;
    s.scHpfHz     = 0.0f;
    s.linkAmount  = 1.0f;
    setupEngine(eng, s);

    const double levels[] = { -30, -24, -22, -21, -20, -19, -18, -16, -12, -6 };

    for (const double level : levels)
    {
        eng.reset();
        const auto in = makeSine(1000.0, level, kSR, 1.0);
        const auto tr = runEngine(eng, in);

        const std::string tag = "static curve @ " + std::to_string((int) level) + " dBFS";
        CHECK_FINITE(tag + " gain", tr.gainL);
        CHECK_FINITE(tag + " grDb", tr.grDb);

        const double measured  = steadyGrFromGain(tr.gainL, kSR);
        const double predicted = (double) eng.computeStaticGainReductionDb((float) level);

        CHECK_NEAR(tag + " vs computeStaticGainReductionDb", measured, predicted, 0.1);

        if (level == -30.0)
            CHECK_NEAR("static curve GR(-30) == 0 dB", measured, 0.0, 0.05);
        if (level == -12.0)
            CHECK_NEAR("static curve GR(-12) vs analytic 8*(1-1/4)", measured, 6.0, 0.3);
    }
}

// ============================================================================
// 2. LIMIT (inf:1)
// ============================================================================
static void testLimitRatio()
{
    tk84::CompressorEngine eng;
    tk84::CompressorSettings s;
    s.thresholdDb = -20.0f;
    s.ratio       = P::kLimitRatio;
    s.attackMs    = 10.0f;
    s.releaseMs   = 200.0f;
    s.autoRelease = false;
    s.linkAmount  = 1.0f;
    setupEngine(eng, s);

    const auto in = makeSine(1000.0, -14.0, kSR, 1.5);
    const auto tr = runEngine(eng, in);

    CHECK_FINITE("limit gain", tr.gainL);
    const double measured = steadyGrFromGain(tr.gainL, kSR);
    CHECK_NEAR("limit GR @ -14 dBFS, thr -20, inf:1", measured, 6.0, 0.4);
}

// ============================================================================
// 3. ATTACK TIMING (63 % of final GR for a -40 -> -10 dBFS step, thr -20)
// ============================================================================
static void testAttackTiming()
{
    const double attacks[] = { 1.0, 10.0, 100.0 }; // ms

    for (const double atkMs : attacks)
    {
        tk84::CompressorEngine eng;
        tk84::CompressorSettings s;
        s.thresholdDb = -20.0f;
        s.ratio       = P::kLimitRatio; // inf:1
        s.attackMs    = (float) atkMs;
        s.releaseMs   = 200.0f;
        s.autoRelease = false;
        s.linkAmount  = 1.0f;
        setupEngine(eng, s);

        std::vector<int> starts;
        const auto in = sineSegments(1000.0, kSR,
                                     { { 0.5, -40.0 }, { 2.0, -10.0 } }, &starts);
        const int stepIdx = starts[1];

        const auto tr = runEngine(eng, in);
        const std::string tag = "attack " + std::to_string(atkMs) + " ms";
        CHECK_FINITE(tag + " grDb", tr.grDb);

        // Pre-step GR should be ~0; final GR from the last 0.2 s.
        const double grPre   = meanOf(tr.grDb, stepIdx - (int) (0.1 * kSR), (int) (0.1 * kSR));
        const double grFinal = meanOf(tr.grDb, (int) tr.grDb.size() - (int) (0.2 * kSR),
                                      (int) (0.2 * kSR));
        CHECK(tag + " develops GR after step", grFinal > 5.0);

        const double target = grPre + 0.63 * (grFinal - grPre);
        const double t63 = timeToCrossUp(tr.grDb, stepIdx, target, kSR) * 1000.0; // ms
        CHECK_NEAR(tag + " time to 63% of final GR (ms)", t63, atkMs, 0.30 * atkMs);
    }
}

// ============================================================================
// 4. RELEASE TIMING (recover 63 % after drop to -40 dBFS from ~10 dB GR)
// ============================================================================
static void testReleaseTiming()
{
    const double releases[] = { 100.0, 400.0, 1600.0 }; // ms

    for (const double relMs : releases)
    {
        tk84::CompressorEngine eng;
        tk84::CompressorSettings s;
        s.thresholdDb = -20.0f;
        s.ratio       = P::kLimitRatio;
        s.attackMs    = 10.0f;
        s.releaseMs   = (float) relMs;
        s.autoRelease = false;
        s.linkAmount  = 1.0f;
        setupEngine(eng, s);

        std::vector<int> starts;
        const double postSecs = juce::jmax(1.0, 5.0 * relMs / 1000.0);
        const auto in = sineSegments(1000.0, kSR,
                                     { { 2.0, -10.0 }, { postSecs, -40.0 } }, &starts);
        const int dropIdx = starts[1];

        const auto tr = runEngine(eng, in);
        const std::string tag = "release " + std::to_string(relMs) + " ms";
        CHECK_FINITE(tag + " grDb", tr.grDb);

        const double grAtDrop = meanOf(tr.grDb, dropIdx - (int) (0.005 * kSR),
                                       (int) (0.005 * kSR));
        CHECK_NEAR(tag + " settled GR before drop", grAtDrop, 10.0, 1.0);

        const double target = 0.37 * grAtDrop; // recovered 63 %
        const double t63 = timeToCrossDown(tr.grDb, dropIdx, target, kSR) * 1000.0; // ms
        CHECK_NEAR(tag + " time to recover 63% (ms)", t63, relMs, 0.30 * relMs);
    }
}

// ============================================================================
// 5. AUTO RELEASE (program-dependent: sustained input releases slower)
// ============================================================================
static void testAutoRelease()
{
    tk84::CompressorEngine eng;
    tk84::CompressorSettings s;
    s.thresholdDb = -20.0f;
    s.ratio       = P::kLimitRatio;
    s.attackMs    = 1.0f;
    s.autoRelease = true;
    s.linkAmount  = 1.0f;
    setupEngine(eng, s);

    auto measureRecoveryTo50 = [&eng] (double holdSecs) -> double
    {
        eng.reset();
        std::vector<int> starts;
        const auto in = sineSegments(1000.0, kSR,
                                     { { 0.3, -40.0 }, { holdSecs, -10.0 }, { 5.0, -40.0 } },
                                     &starts);
        const int dropIdx = starts[2];
        const auto tr = runEngine(eng, in);
        if (! CHECK_FINITE("auto release grDb (hold " + std::to_string(holdSecs) + " s)", tr.grDb))
            return -1.0;

        const double grAtDrop = meanOf(tr.grDb, dropIdx - (int) (0.002 * kSR),
                                       (int) (0.002 * kSR));
        if (grAtDrop < 1.0)
            return -1.0;
        return timeToCrossDown(tr.grDb, dropIdx, 0.5 * grAtDrop, kSR);
    };

    const double tBurst   = measureRecoveryTo50(0.05); // 50 ms burst
    const double tSustain = measureRecoveryTo50(3.0);  // 3 s sustain

    CHECK("auto release: burst recovery measured", tBurst > 0.0);
    CHECK("auto release: sustained recovery measured", tSustain > 0.0);

    char buf[128];
    std::snprintf(buf, sizeof(buf), "burst t50 = %.4f s, sustained t50 = %.4f s", tBurst, tSustain);
    std::printf("        %s\n", buf);
    CHECK("auto release: sustained >= 1.5x slower than burst",
          tBurst > 0.0 && tSustain >= 1.5 * tBurst);
}

// ============================================================================
// Synthetic kick pattern shared by transient tests
// ============================================================================
namespace
{
std::vector<float> makeKickPattern(std::vector<int>& kickStarts)
{
    const double lenSecs = 2.4;
    std::vector<float> v((size_t) (lenSecs * kSR), 0.0f);
    kickStarts.clear();

    for (int k = 0; k < 4; ++k)
    {
        const int start = (int) std::llround((0.3 + 0.5 * k) * kSR);
        kickStarts.push_back(start);
        const int kickLen = (int) (0.4 * kSR);
        for (int i = 0; i < kickLen && start + i < (int) v.size(); ++i)
        {
            const double t = i / kSR;
            const double env = std::exp(-t / 0.12);
            const double body = std::sin(juce::MathConstants<double>::twoPi * 55.0 * t);
            v[(size_t) (start + i)] += (float) (0.5 * env * body);
        }
    }
    return v;
}

void runShaper(tk84::TransientShaper& sh, std::vector<float>& l, std::vector<float>& r)
{
    for (int pos = 0; pos < (int) l.size(); pos += kBlock)
    {
        const int n = juce::jmin(kBlock, (int) l.size() - pos);
        sh.process(l.data() + pos, r.data() + pos, n);
    }
}
} // namespace

// ============================================================================
// 6. TRANSIENT NEUTRALITY (levelDb == 0 -> bit-exact pass-through)
// ============================================================================
static void testTransientNeutrality()
{
    tk84::TransientShaper sh;
    sh.prepare(kSR, kBlock);
    sh.setSampleRate(kSR);
    tk84::TransientSettings ts;
    ts.levelDb    = 0.0f;
    ts.intensity  = 0.5f;
    ts.linkAmount = 1.0f;
    sh.setSettings(ts);
    sh.reset();

    std::vector<int> starts;
    const auto dry = makeKickPattern(starts);
    auto l = dry;
    auto r = dry;
    runShaper(sh, l, r);

    CHECK_FINITE("transient neutrality output L", l);
    bool exactL = true, exactR = true;
    int firstBadL = -1, firstBadR = -1;
    for (size_t i = 0; i < dry.size(); ++i)
    {
        if (l[i] != dry[i] && exactL) { exactL = false; firstBadL = (int) i; }
        if (r[i] != dry[i] && exactR) { exactR = false; firstBadR = (int) i; }
    }
    CHECK("transient level 0 dB is bit-exact (L)",
          exactL || (std::printf("        first mismatch L at %d\n", firstBadL), false));
    CHECK("transient level 0 dB is bit-exact (R)",
          exactR || (std::printf("        first mismatch R at %d\n", firstBadR), false));
}

// ============================================================================
// 7. TRANSIENT ACTION (+6 dB boosts onsets, -6 dB tames them; sustain unity)
// ============================================================================
static void testTransientAction()
{
    std::vector<int> starts;
    const auto dry = makeKickPattern(starts);

    auto runWithLevel = [&dry] (float levelDb, std::vector<float>& outL)
    {
        tk84::TransientShaper sh;
        sh.prepare(kSR, kBlock);
        sh.setSampleRate(kSR);
        tk84::TransientSettings ts;
        ts.levelDb    = levelDb;
        ts.intensity  = 0.5f;
        ts.linkAmount = 1.0f;
        sh.setSettings(ts);
        sh.reset();

        outL = dry;
        auto outR = dry;
        runShaper(sh, outL, outR);
    };

    std::vector<float> boost, cut;
    runWithLevel(+6.0f, boost);
    runWithLevel(-6.0f, cut);

    CHECK_FINITE("transient +6 output", boost);
    CHECK_FINITE("transient -6 output", cut);

    const int onsetLen   = (int) (0.010 * kSR); // first 10 ms
    const int sustainOff = (int) (0.100 * kSR); // 100..200 ms after onset
    const int sustainLen = (int) (0.100 * kSR);

    // Skip the first kick (internal state warmup); assess kicks 2..4.
    for (size_t k = 1; k < starts.size(); ++k)
    {
        const int st = starts[k];
        const std::string tag = "kick " + std::to_string(k + 1);

        const double dryOnset = energyOf(dry, st, onsetLen);
        const double boostOnset = energyOf(boost, st, onsetLen);
        const double cutOnset = energyOf(cut, st, onsetLen);

        char buf[160];
        std::snprintf(buf, sizeof(buf), "onset energy ratio: +6 dB -> %.3f, -6 dB -> %.3f",
                      boostOnset / dryOnset, cutOnset / dryOnset);
        std::printf("        %s %s\n", tag.c_str(), buf);

        CHECK(tag + " +6 dB onset energy ratio > 1.15", boostOnset > 1.15 * dryOnset);
        CHECK(tag + " -6 dB onset energy ratio < 0.9", cutOnset < 0.9 * dryOnset);

        const double drySus = energyOf(dry, st + sustainOff, sustainLen);
        const double boostSusDb = 10.0 * std::log10(energyOf(boost, st + sustainOff, sustainLen) / drySus);
        const double cutSusDb = 10.0 * std::log10(energyOf(cut, st + sustainOff, sustainLen) / drySus);

        CHECK_NEAR(tag + " +6 dB sustain unchanged (dB)", boostSusDb, 0.0, 0.5);
        CHECK_NEAR(tag + " -6 dB sustain unchanged (dB)", cutSusDb, 0.0, 0.5);
    }
}

// ============================================================================
// 8. VCA THD (modelled: H3-dominant, 0.005 % <= THD <= 0.06 % @ 10 dB GR;
//    Clean: bit-exact)
// ============================================================================
static void testVcaThd()
{
    const double warmSecs = 0.2;
    const double measSecs = 0.5;
    const int total = (int) ((warmSecs + measSecs) * kSR);

    const auto dry = makeSine(1000.0, -18.0, kSR, (warmSecs + measSecs));
    std::vector<float> grDb((size_t) total, 10.0f);

    // Modelled VCA
    {
        tk84::VCAModel vca;
        vca.prepare(kSR);
        vca.setSampleRate(kSR);
        vca.setClean(false);
        vca.reset();

        auto l = dry;
        auto r = dry;
        for (int pos = 0; pos < total; pos += kBlock)
        {
            const int n = juce::jmin(kBlock, total - pos);
            vca.process(l.data() + pos, r.data() + pos, grDb.data() + pos, n);
        }
        CHECK_FINITE("VCA modelled output", l);

        const int measStart = (int) (warmSecs * kSR);
        const int measLen   = (int) (measSecs * kSR);
        const float* seg = l.data() + measStart;

        const double h1 = goertzelAmp(seg, measLen, 1000.0, kSR);
        const double h2 = goertzelAmp(seg, measLen, 2000.0, kSR);
        const double h3 = goertzelAmp(seg, measLen, 3000.0, kSR);
        const double h4 = goertzelAmp(seg, measLen, 4000.0, kSR);
        const double h5 = goertzelAmp(seg, measLen, 5000.0, kSR);

        const double thd = std::sqrt(h2 * h2 + h3 * h3 + h4 * h4 + h5 * h5)
                           / std::max(h1, 1e-30);

        std::printf("        H1 %.3e | H2 %.3e H3 %.3e H4 %.3e H5 %.3e | THD %.5f %%\n",
                    h1, h2, h3, h4, h5, thd * 100.0);

        CHECK("VCA fundamental present", h1 > 0.5 * dbToAmp(-18.0));
        CHECK("VCA H3 dominant harmonic", h3 > h2 && h3 > h4 && h3 > h5);
        CHECK("VCA THD <= 0.06 %", thd <= 0.0006);
        CHECK("VCA THD >= 0.005 % (colour model active)", thd >= 0.00005);
    }

    // Clean mode: bit-exact pass-through
    {
        tk84::VCAModel vca;
        vca.prepare(kSR);
        vca.setSampleRate(kSR);
        vca.setClean(true);
        vca.reset();

        auto l = dry;
        auto r = dry;
        for (int pos = 0; pos < total; pos += kBlock)
        {
            const int n = juce::jmin(kBlock, total - pos);
            vca.process(l.data() + pos, r.data() + pos, grDb.data() + pos, n);
        }

        bool exact = true;
        int firstBad = -1;
        for (int i = 0; i < total; ++i)
            if (l[(size_t) i] != dry[(size_t) i] || r[(size_t) i] != dry[(size_t) i])
            {
                exact = false;
                firstBad = i;
                break;
            }
        if (! exact)
            std::printf("        clean-mode first mismatch at %d\n", firstBad);
        CHECK("VCA Clean mode is bit-exact", exact);
    }
}

// ============================================================================
// 9. LATENCY + BYPASS NULL (processor level, OS Off / 2x / 4x)
// ============================================================================
static void testLatencyAndBypassNull()
{
    TK84AudioProcessor proc;
    proc.setPlayConfigDetails(2, 2, kSR, kBlock);
    proc.prepareToPlay(kSR, kBlock);

    juce::Random rng(0x7EA184);

    auto settleBlocks = [&proc] (int numBlocks)
    {
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        for (int b = 0; b < numBlocks; ++b)
        {
            buf.clear();
            proc.processBlock(buf, midi);
        }
    };

    // ---- latency reporting per OS mode ----
    setChoiceParam(proc, P::oversampling, 0);
    settleBlocks(2);
    const int lat0 = proc.getLatencySamples();

    setChoiceParam(proc, P::oversampling, 1);
    settleBlocks(2);
    const int lat2 = proc.getLatencySamples();

    setChoiceParam(proc, P::oversampling, 2);
    settleBlocks(2);
    const int lat4 = proc.getLatencySamples();

    std::printf("        latency: OS off %d, 2x %d, 4x %d samples\n", lat0, lat2, lat4);
    CHECK("latency OS off == 0", lat0 == 0);
    CHECK("latency 2x > 0", lat2 > 0);
    CHECK("latency 4x > latency 2x", lat4 > lat2);

    // ---- bypass null per OS mode ----
    setChoiceParam(proc, P::bypass, 1);

    for (int osChoice = 0; osChoice <= 2; ++osChoice)
    {
        setChoiceParam(proc, P::oversampling, osChoice);

        const int settleSamples = (int) (0.3 * kSR); // 300 ms noise to settle
        const int verifySamples = kBlock * 20;
        const int total = settleSamples + verifySamples;

        std::vector<float> inL = makeNoise(rng, 0.5, total);
        std::vector<float> inR = makeNoise(rng, 0.5, total);
        std::vector<float> outL, outR;
        runProcessor(proc, inL, inR, outL, outR);

        const int latency = proc.getLatencySamples();
        const std::string tag = "bypass null OS choice " + std::to_string(osChoice)
                                + " (latency " + std::to_string(latency) + ")";
        CHECK_FINITE(tag + " output", outL);

        double maxDiff = 0.0;
        const int start = settleSamples + latency;
        for (int g = start; g < total; ++g)
        {
            maxDiff = std::max(maxDiff, std::abs((double) outL[(size_t) g]
                                                 - (double) inL[(size_t) (g - latency)]));
            maxDiff = std::max(maxDiff, std::abs((double) outR[(size_t) g]
                                                 - (double) inR[(size_t) (g - latency)]));
        }
        CHECK_NEAR(tag + " max |out - delayed in|", maxDiff, 0.0, 1.0e-5);
    }

    setChoiceParam(proc, P::bypass, 0);
}

// ============================================================================
// 10. TRANSPARENCY (bypass off, nothing engaged -> exact pass)
// ============================================================================
static void testTransparency()
{
    TK84AudioProcessor proc;
    proc.setPlayConfigDetails(2, 2, kSR, kBlock);
    proc.prepareToPlay(kSR, kBlock);
    makeTransparent(proc);

    juce::Random rng(0x1234);
    const int total = kBlock * 40;
    const auto inL = makeNoise(rng, dbToAmp(-20.0), total);
    const auto inR = makeNoise(rng, dbToAmp(-20.0), total);
    std::vector<float> outL, outR;
    runProcessor(proc, inL, inR, outL, outR);

    CHECK_FINITE("transparency output L", outL);
    CHECK_FINITE("transparency output R", outR);

    double maxDiff = 0.0;
    for (int i = kBlock; i < total; ++i) // skip the first block (startup)
    {
        maxDiff = std::max(maxDiff, std::abs((double) outL[(size_t) i] - (double) inL[(size_t) i]));
        maxDiff = std::max(maxDiff, std::abs((double) outR[(size_t) i] - (double) inR[(size_t) i]));
    }
    CHECK_NEAR("transparent path passes -20 dBFS noise", maxDiff, 0.0, 1.0e-6);
}

// ============================================================================
// 11. OUTPUT GAIN (+6 detent -> +6.02 dB measured level change)
// ============================================================================
static void testOutputGain()
{
    TK84AudioProcessor proc;
    proc.setPlayConfigDetails(2, 2, kSR, kBlock);
    proc.prepareToPlay(kSR, kBlock);
    makeTransparent(proc);

    const auto in = makeSine(1000.0, -20.0, kSR, 0.5);
    std::vector<float> outL, outR;

    setChoiceParam(proc, P::output, 20); // 0 dB
    runProcessor(proc, in, in, outL, outR);
    const double ref = rmsOf(outL, (int) outL.size() - (int) (0.2 * kSR), (int) (0.2 * kSR));

    setChoiceParam(proc, P::output, 26); // +6 dB
    runProcessor(proc, in, in, outL, outR);
    CHECK_FINITE("output gain run", outL);
    const double boosted = rmsOf(outL, (int) outL.size() - (int) (0.2 * kSR), (int) (0.2 * kSR));

    const double deltaDb = 20.0 * std::log10(boosted / std::max(ref, 1e-30));
    CHECK_NEAR("output +6 detent level change (dB)", deltaDb, 6.02, 0.05);
}

// ============================================================================
// 12. GR METER BALLISTICS
// ============================================================================
static void testGrMeter()
{
    tk84::GRMeterBallistics meter;
    meter.prepare(kSR);
    meter.setSampleRate(kSR);
    meter.setPeakHoldEnabled(true);
    meter.reset();

    auto feed = [&meter] (float grValue, double seconds)
    {
        std::vector<float> block((size_t) kBlock, grValue);
        int remaining = (int) std::llround(seconds * kSR);
        while (remaining > 0)
        {
            const int n = juce::jmin(kBlock, remaining);
            meter.process(block.data(), n);
            remaining -= n;
        }
    };

    // Instant attack: constant 10 dB GR jumps the ladder immediately.
    feed(10.0f, 0.010);
    CHECK_NEAR("GR meter instant attack to 10 dB", meter.currentDb(), 10.0, 0.1);
    CHECK_NEAR("GR meter peak hold captures 10 dB", meter.peakHoldDb(), 10.0, 0.1);

    // Release: 300 ms per 10 dB -> after 100 ms of zeros, ~6.67 dB.
    feed(0.0f, 0.100);
    CHECK_NEAR("GR meter fallback after 100 ms (300 ms / 10 dB law)",
               meter.currentDb(), 6.667, 0.2 * 6.667);

    // Peak hold: still ~10 dB at 1.3 s after the peak (hold is 1.5 s)...
    feed(0.0f, 1.200); // total zeros: 1.3 s
    const double heldPeak = meter.peakHoldDb();
    CHECK_NEAR("GR meter peak still held at 1.3 s", heldPeak, 10.0, 0.1);

    // ...and decayed by 3.0 s after the peak.
    feed(0.0f, 1.700); // total zeros: 3.0 s
    const double latePeak = meter.peakHoldDb();
    std::printf("        peak hold: 1.3 s -> %.3f dB, 3.0 s -> %.3f dB\n", heldPeak, latePeak);
    CHECK("GR meter peak decays after 1.5 s hold", latePeak < heldPeak - 0.5);
    CHECK_NEAR("GR meter ballistic value returned to 0", meter.currentDb(), 0.0, 0.1);

    // Peak hold disabled -> reports 0.
    tk84::GRMeterBallistics meter2;
    meter2.prepare(kSR);
    meter2.setSampleRate(kSR);
    meter2.setPeakHoldEnabled(false);
    meter2.reset();
    {
        std::vector<float> block((size_t) kBlock, 10.0f);
        for (int b = 0; b < 20; ++b)
            meter2.process(block.data(), kBlock);
    }
    CHECK_NEAR("GR meter peak hold disabled -> 0", meter2.peakHoldDb(), 0.0, 1.0e-6);
}

// ============================================================================
// 13. VU METER (ANSI ballistics) + PEAK LED
// ============================================================================
static void testVuMeter()
{
    // ---- needle ballistics: -18 dBFS sine at -18 dBFS reference -> 0 VU ----
    {
        tk84::VUMeterBallistics vu;
        vu.prepare(kSR);
        vu.setReferenceDbFS(-18.0f);
        vu.reset();

        const int blockLen = 480; // 10 ms blocks for clean time sampling
        const auto in = makeSine(1000.0, -18.0, kSR, 2.0);

        double vuAt300 = -999.0;
        double vuMax = -999.0;
        double vuFinal = -999.0;
        const int total = (int) in.size();

        for (int pos = 0; pos < total; pos += blockLen)
        {
            const int n = juce::jmin(blockLen, total - pos);
            vu.process(in.data() + pos, in.data() + pos, n);
            const double v = (double) vu.vuDbL();
            vuMax = std::max(vuMax, v);
            const int endSample = pos + n;
            if (endSample == (int) (0.3 * kSR))
                vuAt300 = v;
            vuFinal = v;
        }

        std::printf("        VU: at 300 ms %.3f, max %.3f, final %.3f VU dB\n",
                    vuAt300, vuMax, vuFinal);
        CHECK_NEAR("VU reads ~0 VU at 300 ms (99 % deflection)", vuAt300, 0.0, 0.25);
        CHECK("VU overshoot <= +0.25 VU dB over 2 s", vuMax <= 0.25);
        CHECK_NEAR("VU settles at 0 VU", vuFinal, 0.0, 0.1);
        CHECK_NEAR("VU channels match (shared signal)", vu.vuDbR(), vuFinal, 0.05);
    }

    // ---- peak LED: 0.99 amplitude burst -> LED on, ~2 s hold ----
    {
        tk84::VUMeterBallistics vu;
        vu.prepare(kSR);
        vu.setReferenceDbFS(-18.0f);
        vu.reset();

        auto feedSine = [&vu] (double amp, double seconds)
        {
            SineGen gen(1000.0, kSR);
            std::vector<float> block((size_t) kBlock);
            int remaining = (int) std::llround(seconds * kSR);
            while (remaining > 0)
            {
                const int n = juce::jmin(kBlock, remaining);
                for (int i = 0; i < n; ++i)
                    block[(size_t) i] = gen.next(amp);
                vu.process(block.data(), block.data(), n);
                remaining -= n;
            }
        };

        feedSine(0.99, 0.050); // ~-0.09 dBFS burst, above the -0.3 dBFS LED point
        CHECK("peak LED L lights on 0.99 burst", vu.peakLedL());
        CHECK("peak LED R lights on 0.99 burst", vu.peakLedR());

        feedSine(0.0, 1.700); // 1.7 s after burst end: within the 2 s hold
        CHECK("peak LED still held at 1.7 s", vu.peakLedL());

        feedSine(0.0, 1.800); // 3.5 s after burst end: hold expired
        CHECK("peak LED off by 3.5 s", ! vu.peakLedL() && ! vu.peakLedR());
    }
}

// ============================================================================
// 14. STATE ROUNDTRIP + PRESETS + A/B
// ============================================================================
static void testStateRoundtrip()
{
    // ---- full state roundtrip through get/setStateInformation ----
    {
        TK84AudioProcessor proc;

        const std::vector<std::pair<const char*, int>> nonDefaults = {
            { P::threshold, 5 },  { P::ratio, 6 },          { P::attack, 2 },
            { P::release, 1 },    { P::transLevel, 20 },    { P::transIntensity, 15 },
            { P::output, 30 },    { P::scHpf, 4 },          { P::stereoLink, 1 },
            { P::inputTrim, 4 },  { P::vuRef, 2 },          { P::grRange, 1 },
            { P::vcaMode, 1 },    { P::oversampling, 1 },   { P::bypass, 1 },
            { P::grPeakHold, 0 },
        };
        const std::vector<std::pair<const char*, int>> scrambled = {
            { P::threshold, 15 }, { P::ratio, 3 },          { P::attack, 5 },
            { P::release, 7 },    { P::transLevel, 12 },    { P::transIntensity, 10 },
            { P::output, 20 },    { P::scHpf, 0 },          { P::stereoLink, 0 },
            { P::inputTrim, 12 }, { P::vuRef, 1 },          { P::grRange, 0 },
            { P::vcaMode, 0 },    { P::oversampling, 0 },   { P::bypass, 0 },
            { P::grPeakHold, 1 },
        };

        for (const auto& [id, idx] : nonDefaults)
            setChoiceParam(proc, id, idx);

        juce::MemoryBlock state;
        proc.getStateInformation(state);
        CHECK("state blob non-empty", state.getSize() > 0);

        for (const auto& [id, idx] : scrambled)
            setChoiceParam(proc, id, idx);

        proc.setStateInformation(state.getData(), (int) state.getSize());

        for (const auto& [id, idx] : nonDefaults)
        {
            const int got = rawIndex(proc, id);
            CHECK(std::string("state restore: ") + id + " == " + std::to_string(idx)
                      + " (got " + std::to_string(got) + ")",
                  got == idx);
        }
    }

    // ---- factory presets + A/B compare ----
    {
        TK84AudioProcessor proc;
        auto& pm = proc.presets();

        CHECK("preset bank has multiple factory presets", pm.getNumFactoryPresets() > 1);
        CHECK("initial active slot is A (0)", pm.getActiveSlot() == 0);

        pm.applyFactoryPreset(1);
        CHECK("factory preset 1 name non-empty", pm.getFactoryPresetName(1).isNotEmpty());
        CHECK("factory preset 1 sets ratio index 1 (2:1)", rawIndex(proc, P::ratio) == 1);
        CHECK("last applied factory preset == 1", pm.getLastAppliedFactoryPreset() == 1);

        // Modify slot A, switch to B, modify B, switch back -> A restored.
        setChoiceParam(proc, P::threshold, 3);
        pm.setActiveSlot(1);
        CHECK("active slot is B after switch", pm.getActiveSlot() == 1);

        setChoiceParam(proc, P::threshold, 8);
        pm.setActiveSlot(0);
        CHECK("active slot is A after switch back", pm.getActiveSlot() == 0);
        CHECK("slot A restored (threshold idx 3)", rawIndex(proc, P::threshold) == 3);

        // copyActiveToOther duplicates A into B.
        pm.copyActiveToOther();
        pm.setActiveSlot(1);
        CHECK("copyActiveToOther duplicated A into B (threshold idx 3)",
              rawIndex(proc, P::threshold) == 3);
    }
}

// ============================================================================
// 15. SIDECHAIN HPF (185 Hz reduces GR at 40 Hz, leaves 1 kHz alone)
// ============================================================================
static void testSidechainHpf()
{
    auto measureGr = [] (double freqHz, float hpfHz) -> double
    {
        tk84::CompressorEngine eng;
        tk84::CompressorSettings s;
        s.thresholdDb = -25.0f;
        s.ratio       = 4.0f;
        s.attackMs    = 10.0f;
        s.releaseMs   = 200.0f;
        s.autoRelease = false;
        s.scHpfHz     = hpfHz;
        s.linkAmount  = 1.0f;
        setupEngine(eng, s);

        const auto in = makeSine(freqHz, -12.0, kSR, 1.5);
        const auto tr = runEngine(eng, in);
        CHECK_FINITE("SC HPF gain (" + std::to_string((int) freqHz) + " Hz, hpf "
                         + std::to_string((int) hpfHz) + ")",
                     tr.gainL);
        return steadyGrFromGain(tr.gainL, kSR);
    };

    const double gr40Off = measureGr(40.0, 0.0f);
    const double gr40Hpf = measureGr(40.0, 185.0f);
    std::printf("        40 Hz GR: HPF off %.2f dB, HPF 185 Hz %.2f dB\n", gr40Off, gr40Hpf);
    CHECK("40 Hz GR with HPF off is substantial", gr40Off > 6.0);
    CHECK("SC HPF 185 Hz reduces 40 Hz GR by >= 6 dB", gr40Off - gr40Hpf >= 6.0);

    const double gr1kOff = measureGr(1000.0, 0.0f);
    const double gr1kHpf = measureGr(1000.0, 185.0f);
    CHECK_NEAR("1 kHz GR unaffected by SC HPF (dB)", gr1kHpf, gr1kOff, 0.3);
}

// ============================================================================
// 16. FAST-ATTACK SC OVERSAMPLING SMOKE (0.05 ms attack, 8 kHz)
// ============================================================================
static void testFastAttackSmoke()
{
    tk84::CompressorEngine eng;
    tk84::CompressorSettings s;
    s.thresholdDb = -20.0f;
    s.ratio       = P::kLimitRatio;
    s.attackMs    = 0.05f; // engages automatic 4x sidechain oversampling
    s.releaseMs   = 200.0f;
    s.autoRelease = false;
    s.linkAmount  = 1.0f;
    setupEngine(eng, s);

    const auto in = makeSine(8000.0, -10.0, kSR, 1.0);
    const auto tr = runEngine(eng, in);

    CHECK_FINITE("fast-attack gainL", tr.gainL);
    CHECK_FINITE("fast-attack gainR", tr.gainR);
    CHECK_FINITE("fast-attack grDb", tr.grDb);

    const double measured  = steadyGrFromGain(tr.gainL, kSR);
    const double predicted = (double) eng.computeStaticGainReductionDb(-10.0f);
    CHECK_NEAR("fast-attack 8 kHz steady GR vs static curve", measured, predicted, 0.75);
}

// ============================================================================
// 17. Oversized block — host delivers more than prepareToPlay's samplesPerBlock.
//     Regression for the maxBlock-slice heap-overrun fix. Runs one giant block
//     (4x the prepared size) in every OS mode and requires finite output that
//     matches a chunked-through reference (processing must be block-invariant).
// ============================================================================
static void testOversizedBlock()
{
    for (int osChoice = 0; osChoice <= 2; ++osChoice)
    {
        const int big = kBlock * 4 + 37; // deliberately not a multiple of kBlock

        // Reference: same input processed in normal kBlock slices.
        TK84AudioProcessor ref;
        ref.setPlayConfigDetails(2, 2, kSR, kBlock);
        ref.prepareToPlay(kSR, kBlock);
        setChoiceParam(ref, P::oversampling, osChoice);
        setChoiceParam(ref, P::threshold, 8); // -24 dBFS -> real GR
        juce::Random rng(0x0DDBA11 + osChoice);
        std::vector<float> inL = makeNoise(rng, 0.4, big);
        std::vector<float> inR = makeNoise(rng, 0.4, big);
        std::vector<float> refL, refR;
        runProcessor(ref, inL, inR, refL, refR);

        // One oversized processBlock call through a freshly-prepared processor.
        TK84AudioProcessor proc;
        proc.setPlayConfigDetails(2, 2, kSR, kBlock);
        proc.prepareToPlay(kSR, kBlock);
        setChoiceParam(proc, P::oversampling, osChoice);
        setChoiceParam(proc, P::threshold, 8);

        juce::AudioBuffer<float> buf(2, big);
        for (int i = 0; i < big; ++i)
        {
            buf.setSample(0, i, inL[(size_t) i]);
            buf.setSample(1, i, inR[(size_t) i]);
        }
        juce::MidiBuffer midi;
        proc.processBlock(buf, midi); // must not overrun any maxBlock scratch

        std::vector<float> outL((size_t) big), outR((size_t) big);
        for (int i = 0; i < big; ++i) { outL[(size_t) i] = buf.getSample(0, i);
                                        outR[(size_t) i] = buf.getSample(1, i); }

        const std::string tag = "oversized block OS " + std::to_string(osChoice);
        CHECK_FINITE(tag + " output L", outL);
        CHECK_FINITE(tag + " output R", outR);

        double maxDiff = 0.0;
        for (int i = 0; i < big; ++i)
            maxDiff = std::max(maxDiff, std::abs((double) outL[(size_t) i]
                                                 - (double) refL[(size_t) i]));
        CHECK_NEAR(tag + " matches chunked reference", maxDiff, 0.0, 1.0e-4);
    }
}

// ============================================================================
// 18. NaN/Inf recovery — a poisoned input block must not permanently latch the
//     envelope followers. Regression for the input-sanitize fix.
// ============================================================================
static void testNanRecovery()
{
    TK84AudioProcessor proc;
    proc.setPlayConfigDetails(2, 2, kSR, kBlock);
    proc.prepareToPlay(kSR, kBlock);
    setChoiceParam(proc, P::threshold, 8); // -24 dBFS
    juce::MidiBuffer midi;

    // One block containing NaN and Inf samples.
    juce::AudioBuffer<float> bad(2, kBlock);
    juce::Random rng(0xBADF00D);
    for (int i = 0; i < kBlock; ++i)
    {
        float v = (float) (0.3 * (rng.nextDouble() * 2.0 - 1.0));
        if (i % 32 == 0)  v = std::numeric_limits<float>::quiet_NaN();
        if (i % 32 == 16) v = std::numeric_limits<float>::infinity();
        bad.setSample(0, i, v);
        bad.setSample(1, i, v);
    }
    proc.processBlock(bad, midi);

    // The plugin must recover: subsequent clean blocks produce finite output
    // and a real signal (not stuck at zero / NaN).
    double energyAfter = 0.0;
    for (int b = 0; b < 40; ++b)
    {
        juce::AudioBuffer<float> good(2, kBlock);
        for (int i = 0; i < kBlock; ++i)
        {
            const float v = (float) (0.3 * (rng.nextDouble() * 2.0 - 1.0));
            good.setSample(0, i, v);
            good.setSample(1, i, v);
        }
        proc.processBlock(good, midi);
        std::vector<float> o((size_t) kBlock);
        for (int i = 0; i < kBlock; ++i) o[(size_t) i] = good.getSample(0, i);
        CHECK_FINITE("post-NaN block output", o);
        if (b >= 30)
            for (int i = 0; i < kBlock; ++i)
                energyAfter += (double) good.getSample(0, i) * good.getSample(0, i);
    }
    CHECK("plugin passes real signal after NaN input (not silenced)", energyAfter > 1.0e-3);
}

// ============================================================================
// main
// ============================================================================
struct NamedTest
{
    const char* name;
    void (*fn)();
};

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::printf("TEAL TK84 — offline DSP validation suite\n");
    std::printf("========================================\n");

    const NamedTest tests[] = {
        { "1. Static transfer curve",            &testStaticCurve },
        { "2. Limit (inf:1) ratio",              &testLimitRatio },
        { "3. Attack timing",                    &testAttackTiming },
        { "4. Release timing",                   &testReleaseTiming },
        { "5. Auto (program-dependent) release", &testAutoRelease },
        { "6. Transient stage neutrality",       &testTransientNeutrality },
        { "7. Transient stage action",           &testTransientAction },
        { "8. VCA colour THD",                   &testVcaThd },
        { "9. Latency + bypass null",            &testLatencyAndBypassNull },
        { "10. Transparency",                    &testTransparency },
        { "11. Output gain",                     &testOutputGain },
        { "12. GR meter ballistics",             &testGrMeter },
        { "13. VU meter ballistics + peak LED",  &testVuMeter },
        { "14. State roundtrip / presets / A-B", &testStateRoundtrip },
        { "15. Sidechain HPF",                   &testSidechainHpf },
        { "16. Fast-attack SC oversampling",     &testFastAttackSmoke },
        { "17. Oversized host block",            &testOversizedBlock },
        { "18. NaN/Inf input recovery",          &testNanRecovery },
    };

    for (const auto& t : tests)
    {
        std::printf("\n[TEST] %s\n", t.name);
        try
        {
            t.fn();
        }
        catch (const std::exception& e)
        {
            tk84test::checkTrue(std::string(t.name) + " threw an exception",
                                false, __LINE__, e.what());
        }
        catch (...)
        {
            tk84test::checkTrue(std::string(t.name) + " threw an unknown exception",
                                false, __LINE__);
        }
    }

    std::printf("\n========================================\n");
    std::printf("Total: %d passed, %d failed\n", tk84test::g_passed, tk84test::g_failed);
    return tk84test::g_failed == 0 ? 0 : 1;
}
