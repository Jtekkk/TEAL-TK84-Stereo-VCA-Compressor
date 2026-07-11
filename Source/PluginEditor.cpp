// TEAL TK84 editor: teal-on-charcoal hardware panel (spec §3, §4, §8).
// Fully vector and proportional — the layout is computed from a 940x440
// reference grid and scales 80–200 % with a fixed-aspect constrainer.
#include "PluginEditor.h"

namespace
{
    constexpr int kBaseW = 940;
    constexpr int kBaseH = 440;

    constexpr float kHeaderH = 56.0f;
    constexpr float kStripY  = 356.0f;

    // Main knob row (reference coordinates)
    constexpr float kKnobY = 140.0f, kKnobSize = 78.0f;
    constexpr std::array<float, 7> kKnobX { 18.0f, 102.0f, 186.0f, 270.0f,   // compressor
                                            368.0f, 452.0f,                  // transient
                                            550.0f };                        // output
    constexpr float kSep1X = 357.0f, kSep2X = 539.0f, kSep3X = 638.0f;

    // ALT strip item grid
    constexpr float kAltX0 = 72.0f, kAltPitch = 107.0f;
}

//==============================================================================
TK84AudioProcessorEditor::TK84AudioProcessorEditor(TK84AudioProcessor& p)
    : juce::AudioProcessorEditor(p), processor(p)
{
    namespace ids = tk84::params;
    setLookAndFeel(&lookAndFeel);

    // ---- main control row (defaults per Parameters.h layout) ----------------
    setupKnob(thresholdKnob,      knobNameLabels[0], knobValueLabels[0], "THRESHOLD", ids::threshold,      15);
    setupKnob(ratioKnob,          knobNameLabels[1], knobValueLabels[1], "RATIO",     ids::ratio,           3);
    setupKnob(attackKnob,         knobNameLabels[2], knobValueLabels[2], "ATTACK",    ids::attack,          5);
    setupKnob(releaseKnob,        knobNameLabels[3], knobValueLabels[3], "RELEASE",   ids::release,         7);
    setupKnob(transLevelKnob,     knobNameLabels[4], knobValueLabels[4], "LEVEL",     ids::transLevel,     12);
    setupKnob(transIntensityKnob, knobNameLabels[5], knobValueLabels[5], "INTENSITY", ids::transIntensity, 10);
    setupKnob(outputKnob,         knobNameLabels[6], knobValueLabels[6], "OUTPUT",    ids::output,         20);

    // ---- metering + bypass ---------------------------------------------------
    addAndMakeVisible(grMeter);
    addAndMakeVisible(vuMeter);

    bypassButton.setClickingTogglesState(true);
    addAndMakeVisible(bypassButton);
    buttonAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.apvts, ids::bypass, bypassButton));

    // ---- ALT strip (spec §3.9) ------------------------------------------------
    altButton.setClickingTogglesState(true);
    altButton.onClick = [this] { updateAltVisibility(); };
    addAndMakeVisible(altButton);

    setupCombo(scHpfBox,   altLabels[0], "SC HPF",       ids::scHpf);
    setupCombo(linkBox,    altLabels[1], "STEREO LINK",  ids::stereoLink);
    setupSmallKnob(trimKnob, altLabels[2], "INPUT TRIM", ids::inputTrim, 12);
    setupCombo(vuRefBox,   altLabels[3], "VU REF",       ids::vuRef);
    setupCombo(grRangeBox, altLabels[4], "GR RANGE",     ids::grRange);
    setupCombo(vcaModeBox, altLabels[5], "VCA MODE",     ids::vcaMode);
    setupCombo(osBox,      altLabels[6], "OVERSAMPLING", ids::oversampling);

    altLabels[7].setText("GR PEAK HOLD", juce::dontSendNotification);
    altLabels[7].setJustificationType(juce::Justification::centred);
    altLabels[7].setInterceptsMouseClicks(false, false);
    addAndMakeVisible(altLabels[7]);
    addAndMakeVisible(peakHoldButton);
    buttonAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.apvts, ids::grPeakHold, peakHoldButton));

    // ---- header preset bar -----------------------------------------------------
    setupPresetBar();

    // ---- cached raw values -------------------------------------------------------
    bypassRaw  = processor.apvts.getRawParameterValue(ids::bypass);
    grRangeRaw = processor.apvts.getRawParameterValue(ids::grRange);

    refreshKnobValueLabels();
    updateAltVisibility();
    syncPresetUI();

    // ---- fixed-aspect resizing, 80–200 % (spec §8) -----------------------------
    setResizable(true, true);
    setResizeLimits(juce::roundToInt(kBaseW * 0.8), juce::roundToInt(kBaseH * 0.8),
                    kBaseW * 2, kBaseH * 2);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio((double) kBaseW / (double) kBaseH);

    setSize(kBaseW, kBaseH);
    startTimerHz(30);
}

