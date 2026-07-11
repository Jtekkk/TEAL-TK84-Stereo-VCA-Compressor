#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace P = tk84::params;

TK84AudioProcessor::TK84AudioProcessor()
    : juce::AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "TK84", P::createParameterLayout()),
      presetManager(apvts)
{
    pThreshold      = apvts.getRawParameterValue(P::threshold);
    pRatio          = apvts.getRawParameterValue(P::ratio);
    pAttack         = apvts.getRawParameterValue(P::attack);
    pRelease        = apvts.getRawParameterValue(P::release);
    pTransLevel     = apvts.getRawParameterValue(P::transLevel);
    pTransIntensity = apvts.getRawParameterValue(P::transIntensity);
    pOutput         = apvts.getRawParameterValue(P::output);
    pBypass         = apvts.getRawParameterValue(P::bypass);
    pScHpf          = apvts.getRawParameterValue(P::scHpf);
    pLink           = apvts.getRawParameterValue(P::stereoLink);
    pInputTrim      = apvts.getRawParameterValue(P::inputTrim);
    pVuRef          = apvts.getRawParameterValue(P::vuRef);
    pVcaMode        = apvts.getRawParameterValue(P::vcaMode);
    pOversampling   = apvts.getRawParameterValue(P::oversampling);
    pGrPeakHold     = apvts.getRawParameterValue(P::grPeakHold);
}

TK84AudioProcessor::~TK84AudioProcessor() = default;

const juce::String TK84AudioProcessor::getName() const
{
   #ifdef JucePlugin_Name
    return JucePlugin_Name;
   #else
    return "TEAL TK84";
   #endif
}

juce::AudioProcessorParameter* TK84AudioProcessor::getBypassParameter() const
{
    return apvts.getParameter(P::bypass);
}

bool TK84AudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void TK84AudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    baseSampleRate = sampleRate;
    maxBlock = juce::jmax(16, samplesPerBlock);

    const auto maxRate    = sampleRate * 4.0;
    const auto maxBlock4x = maxBlock * 4;

    engine.prepare(maxRate, maxBlock4x);
    shaper.prepare(maxRate, maxBlock4x);
    vca.prepare(maxRate);
    grBallistics.prepare(maxRate);
    vuBallistics.prepare(sampleRate);

    using OS = juce::dsp::Oversampling<float>;
    os2x = std::make_unique<OS>(2, 1, OS::filterHalfBandFIREquiripple, true, true);
    os4x = std::make_unique<OS>(2, 2, OS::filterHalfBandFIREquiripple, true, true);
    os2x->initProcessing((size_t) maxBlock);
    os4x->initProcessing((size_t) maxBlock);

    dryBuffer.setSize(2, maxBlock);
    gainL.allocate((size_t) maxBlock4x, true);
    gainR.allocate((size_t) maxBlock4x, true);
    grDb.allocate((size_t) maxBlock4x, true);

    const int maxLatency = (int) std::ceil(os4x->getLatencyInSamples()) + 8;
    dryDelay.setMaximumDelayInSamples(juce::jmax(64, maxLatency));
    dryDelay.prepare({ sampleRate, (juce::uint32) maxBlock, 2 });

    bypassMix.reset(sampleRate, 0.010); // 10 ms click-free crossfade (spec §3.8)
    bypassMix.setCurrentAndTargetValue(pBypass->load() > 0.5f ? 1.0f : 0.0f);

    updateOversampling((int) pOversampling->load(), true);
}

void TK84AudioProcessor::releaseResources() {}

juce::dsp::Oversampling<float>* TK84AudioProcessor::currentOversampler() const
{
    if (activeOsChoice == 1) return os2x.get();
    if (activeOsChoice == 2) return os4x.get();
    return nullptr;
}

void TK84AudioProcessor::updateOversampling(int osChoice, bool force)
{
    if (osChoice == activeOsChoice && ! force)
        return;

    activeOsChoice = osChoice;
    const int factor = P::osFactor(osChoice);
    const double effRate = baseSampleRate * factor;

    engine.setSampleRate(effRate);
    shaper.setSampleRate(effRate);
    vca.setSampleRate(effRate);
    grBallistics.setSampleRate(effRate);

    int latency = 0;
    if (auto* os = currentOversampler())
    {
        os->reset();
        latency = (int) std::ceil(os->getLatencyInSamples());
    }
    dryDelay.reset();
    dryDelay.setDelay((float) latency);
    setLatencySamples(latency); // identical in bypass: dry path is delayed too
}

