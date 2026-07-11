#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "Parameters.h"
#include "dsp/CompressorEngine.h"
#include "dsp/TransientShaper.h"
#include "dsp/VCAModel.h"
#include "dsp/MeterBallistics.h"
#include "state/PresetManager.h"

// TEAL TK84 — processor spine (owned by the orchestrator; agents do not edit).
// Signal path (spec §2): Input Trim -> [VCA gain cell] -> [Transient stage]
// -> [Output gain], with the linked sidechain tapping post-trim input and the
// VU metering the post-output working point. Hard bypass is delay-compensated
// with a 10 ms equal-power crossfade.
class TK84AudioProcessor : public juce::AudioProcessor
{
public:
    TK84AudioProcessor();
    ~TK84AudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                          { return true; }

    const juce::String getName() const override;
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    tk84::MeterTelemetry meters;

    tk84::PresetManager& presets()                           { return presetManager; }

private:
    void updateOversampling(int osChoice, bool force);
    juce::dsp::Oversampling<float>* currentOversampler() const;

    tk84::PresetManager presetManager;

    tk84::CompressorEngine engine;
    tk84::TransientShaper shaper;
    tk84::VCAModel vca;
    tk84::GRMeterBallistics grBallistics;
    tk84::VUMeterBallistics vuBallistics;

    std::unique_ptr<juce::dsp::Oversampling<float>> os2x, os4x;
    juce::AudioBuffer<float> dryBuffer;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay;
    juce::HeapBlock<float> gainL, gainR, grDb;
    juce::LinearSmoothedValue<float> bypassMix; // 0 = processed, 1 = hard bypass
    double baseSampleRate = 44100.0;
    int maxBlock = 0;
    int activeOsChoice = -1;

    // cached raw parameter values (choice index / bool as float)
    std::atomic<float>* pThreshold = nullptr; std::atomic<float>* pRatio = nullptr;
    std::atomic<float>* pAttack = nullptr;    std::atomic<float>* pRelease = nullptr;
    std::atomic<float>* pTransLevel = nullptr; std::atomic<float>* pTransIntensity = nullptr;
    std::atomic<float>* pOutput = nullptr;    std::atomic<float>* pBypass = nullptr;
    std::atomic<float>* pScHpf = nullptr;     std::atomic<float>* pLink = nullptr;
    std::atomic<float>* pInputTrim = nullptr; std::atomic<float>* pVuRef = nullptr;
    std::atomic<float>* pVcaMode = nullptr;   std::atomic<float>* pOversampling = nullptr;
    std::atomic<float>* pGrPeakHold = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TK84AudioProcessor)
};