TK84AudioProcessorEditor::~TK84AudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

//==============================================================================
void TK84AudioProcessorEditor::setupKnob(tk84::SteppedKnob& knob, juce::Label& name,
                                         juce::Label& value, const juce::String& caption,
                                         const char* paramID, int defaultIndex)
{
    knob.setDoubleClickReturnValue(true, (double) defaultIndex);
    addAndMakeVisible(knob);

    name.setText(caption, juce::dontSendNotification);
    name.setJustificationType(juce::Justification::centred);
    name.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(name);

    value.setJustificationType(juce::Justification::centred);
    value.setColour(juce::Label::textColourId, tk84::TealLookAndFeel::tealBright());
    value.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(value);

    sliderAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.apvts, paramID, knob));

    knob.onValueChange = [this] { refreshKnobValueLabels(); };
}

void TK84AudioProcessorEditor::setupSmallKnob(tk84::SteppedKnob& knob, juce::Label& name,
                                              const juce::String& caption,
                                              const char* paramID, int defaultIndex)
{
    knob.setDoubleClickReturnValue(true, (double) defaultIndex);
    addAndMakeVisible(knob);

    name.setText(caption, juce::dontSendNotification);
    name.setJustificationType(juce::Justification::centred);
    name.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(name);

    sliderAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        processor.apvts, paramID, knob));
}

void TK84AudioProcessorEditor::setupCombo(juce::ComboBox& box, juce::Label& name,
                                          const juce::String& caption, const char* paramID)
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(
            processor.apvts.getParameter(paramID)))
        box.addItemList(choice->choices, 1);

    addAndMakeVisible(box);

    name.setText(caption, juce::dontSendNotification);
    name.setJustificationType(juce::Justification::centred);
    name.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(name);

    comboAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.apvts, paramID, box));
}

void TK84AudioProcessorEditor::setupPresetBar()
{
    auto& presets = processor.presets();

    for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
        presetBox.addItem(presets.getFactoryPresetName(i), i + 1);

    presetBox.onChange = [this]
    {
        const int index = presetBox.getSelectedId() - 1;
        if (index >= 0 && index != processor.presets().getLastAppliedFactoryPreset())
            processor.presets().applyFactoryPreset(index);
    };
    addAndMakeVisible(presetBox);

    slotAButton.onClick = [this] { processor.presets().setActiveSlot(0); syncPresetUI(); };
    slotBButton.onClick = [this] { processor.presets().setActiveSlot(1); syncPresetUI(); };
    copyButton.onClick  = [this] { processor.presets().copyActiveToOther(); };
    addAndMakeVisible(slotAButton);
    addAndMakeVisible(slotBButton);
    addAndMakeVisible(copyButton);

    saveButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Save TK84 preset",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
            "*.tk84p");

        fileChooser->launchAsync(juce::FileBrowserComponent::saveMode
                                     | juce::FileBrowserComponent::canSelectFiles
                                     | juce::FileBrowserComponent::warnAboutOverwriting,
                                 [this](const juce::FileChooser& fc)
                                 {
                                     const auto file = fc.getResult();
                                     if (file != juce::File())
                                         processor.presets().saveToFile(
                                             file.withFileExtension("tk84p"));
                                 });
    };
    addAndMakeVisible(saveButton);

    loadButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Load TK84 preset",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
            "*.tk84p");

        fileChooser->launchAsync(juce::FileBrowserComponent::openMode
                                     | juce::FileBrowserComponent::canSelectFiles,
                                 [this](const juce::FileChooser& fc)
                                 {
                                     const auto file = fc.getResult();
                                     if (file.existsAsFile())
                                         processor.presets().loadFromFile(file);
                                 });
    };
    addAndMakeVisible(loadButton);
}

//==============================================================================
void TK84AudioProcessorEditor::refreshKnobValueLabels()
{
    tk84::SteppedKnob* knobs[] = { &thresholdKnob, &ratioKnob, &attackKnob, &releaseKnob,
                                   &transLevelKnob, &transIntensityKnob, &outputKnob };

    for (size_t i = 0; i < knobValueLabels.size(); ++i)
        knobValueLabels[i].setText(knobs[i]->getTextFromValue(knobs[i]->getValue()),
                                   juce::dontSendNotification);
}

