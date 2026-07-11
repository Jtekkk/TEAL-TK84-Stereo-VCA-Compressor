#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace tk84
{
// Stepped rotary control (spec §3, §8 mouse behaviour):
// - rotary, no text box; detent-snapped drag (range/interval come from the
//   attached AudioParameterChoice via SliderAttachment)
// - scroll wheel steps exactly one detent
// - double-click returns to the parameter default (set by the editor via
//   setDoubleClickReturnValue)
// CONTRACT (frozen): class name + ctor. Implementation may extend freely.
class SteppedKnob : public juce::Slider
{
public:
    explicit SteppedKnob(const juce::String& componentName = {});
    ~SteppedKnob() override;

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    // --- implementation extensions (private; public contract unchanged) ---
    void mouseDown(const juce::MouseEvent&) override;
    void parentHierarchyChanged() override;
    void updateDragSensitivity();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SteppedKnob)
};
} // namespace tk84
