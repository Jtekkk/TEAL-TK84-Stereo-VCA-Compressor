#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

// TEAL TK84 — parameter contract (frozen; see DESIGN-NOTES.md).
// Every front-panel control is stepped: all stepped parameters are exposed as
// juce::AudioParameterChoice so hosts see discrete/enumerated values and
// automation snaps to detents (spec §3, §8).
namespace tk84::params
{
inline constexpr auto threshold      = "threshold";       // 26 detents, -40..+10 dBFS, 2 dB
inline constexpr auto ratio          = "ratio";           // 8 pos, 1.5:1 .. inf:1
inline constexpr auto attack         = "attack";          // 8 pos, 0.05..100 ms
inline constexpr auto release        = "release";         // 7 pos + Auto (index 7)
inline constexpr auto transLevel     = "trans_level";     // 25 detents, -12..+12 dB, 1 dB
inline constexpr auto transIntensity = "trans_intensity"; // 21 detents, 0..100 %, 5 %
inline constexpr auto output         = "output";          // 41 detents, -20..+20 dB, 1 dB
inline constexpr auto bypass         = "bypass";          // hard bypass, delay-compensated
inline constexpr auto scHpf          = "sc_hpf";          // Off/60/90/120/185 Hz
inline constexpr auto stereoLink     = "stereo_link";     // 100/50/0 %
inline constexpr auto inputTrim      = "input_trim";      // 25 detents, +/-6 dB, 0.5 dB
inline constexpr auto vuRef          = "vu_ref";          // 0 VU = -20/-18/-14 dBFS
inline constexpr auto grRange        = "gr_range";        // x1 / x0.5 meter range
inline constexpr auto vcaMode        = "vca_mode";        // VCA (modelled) / Clean
inline constexpr auto oversampling   = "oversampling";    // Off / 2x / 4x signal path
inline constexpr auto grPeakHold     = "gr_peak_hold";    // peak-hold defeat (spec §4.1)

inline constexpr float kLimitRatio        = 1000.0f; // "inf:1" sentinel
inline constexpr float kDetectorRefDbFS   = -18.0f;  // 0 dB detector ref = -18 dBFS sine RMS
inline constexpr float kMaxGainReduction  = 40.0f;   // dB (spec §5.3)

inline constexpr std::array<float, 8> ratioValues   { 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 10.0f, kLimitRatio };
inline constexpr std::array<float, 8> attackMsValues { 0.05f, 0.1f, 0.3f, 1.0f, 3.0f, 10.0f, 30.0f, 100.0f };
inline constexpr std::array<float, 7> releaseMsValues { 50.0f, 100.0f, 200.0f, 400.0f, 800.0f, 1600.0f, 2400.0f };
inline constexpr int  kAutoReleaseIndex = 7;
inline constexpr std::array<float, 5> scHpfHzValues { 0.0f, 60.0f, 90.0f, 120.0f, 185.0f };
inline constexpr std::array<float, 3> linkValues    { 1.0f, 0.5f, 0.0f };
inline constexpr std::array<float, 3> vuRefValues   { -20.0f, -18.0f, -14.0f };

inline float thresholdDb(int idx)      { return -40.0f + 2.0f * (float) idx; }          // 26 steps
inline float ratioValue(int idx)       { return ratioValues[(size_t) juce::jlimit(0, 7, idx)]; }
inline float attackMs(int idx)         { return attackMsValues[(size_t) juce::jlimit(0, 7, idx)]; }
inline bool  isAutoRelease(int idx)    { return idx >= kAutoReleaseIndex; }
inline float releaseMs(int idx)        { return releaseMsValues[(size_t) juce::jlimit(0, 6, idx)]; }
inline float transLevelDb(int idx)     { return -12.0f + (float) idx; }                 // 25 steps
inline float transIntensityFrac(int idx) { return 0.05f * (float) idx; }                // 0..1, 21 steps
inline float outputDb(int idx)         { return -20.0f + (float) idx; }                 // 41 steps
inline float scHpfHz(int idx)          { return scHpfHzValues[(size_t) juce::jlimit(0, 4, idx)]; }
inline float linkAmount(int idx)       { return linkValues[(size_t) juce::jlimit(0, 2, idx)]; }
inline float inputTrimDb(int idx)      { return -6.0f + 0.5f * (float) idx; }           // 25 steps
inline float vuRefDbFS(int idx)        { return vuRefValues[(size_t) juce::jlimit(0, 2, idx)]; }
inline float grRangeScale(int idx)     { return idx == 1 ? 0.5f : 1.0f; }
inline bool  isCleanMode(int idx)      { return idx == 1; }
inline int   osFactor(int idx)         { return idx == 2 ? 4 : idx == 1 ? 2 : 1; }

inline juce::String formatDb(float v, int decimals = 0)
{
    auto s = juce::String(v, decimals);
    return (v > 0.0f ? "+" + s : s) + " dB";
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using Choice = juce::AudioParameterChoice;
    using Bool   = juce::AudioParameterBool;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto steps = [] (int n, auto toText) {
        juce::StringArray a;
        for (int i = 0; i < n; ++i) a.add(toText(i));
        return a;
    };

    layout.add(std::make_unique<Choice>(juce::ParameterID { threshold, 1 }, "Threshold",
        steps(26, [] (int i) { return formatDb(thresholdDb(i)); }), 15));
    layout.add(std::make_unique<Choice>(juce::ParameterID { ratio, 1 }, "Ratio",
        juce::StringArray { "1.5:1", "2:1", "3:1", "4:1", "6:1", "8:1", "10:1", "inf:1 (Limit)" }, 3));
    layout.add(std::make_unique<Choice>(juce::ParameterID { attack, 1 }, "Attack",
        juce::StringArray { "0.05 ms", "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms", "100 ms" }, 5));
    layout.add(std::make_unique<Choice>(juce::ParameterID { release, 1 }, "Release",
        juce::StringArray { "50 ms", "100 ms", "200 ms", "400 ms", "800 ms", "1.6 s", "2.4 s", "Auto" }, kAutoReleaseIndex));
    layout.add(std::make_unique<Choice>(juce::ParameterID { transLevel, 1 }, "Transient Level",
        steps(25, [] (int i) { return formatDb(transLevelDb(i)); }), 12));
    layout.add(std::make_unique<Choice>(juce::ParameterID { transIntensity, 1 }, "Transient Intensity",
        steps(21, [] (int i) { return juce::String(i * 5) + " %"; }), 10));
    layout.add(std::make_unique<Choice>(juce::ParameterID { output, 1 }, "Output",
        steps(41, [] (int i) { return formatDb(outputDb(i)); }), 20));
    layout.add(std::make_unique<Bool>(juce::ParameterID { bypass, 1 }, "Bypass", false));
    layout.add(std::make_unique<Choice>(juce::ParameterID { scHpf, 1 }, "SC HPF",
        juce::StringArray { "Off", "60 Hz", "90 Hz", "120 Hz", "185 Hz" }, 0));
    layout.add(std::make_unique<Choice>(juce::ParameterID { stereoLink, 1 }, "Stereo Link",
        juce::StringArray { "100 %", "50 %", "0 % (Dual Mono)" }, 0));
    layout.add(std::make_unique<Choice>(juce::ParameterID { inputTrim, 1 }, "Input Trim",
        steps(25, [] (int i) { return formatDb(inputTrimDb(i), 1); }), 12));
    layout.add(std::make_unique<Choice>(juce::ParameterID { vuRef, 1 }, "VU Reference",
        juce::StringArray { "-20 dBFS", "-18 dBFS", "-14 dBFS" }, 1));
    layout.add(std::make_unique<Choice>(juce::ParameterID { grRange, 1 }, "GR Meter Range",
        juce::StringArray { "x1 (0.5-20 dB)", "x0.5 (0.25-10 dB)" }, 0));
    layout.add(std::make_unique<Choice>(juce::ParameterID { vcaMode, 1 }, "VCA Mode",
        juce::StringArray { "VCA", "Clean" }, 0));
    layout.add(std::make_unique<Choice>(juce::ParameterID { oversampling, 1 }, "Oversampling",
        juce::StringArray { "Off", "2x", "4x" }, 0));
    layout.add(std::make_unique<Bool>(juce::ParameterID { grPeakHold, 1 }, "GR Peak Hold", true));

    return layout;
}
} // namespace tk84::params