void TK84AudioProcessorEditor::updateAltVisibility()
{
    const bool show = altButton.getToggleState();

    juce::Component* altComps[] = { &scHpfBox, &linkBox, &trimKnob, &vuRefBox,
                                    &grRangeBox, &vcaModeBox, &osBox, &peakHoldButton };
    for (auto* c : altComps)
        c->setVisible(show);
    for (auto& l : altLabels)
        l.setVisible(show);

    repaint();
}

void TK84AudioProcessorEditor::syncPresetUI()
{
    auto& presets = processor.presets();

    const int last = presets.getLastAppliedFactoryPreset();
    if (presetBox.getNumItems() > 0 && presetBox.getSelectedId() != last + 1)
        presetBox.setSelectedId(last + 1, juce::dontSendNotification);

    const int slot = presets.getActiveSlot();
    slotAButton.setToggleState(slot == 0, juce::dontSendNotification);
    slotBButton.setToggleState(slot == 1, juce::dontSendNotification);
}

//==============================================================================
void TK84AudioProcessorEditor::timerCallback()
{
    auto& m = processor.meters;

    if (grRangeRaw != nullptr)
        grMeter.setRangeScale(grRangeRaw->load() >= 0.5f ? 0.5f : 1.0f);

    grMeter.setValues(m.grDb.load(), m.grPeakDb.load());
    vuMeter.setValues(m.vuDbL.load(), m.vuDbR.load(), m.peakL.load(), m.peakR.load());

    // VU face illumination follows the plugin power state (spec §4.2/§8)
    if (bypassRaw != nullptr)
        vuMeter.setPowered(bypassRaw->load() < 0.5f);

    syncPresetUI();
}

//==============================================================================
void TK84AudioProcessorEditor::paint(juce::Graphics& g)
{
    const float s = (float) getWidth() / (float) kBaseW;
    auto R = [s](float x, float y, float w, float h)
    {
        return juce::Rectangle<float>(x * s, y * s, w * s, h * s);
    };

    using LNF = tk84::TealLookAndFeel;

    // panel background with a faint top-lit gradient
    {
        juce::ColourGradient grad(LNF::charcoal().brighter(0.04f), 0.0f, 0.0f,
                                  LNF::charcoal().darker(0.08f), 0.0f, (float) getHeight(),
                                  false);
        g.setGradientFill(grad);
        g.fillAll();
    }

    // ---- header strip -----------------------------------------------------------
    {
        auto header = R(0, 0, (float) kBaseW, kHeaderH);
        g.setColour(LNF::charcoalDark().withAlpha(0.55f));
        g.fillRect(header);
        g.setColour(LNF::teal().withAlpha(0.55f));
        g.fillRect(R(0, kHeaderH - 1.5f, (float) kBaseW, 1.5f));

        // TEAL brand block
        auto brand = R(16, 12, 64, 32);
        g.setColour(LNF::teal());
        g.fillRoundedRectangle(brand, 4.0f * s);
        g.setColour(LNF::tealBright().withAlpha(0.5f));
        g.drawRoundedRectangle(brand, 4.0f * s, juce::jmax(1.0f, 1.2f * s));

        juce::Font brandFont(21.0f * s, juce::Font::bold);
        brandFont.setExtraKerningFactor(0.12f);
        brandFont.setHorizontalScale(0.95f);
        g.setFont(brandFont);
        g.setColour(LNF::charcoalDark().darker(0.5f));
        g.drawText("TEAL", brand.toNearestInt(), juce::Justification::centred, false);

        // model / product line
        juce::Font titleFont(15.5f * s, juce::Font::bold);
        titleFont.setExtraKerningFactor(0.14f);
        titleFont.setHorizontalScale(0.92f);
        g.setFont(titleFont);
        g.setColour(LNF::cream());
        g.drawText("TK84  STEREO VCA COMPRESSOR", R(94, 12, 400, 32).toNearestInt(),
                   juce::Justification::centredLeft, false);
    }

    // ---- group captions + separators ---------------------------------------------
    {
        auto caption = [&] (const juce::String& text, float x0, float x1)
        {
            juce::Font f(11.0f * s, juce::Font::bold);
            f.setExtraKerningFactor(0.22f);
            g.setFont(f);
            g.setColour(LNF::cream().withAlpha(0.45f));
            g.drawText(text, R(x0, 88, x1 - x0, 14).toNearestInt(),
                       juce::Justification::centred, false);
        };

        caption("COMPRESSOR", kKnobX[0], kKnobX[3] + kKnobSize);
        caption("TRANSIENT",  kKnobX[4], kKnobX[5] + kKnobSize);
        caption("OUTPUT",     kKnobX[6] - 8.0f, kKnobX[6] + kKnobSize + 8.0f);

        g.setColour(LNF::teal().withAlpha(0.30f));
        for (float sepX : { kSep1X, kSep2X, kSep3X })
            g.fillRect(R(sepX, 92, 1.2f, 246));
    }

    // ---- ALT strip band -------------------------------------------------------------
    {
        auto strip = R(8, kStripY, kBaseW - 16.0f, 76);

        if (altButton.getToggleState())
        {
            g.setColour(LNF::charcoalDark().withAlpha(0.6f));
            g.fillRoundedRectangle(strip, 5.0f * s);
            g.setColour(juce::Colours::black.withAlpha(0.4f));
            g.drawRoundedRectangle(strip, 5.0f * s, juce::jmax(1.0f, 1.0f * s));
        }
        else
        {
            g.setColour(LNF::charcoal().brighter(0.08f).withAlpha(0.6f));
            g.fillRect(R(8, kStripY + 2.0f, kBaseW - 16.0f, 1.2f));

            juce::Font f(11.0f * s, juce::Font::plain);
            f.setExtraKerningFactor(0.1f);
            g.setFont(f);
            g.setColour(LNF::cream().withAlpha(0.28f));
            g.drawText("ALT - SIDECHAIN / CALIBRATION / METERING OPTIONS",
                       R(kAltX0, kStripY + 6.0f, 500, 66).toNearestInt(),
                       juce::Justification::centredLeft, false);
        }
    }
}

