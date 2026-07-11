#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tk84
{
// 12-segment amber LED gain-reduction ladder (spec §4.1).
// Scale x1:  0.5 1 1.5 2 3 4 5 6 8 10 15 20 dB (x0.5 halves every value).
// The editor's timer pushes ballistic values from MeterTelemetry.
// CONTRACT (frozen): class name, ctor, setRangeScale, setValues.
class LedGRMeter : public juce::Component
{
public:
    LedGRMeter();
    ~LedGRMeter() override;

    void setRangeScale(float scale);                    // 1.0 or 0.5
    void setValues(float grDb, float peakHoldDb);       // peakHoldDb <= 0 -> no hold shown

    void paint(juce::Graphics&) override;

private:
    float rangeScale = 1.0f;
    float gr = 0.0f, peakHold = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LedGRMeter)
};
} // namespace tk84
