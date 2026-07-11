#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tk84
{
// TEAL house style: teal-on-charcoal, vector only (spec §8).
// CONTRACT (frozen): class name, default ctor, palette statics.
// The implementation may add any members/overrides it needs.
class TealLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TealLookAndFeel();
    ~TealLookAndFeel() override;

    // House palette
    static juce::Colour charcoal();      // panel background
    static juce::Colour charcoalDark();  // recesses / wells
    static juce::Colour teal();          // primary accent
    static juce::Colour tealBright();    // highlights / pointer
    static juce::Colour cream();         // legends / text
    static juce::Colour amber();         // GR LEDs
    static juce::Colour ledRed();        // peak LEDs

    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider&) override;

    void drawButtonBackground(juce::Graphics&, juce::Button&,
                              const juce::Colour& backgroundColour,
                              bool highlighted, bool down) override;

    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;

private:
    // --- implementation extensions (virtual dispatch works with private
    //     overrides; the public contract above is unchanged) ---------------
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&,
                          bool highlighted, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&,
                        bool highlighted, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getSliderPopupFont(juce::Slider&) override;

    static juce::Font condensedFont(float height, int styleFlags);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TealLookAndFeel)
};
} // namespace tk84