//==============================================================================
void TK84AudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) kBaseW;
    auto R = [s](float x, float y, float w, float h)
    {
        return juce::Rectangle<float>(x * s, y * s, w * s, h * s).toNearestInt();
    };

    // ---- header preset bar ---------------------------------------------------------
    presetBox.setBounds  (R(520, 15, 170, 26));
    slotAButton.setBounds(R(698, 15,  26, 26));
    slotBButton.setBounds(R(728, 15,  26, 26));
    copyButton.setBounds (R(760, 15,  52, 26));
    saveButton.setBounds (R(818, 15,  52, 26));
    loadButton.setBounds (R(876, 15,  52, 26));

    // ---- main knob row ---------------------------------------------------------------
    tk84::SteppedKnob* knobs[] = { &thresholdKnob, &ratioKnob, &attackKnob, &releaseKnob,
                                   &transLevelKnob, &transIntensityKnob, &outputKnob };

    for (size_t i = 0; i < kKnobX.size(); ++i)
    {
        const float x = kKnobX[i];
        knobNameLabels[i].setBounds(R(x - 6.0f, 112, kKnobSize + 12.0f, 18));
        knobNameLabels[i].setFont(juce::Font(13.5f * s, juce::Font::bold));

        knobs[i]->setBounds(R(x, kKnobY, kKnobSize, kKnobSize));

        knobValueLabels[i].setBounds(R(x - 8.0f, 228, kKnobSize + 16.0f, 16));
        knobValueLabels[i].setFont(juce::Font(12.0f * s, juce::Font::plain));
    }

    // ---- right section: meters + bypass ------------------------------------------------
    grMeter.setBounds(R(648, 74, 64, 268));
    vuMeter.setBounds(R(724, 74, 204, 156));
    bypassButton.setBounds(R(770, 262, 112, 48));

    // ---- ALT strip -----------------------------------------------------------------------
    altButton.setBounds(R(14, kStripY + 25.0f, 44, 26));

    juce::Component* altControls[] = { &scHpfBox, &linkBox, &trimKnob, &vuRefBox,
                                       &grRangeBox, &vcaModeBox, &osBox, &peakHoldButton };

    for (size_t i = 0; i < altLabels.size(); ++i)
    {
        const float x = kAltX0 + kAltPitch * (float) i;

        altLabels[i].setBounds(R(x, kStripY + 6.0f, 100, 13));
        altLabels[i].setFont(juce::Font(10.5f * s, juce::Font::bold));

        if (altControls[i] == &trimKnob)
            altControls[i]->setBounds(R(x + 28.0f, kStripY + 22.0f, 44, 44));
        else if (altControls[i] == &peakHoldButton)
            altControls[i]->setBounds(R(x + 36.0f, kStripY + 28.0f, 28, 28));
        else
            altControls[i]->setBounds(R(x, kStripY + 30.0f, 96, 26));
    }
}