void TK84AudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0 || buffer.getNumChannels() < 2 || maxBlock == 0)
        return; // maxBlock == 0 => processBlock before prepareToPlay: bail.

    updateOversampling((int) pOversampling->load(), false);

    tk84::CompressorSettings cs;
    cs.thresholdDb = P::thresholdDb((int) pThreshold->load());
    cs.ratio       = P::ratioValue((int) pRatio->load());
    cs.attackMs    = P::attackMs((int) pAttack->load());
    const int relIdx = (int) pRelease->load();
    cs.autoRelease = P::isAutoRelease(relIdx);
    cs.releaseMs   = cs.autoRelease ? 400.0f : P::releaseMs(relIdx);
    cs.scHpfHz     = P::scHpfHz((int) pScHpf->load());
    cs.linkAmount  = P::linkAmount((int) pLink->load());
    engine.setSettings(cs);

    tk84::TransientSettings ts;
    ts.levelDb    = P::transLevelDb((int) pTransLevel->load());
    ts.intensity  = P::transIntensityFrac((int) pTransIntensity->load());
    ts.linkAmount = cs.linkAmount;
    shaper.setSettings(ts);

    vca.setClean(P::isCleanMode((int) pVcaMode->load()));
    grBallistics.setPeakHoldEnabled(pGrPeakHold->load() > 0.5f);
    vuBallistics.setReferenceDbFS(P::vuRefDbFS((int) pVuRef->load()));

    // Sanitize non-finite input: a single NaN/Inf from an upstream plugin would
    // otherwise latch every envelope follower (x>env comparisons all fail) and
    // silence the plugin permanently. Replace non-finite samples with 0.
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* d = buffer.getWritePointer(ch);
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite(d[i]))
                d[i] = 0.0f;
    }

    const float trimGain = juce::Decibels::decibelsToGain(P::inputTrimDb((int) pInputTrim->load()));
    const float outGain  = juce::Decibels::decibelsToGain(P::outputDb((int) pOutput->load()));
    bypassMix.setTargetValue(pBypass->load() > 0.5f ? 1.0f : 0.0f);

    auto processCore = [this] (float* l, float* r, int n)
    {
        engine.process(l, r, gainL.getData(), gainR.getData(), grDb.getData(), n);

        juce::FloatVectorOperations::multiply(l, gainL.getData(), n);
        juce::FloatVectorOperations::multiply(r, gainR.getData(), n);

        vca.process(l, r, grDb.getData(), n);
        shaper.process(l, r, n);
        grBallistics.process(grDb.getData(), n);
    };

    // Program defensively: hosts may deliver blocks larger than the
    // samplesPerBlock hint, but every scratch buffer / oversampler is sized to
    // maxBlock. Process in maxBlock-sized slices so nothing overruns.
    for (int offset = 0; offset < numSamples; offset += maxBlock)
    {
        const int n = juce::jmin(maxBlock, numSamples - offset);

        float* sliceL = buffer.getWritePointer(0) + offset;
        float* sliceR = buffer.getWritePointer(1) + offset;

        // Pristine dry tap for the hard bypass (pre-trim: true hard bypass).
        juce::FloatVectorOperations::copy(dryBuffer.getWritePointer(0), sliceL, n);
        juce::FloatVectorOperations::copy(dryBuffer.getWritePointer(1), sliceR, n);

        // Input trim feeds both the VCA path and the sidechain (spec §2).
        juce::FloatVectorOperations::multiply(sliceL, trimGain, n);
        juce::FloatVectorOperations::multiply(sliceR, trimGain, n);

        if (auto* os = currentOversampler())
        {
            float* chans[2] = { sliceL, sliceR };
            juce::dsp::AudioBlock<float> block(chans, 2, (size_t) n);
            auto osBlock = os->processSamplesUp(block);
            processCore(osBlock.getChannelPointer(0), osBlock.getChannelPointer(1),
                        (int) osBlock.getNumSamples());
            os->processSamplesDown(block);
        }
        else
        {
            processCore(sliceL, sliceR, n);
        }

        // Clean stepped make-up gain, end of chain (spec §3.7).
        juce::FloatVectorOperations::multiply(sliceL, outGain, n);
        juce::FloatVectorOperations::multiply(sliceR, outGain, n);

        // VU + peak LEDs monitor the post-output working point (spec §4.2).
        vuBallistics.process(sliceL, sliceR, n);

        // Hard bypass: latency-matched dry path, 10 ms crossfade. Wet and dry
        // are the same coherent program (differing only by gain), so a
        // complementary-linear fade is click-free without the +3 dB midpoint
        // swell an equal-power law would add; m == 1 is bit-exact dry.
        const auto* dryL = dryBuffer.getReadPointer(0);
        const auto* dryR = dryBuffer.getReadPointer(1);

        for (int i = 0; i < n; ++i)
        {
            dryDelay.pushSample(0, dryL[i]);
            dryDelay.pushSample(1, dryR[i]);
            const float delayedL = dryDelay.popSample(0);
            const float delayedR = dryDelay.popSample(1);

            const float m = bypassMix.getNextValue();
            if (m > 0.0f)
            {
                const float wetG = 1.0f - m;
                sliceL[i] = sliceL[i] * wetG + delayedL * m;
                sliceR[i] = sliceR[i] * wetG + delayedR * m;
            }
        }
    }

    meters.grDb.store(grBallistics.currentDb(), std::memory_order_relaxed);
    meters.grPeakDb.store(grBallistics.peakHoldDb(), std::memory_order_relaxed);
    meters.vuDbL.store(vuBallistics.vuDbL(), std::memory_order_relaxed);
    meters.vuDbR.store(vuBallistics.vuDbR(), std::memory_order_relaxed);
    meters.peakL.store(vuBallistics.peakLedL(), std::memory_order_relaxed);
    meters.peakR.store(vuBallistics.peakLedR(), std::memory_order_relaxed);
}

juce::AudioProcessorEditor* TK84AudioProcessor::createEditor()
{
    return new TK84AudioProcessorEditor(*this);
}

int TK84AudioProcessor::getNumPrograms()
{
    return juce::jmax(1, presetManager.getNumFactoryPresets());
}

int TK84AudioProcessor::getCurrentProgram()          { return presetManager.getLastAppliedFactoryPreset(); }
void TK84AudioProcessor::setCurrentProgram(int i)    { presetManager.applyFactoryPreset(i); }
const juce::String TK84AudioProcessor::getProgramName(int i) { return presetManager.getFactoryPresetName(i); }

void TK84AudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    presetManager.writeFullState(destData);
}

void TK84AudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    presetManager.readFullState(data, sizeInBytes);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TK84AudioProcessor();
}
