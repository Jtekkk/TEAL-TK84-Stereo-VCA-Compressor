#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tk84
{
// Illuminated stereo needle VU, warm-white backlit, teal face (spec §4.2).
// Scale -20..+3 VU; per-channel red peak LED. Ballistics live audio-side —
// this component just renders the latest needle positions.
// "VU face illumination follows plugin power state": setPowered(false) when
// bypassed -> backlight off / needles at rest.
// CONTRACT (frozen): class name, ctor, setPowered, setValues.
class VUMeterComponent : public juce::Component
{
public:
    VUMeterComponent();
    ~VUMeterComponent() override;

    void setPowered(bool poweredOn);
    void setValues(float vuDbLeft, float vuDbRight, bool peakLeft, bool peakRight);

    void paint(juce::Graphics&) override;

private:
    bool powered = true;
    float vuL = -20.0f, vuR = -20.0f;
    bool pkL = false, pkR = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VUMeterComponent)
};
} // namespace tk84
