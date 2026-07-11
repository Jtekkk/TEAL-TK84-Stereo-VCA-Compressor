// Stepped rotary control (spec §3, §8 mouse behaviour): detent-snapped drag,
// scroll wheel steps exactly one detent, double-click returns to default.
#include "SteppedKnob.h"

#include <cmath>

namespace tk84
{
SteppedKnob::SteppedKnob(const juce::String& name) : juce::Slider(name)
{
    setSliderStyle(juce::Slider::RotaryVerticalDrag);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);

    // Hardware-style detent drag: absolute (non-velocity) vertical drag so a
    // fixed mouse travel always covers the same number of detents.
    setVelocityBasedMode(false);
    setSliderSnapsToMousePosition(false);

    updateDragSensitivity();
}

SteppedKnob::~SteppedKnob() = default;

//==============================================================================
// Scroll wheel: exactly ONE detent per wheel notch, direction-aware. Wheel
// acceleration / pixel deltas are ignored — only the sign matters. The event
// is always consumed (no call to the base class), so a wheel move over the
// knob can never fall through to a scrolling parent.
void SteppedKnob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (! isEnabled())
        return;

    float delta = wheel.deltaY != 0.0f ? wheel.deltaY : -wheel.deltaX;

    if (wheel.isReversed)
        delta = -delta;

    if (delta == 0.0f)
        return;

    const double interval = getInterval() > 0.0 ? getInterval() : 1.0;
    const double step = (delta > 0.0f ? interval : -interval);

    setValue(getValue() + step, juce::sendNotificationSync);
}

//==============================================================================
void SteppedKnob::mouseDown(const juce::MouseEvent& e)
{
    // The parameter range/interval is set by the SliderAttachment after
    // construction — refresh the drag scaling before the gesture starts.
    updateDragSensitivity();
    juce::Slider::mouseDown(e);
}

void SteppedKnob::parentHierarchyChanged()
{
    juce::Slider::parentHierarchyChanged();
    updateDragSensitivity();

    // Show the detent value bubble while dragging, parented inside the editor
    // (never a desktop window — friendlier to plugin hosts).
    if (auto* top = getTopLevelComponent())
        if (top != this)
            setPopupDisplayEnabled(true, false, top);
}

// Scale the vertical-drag travel to the number of detents so few-position
// switches feel positive and 41-detent pots still sweep smoothly.
void SteppedKnob::updateDragSensitivity()
{
    const double span = getMaximum() - getMinimum();
    const double interval = getInterval();

    int numSteps = 12;
    if (interval > 0.0 && span > 0.0)
        numSteps = (int) std::lround(span / interval) + 1;

    setMouseDragSensitivity(juce::jlimit(64, 480, numSteps * 11));
}
} // namespace tk84
