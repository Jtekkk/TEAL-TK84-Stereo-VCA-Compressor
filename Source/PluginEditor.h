#pragma once

#include "PluginProcessor.h"
#include "gui/TealLookAndFeel.h"
#include "gui/SteppedKnob.h"
#include "gui/LedGRMeter.h"
#include "gui/VUMeterComponent.h"

#include <array>
#include <memory>
#include <vector>

// TEAL TK84 editor. CONTRACT (frozen): class name + ctor(TK84AudioProcessor&).
// The GUI agent owns everything else in this file and PluginEditor.cpp.
class TK84AudioProcessorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit TK84AudioProcessorEditor(TK84AudioProcessor&);
    ~TK84AudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    void setupKnob(tk84::SteppedKnob&, juce::Label& name, juce::Label& value,
                   const juce::String& caption, const char* paramID, int defaultIndex);
    void setupSmallKnob(tk84::SteppedKnob&, juce::Label& name,
                        const juce::String& caption, const char* paramID, int defaultIndex);
    void setupCombo(juce::ComboBox&, juce::Label& name,
                    const juce::String& caption, const char* paramID);
    void setupPresetBar();
    void refreshKnobValueLabels();
    void updateAltVisibility();
    void syncPresetUI();

    TK84AudioProcessor& processor;
    tk84::TealLookAndFeel lookAndFeel;

    // ---- header / preset bar ------------------------------------------------
    juce::ComboBox presetBox;
    juce::TextButton slotAButton { "A" }, slotBButton { "B" },
                     copyButton { "COPY" }, saveButton { "SAVE" }, loadButton { "LOAD" };
    std::unique_ptr<juce::FileChooser> fileChooser;

    // ---- main control row -----------------------------------------------------
    tk84::SteppedKnob thresholdKnob, ratioKnob, attackKnob, releaseKnob,
                      transLevelKnob, transIntensityKnob, outputKnob;
    std::array<juce::Label, 7> knobNameLabels, knobValueLabels;

    // ---- metering / bypass ----------------------------------------------------
    tk84::LedGRMeter grMeter;
    tk84::VUMeterComponent vuMeter;
    juce::TextButton bypassButton { "BYPASS" };

    // ---- ALT strip (spec §3.9 secondary controls) ------------------------------
    juce::TextButton altButton { "ALT" };
    juce::ComboBox scHpfBox, linkBox, vuRefBox, grRangeBox, vcaModeBox, osBox;
    tk84::SteppedKnob trimKnob;
    juce::ToggleButton peakHoldButton;
    std::array<juce::Label, 8> altLabels;

    // ---- cached raw parameter values (choice index / bool as float) -----------
    std::atomic<float>* bypassRaw = nullptr;
    std::atomic<float>* grRangeRaw = nullptr;

    // Attachments last: destroyed before the components they reference.
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TK84AudioProcessorEditor)
};
