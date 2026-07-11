// TEAL house style (spec §8): teal-on-charcoal, entirely vector, crisp at
// 80–200 % scale. All geometry is proportional to the component bounds — no
// bitmaps, no fixed pixel layouts (hairline minimums only).
#include "TealLookAndFeel.h"

#include <cmath>

namespace tk84
{
//==============================================================================
// House palette (values are relied upon by other components — keep stable)
juce::Colour TealLookAndFeel::charcoal()     { return juce::Colour(0xff23272a); }
juce::Colour TealLookAndFeel::charcoalDark() { return juce::Colour(0xff17191b); }
juce::Colour TealLookAndFeel::teal()         { return juce::Colour(0xff1e8f8a); }
juce::Colour TealLookAndFeel::tealBright()   { return juce::Colour(0xff3fd4cc); }
juce::Colour TealLookAndFeel::cream()        { return juce::Colour(0xffe9e4d4); }
juce::Colour TealLookAndFeel::amber()        { return juce::Colour(0xffffb43c); }
juce::Colour TealLookAndFeel::ledRed()       { return juce::Colour(0xffff4136); }

//==============================================================================
TealLookAndFeel::TealLookAndFeel()
{
    // Panel / window
    setColour(juce::ResizableWindow::backgroundColourId, charcoal());
    setColour(juce::DocumentWindow::textColourId, cream());

    // Rotary sliders
    setColour(juce::Slider::rotarySliderFillColourId, teal());
    setColour(juce::Slider::rotarySliderOutlineColourId, charcoalDark());
    setColour(juce::Slider::thumbColourId, tealBright());
    setColour(juce::Slider::textBoxTextColourId, cream());
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);

    // Legends
    setColour(juce::Label::textColourId, cream());
    setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);

    // Buttons (utility TextButtons + illuminated toggles)
    setColour(juce::TextButton::buttonColourId, charcoalDark());
    setColour(juce::TextButton::buttonOnColourId, teal());
    setColour(juce::TextButton::textColourOffId, cream());
    setColour(juce::TextButton::textColourOnId, charcoalDark().darker(0.6f));
    setColour(juce::ToggleButton::textColourId, cream());
    setColour(juce::ToggleButton::tickColourId, tealBright());
    setColour(juce::ToggleButton::tickDisabledColourId, cream().withAlpha(0.3f));

    // Preset combo box
    setColour(juce::ComboBox::backgroundColourId, charcoalDark());
    setColour(juce::ComboBox::textColourId, cream());
    setColour(juce::ComboBox::outlineColourId, charcoal().brighter(0.25f));
    setColour(juce::ComboBox::buttonColourId, charcoalDark());
    setColour(juce::ComboBox::arrowColourId, tealBright());
    setColour(juce::ComboBox::focusedOutlineColourId, teal());

    // Popup menus
    setColour(juce::PopupMenu::backgroundColourId, charcoalDark());
    setColour(juce::PopupMenu::textColourId, cream());
    setColour(juce::PopupMenu::headerTextColourId, tealBright());
    setColour(juce::PopupMenu::highlightedBackgroundColourId, teal());
    setColour(juce::PopupMenu::highlightedTextColourId, charcoalDark().darker(0.5f));

    // Slider drag-value bubble + tooltips
    setColour(juce::BubbleComponent::backgroundColourId, charcoalDark().withAlpha(0.95f));
    setColour(juce::BubbleComponent::outlineColourId, teal());
    setColour(juce::TooltipWindow::backgroundColourId, charcoalDark());
    setColour(juce::TooltipWindow::textColourId, cream());
    setColour(juce::TooltipWindow::outlineColourId, teal().withAlpha(0.6f));

    // Text entry (preset naming etc.)
    setColour(juce::TextEditor::backgroundColourId, charcoalDark());
    setColour(juce::TextEditor::textColourId, cream());
    setColour(juce::TextEditor::highlightColourId, teal().withAlpha(0.5f));
    setColour(juce::TextEditor::outlineColourId, charcoal().brighter(0.2f));
    setColour(juce::TextEditor::focusedOutlineColourId, teal());
    setColour(juce::CaretComponent::caretColourId, tealBright());
}

TealLookAndFeel::~TealLookAndFeel() = default;

//==============================================================================
// Condensed sans legend style. Plain juce::Font ctor keeps this compiling on
// JUCE 7.0.12 and 8.0.8 (deprecated-on-8 warnings are acceptable).
juce::Font TealLookAndFeel::condensedFont(float height, int styleFlags)
{
    juce::Font f(juce::Font::getDefaultSansSerifFontName(), height, styleFlags);
    f.setHorizontalScale(0.92f);
    f.setExtraKerningFactor(0.025f);
    return f;
}

juce::Font TealLookAndFeel::getLabelFont(juce::Label& label)
{
    // Respect per-label heights/styles chosen by the editor, but enforce the
    // condensed sans house character.
    auto f = label.getFont();
    f.setTypefaceName(juce::Font::getDefaultSansSerifFontName());
    f.setHorizontalScale(0.92f);
    f.setExtraKerningFactor(0.03f);
    return f;
}

juce::Font TealLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return condensedFont(juce::jlimit(11.0f, 15.0f, (float) box.getHeight() * 0.55f),
                         juce::Font::plain);
}

juce::Font TealLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return condensedFont(juce::jlimit(10.0f, 15.0f, (float) buttonHeight * 0.5f),
                         juce::Font::bold);
}

juce::Font TealLookAndFeel::getPopupMenuFont()
{
    return condensedFont(15.0f, juce::Font::plain);
}

juce::Font TealLookAndFeel::getSliderPopupFont(juce::Slider&)
{
    return condensedFont(13.5f, juce::Font::bold);
}

//==============================================================================
// Stepped hardware knob: cream detent tick ring (one tick per detent), teal
// value arc, skirted knurled body with radial-gradient cap, bright teal
// pointer, soft drop shadow. Everything proportional to min(w, h).
void TealLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h,
                                       float pos, float startAngle, float endAngle,
                                       juce::Slider& slider)
{
    const juce::Rectangle<float> area((float) x, (float) y, (float) w, (float) h);
    const auto centre = area.getCentre();
    const float radius = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f * 0.97f;

    if (radius < 4.0f)
        return;

    const float angle = startAngle + pos * (endAngle - startAngle);
    const float dim = slider.isEnabled() ? 1.0f : 0.45f;

    // ---- outer tick ring: one thin cream tick per detent, longer at ends ----
    {
        const double interval = slider.getInterval();
        const double span = slider.getMaximum() - slider.getMinimum();
        int numTicks = 0;

        if (interval > 0.0 && span > 0.0)
            numTicks = (int) std::floor(span / interval + 1.5);

        if (numTicks >= 2 && numTicks <= 128)
        {
            const float tickW = juce::jmax(radius * 0.02f, 0.8f);

            for (int i = 0; i < numTicks; ++i)
            {
                const float t = (float) i / (float) (numTicks - 1);
                const float a = startAngle + t * (endAngle - startAngle);
                const bool endTick = (i == 0 || i == numTicks - 1);
                const float inner = radius * (endTick ? 0.865f : 0.905f);

                juce::Path tick;
                tick.startNewSubPath(centre.getPointOnCircumference(inner, a));
                tick.lineTo(centre.getPointOnCircumference(radius, a));

                g.setColour(cream().withAlpha((endTick ? 0.9f : 0.5f) * dim));
                g.strokePath(tick, juce::PathStrokeType(endTick ? tickW * 1.5f : tickW,
                                                        juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
            }
        }
    }

    // ---- recessed track arc + teal value arc (start -> current) ------------
    {
        const float arcR = radius * 0.78f;
        const float arcW = juce::jmax(radius * 0.075f, 1.5f);

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f,
                            startAngle, endAngle, true);
        g.setColour(charcoalDark().withAlpha(0.9f));
        g.strokePath(track, juce::PathStrokeType(arcW, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));

        if (angle > startAngle + 0.001f)
        {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f,
                                startAngle, angle, true);

            g.setColour(tealBright().withAlpha(0.18f * dim));           // soft glow
            g.strokePath(value, juce::PathStrokeType(arcW * 1.9f,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
            g.setColour(teal().withAlpha(dim));
            g.strokePath(value, juce::PathStrokeType(arcW, juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }
    }

    const float skirtR = radius * 0.66f;
    const float capR   = radius * 0.52f;

    // ---- soft drop shadow under the body -----------------------------------
    juce::Path skirtPath;
    skirtPath.addEllipse(centre.x - skirtR, centre.y - skirtR, skirtR * 2.0f, skirtR * 2.0f);
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f),
                     juce::jmax(2, (int) (radius * 0.18f)),
                     { 0, juce::jmax(1, (int) (radius * 0.09f)) })
        .drawForPath(g, skirtPath);

    // ---- knurled skirt ------------------------------------------------------
    {
        juce::ColourGradient skirtGrad(charcoal().brighter(0.12f),
                                       centre.x, centre.y - skirtR,
                                       charcoalDark().darker(0.4f),
                                       centre.x, centre.y + skirtR, false);
        g.setGradientFill(skirtGrad);
        g.fillPath(skirtPath);

        // Knurl grooves rotate with the knob so the body visibly turns.
        const int numKnurls = 24;
        const float knurlW = juce::jmax(radius * 0.025f, 0.7f);
        g.setColour(juce::Colours::black.withAlpha(0.35f));

        for (int i = 0; i < numKnurls; ++i)
        {
            const float a = angle + (float) i * juce::MathConstants<float>::twoPi
                                              / (float) numKnurls;
            juce::Path groove;
            groove.startNewSubPath(centre.getPointOnCircumference(capR * 1.05f, a));
            groove.lineTo(centre.getPointOnCircumference(skirtR * 0.96f, a));
            g.strokePath(groove, juce::PathStrokeType(knurlW, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }

        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.drawEllipse(centre.x - skirtR, centre.y - skirtR, skirtR * 2.0f, skirtR * 2.0f,
                      juce::jmax(radius * 0.02f, 0.8f));
    }

    // ---- top cap with subtle radial gradient --------------------------------
    {
        const juce::Rectangle<float> capRect(centre.x - capR, centre.y - capR,
                                             capR * 2.0f, capR * 2.0f);
        juce::ColourGradient capGrad(charcoal().brighter(0.35f),
                                     centre.x - capR * 0.45f, centre.y - capR * 0.55f,
                                     charcoalDark(),
                                     centre.x + capR * 0.55f, centre.y + capR * 0.75f,
                                     true);
        g.setGradientFill(capGrad);
        g.fillEllipse(capRect);

        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.drawEllipse(capRect, juce::jmax(radius * 0.02f, 0.8f));

        // faint machined-edge highlight
        g.setColour(juce::Colours::white.withAlpha(0.07f * dim));
        g.drawEllipse(capRect.reduced(juce::jmax(radius * 0.03f, 1.0f)),
                      juce::jmax(radius * 0.015f, 0.6f));
    }

    // ---- bright teal pointer line -------------------------------------------
    {
        juce::Path pointer;
        pointer.startNewSubPath(centre.getPointOnCircumference(capR * 0.30f, angle));
        pointer.lineTo(centre.getPointOnCircumference(capR * 0.92f, angle));

        const float pw = juce::jmax(radius * 0.07f, 1.6f);
        g.setColour(tealBright().withAlpha(0.30f * dim));                // glow
        g.strokePath(pointer, juce::PathStrokeType(pw * 2.2f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
        g.setColour(tealBright().withAlpha(dim));
        g.strokePath(pointer, juce::PathStrokeType(pw, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    }
}

//==============================================================================
// Rectangular hardware switch: recessed dark well; toggled-on = teal
// illuminated cap. Used for TextButtons (A/B, COPY, SAVE, LOAD, BYPASS).
void TealLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                           const juce::Colour&, bool highlighted, bool down)
{
    const auto r = button.getLocalBounds().toFloat().reduced(1.0f);

    if (r.isEmpty())
        return;

    const float corner = juce::jmin(r.getHeight() * 0.2f, 5.0f);
    const float lineW = juce::jmax(1.0f, r.getHeight() * 0.04f);
    const bool on = button.getToggleState();
    const float dim = button.isEnabled() ? 1.0f : 0.5f;

    // light lip under the bottom edge sells the recess
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.fillRoundedRectangle(r.translated(0.0f, juce::jmax(1.0f, r.getHeight() * 0.05f)), corner);

    if (on)
    {
        juce::ColourGradient grad(teal().brighter(0.15f), r.getX(), r.getY(),
                                  teal().darker(0.35f), r.getX(), r.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, corner);

        g.setColour(tealBright().withAlpha(0.30f * dim));                // lit core
        g.fillRoundedRectangle(r.reduced(r.getWidth() * 0.08f, r.getHeight() * 0.2f),
                               corner * 0.8f);
        g.setColour(tealBright().withAlpha(0.85f * dim));
        g.drawRoundedRectangle(r, corner, lineW);
    }
    else
    {
        juce::ColourGradient grad(charcoalDark().darker(0.35f), r.getX(), r.getY(),
                                  charcoalDark(), r.getX(), r.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, corner);

        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawRoundedRectangle(r, corner, lineW);
    }

    if (down)
    {
        g.setColour(juce::Colours::black.withAlpha(0.18f));
        g.fillRoundedRectangle(r, corner);
    }
    else if (highlighted && button.isEnabled())
    {
        g.setColour((on ? tealBright() : cream()).withAlpha(0.08f));
        g.fillRoundedRectangle(r, corner);
    }
}

void TealLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                     bool, bool)
{
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour(button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                          : juce::TextButton::textColourOffId)
                      .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.4f));

    const auto area = button.getLocalBounds().reduced(juce::jmax(2, button.getHeight() / 8), 0);
    g.drawFittedText(button.getButtonText(), area, juce::Justification::centred, 1, 0.9f);
}

//==============================================================================
// ToggleButton: illuminated switch cap (bypass-LED style) + cream legend.
void TealLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                       bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat();

    if (bounds.isEmpty())
        return;

    const bool on = button.getToggleState();
    const float dim = button.isEnabled() ? 1.0f : 0.5f;
    const bool hasText = button.getButtonText().isNotEmpty();

    juce::Rectangle<float> cap;
    if (hasText)
    {
        const float capH = bounds.getHeight() * 0.68f;
        const float capW = juce::jmin(capH * 1.2f, bounds.getWidth() * 0.38f);
        cap = { bounds.getX() + bounds.getHeight() * 0.06f,
                bounds.getCentreY() - capH * 0.5f, capW, capH };
    }
    else
    {
        cap = bounds.reduced(juce::jmax(1.5f, bounds.getHeight() * 0.08f));
    }

    const float corner = juce::jmin(cap.getHeight() * 0.16f, 3.5f);

    // recessed mounting frame
    const auto frame = cap.expanded(cap.getHeight() * 0.09f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(frame, corner * 1.3f);
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.drawRoundedRectangle(frame.translated(0.0f, 1.0f), corner * 1.3f, 1.0f);

    juce::Path capPath;
    capPath.addRoundedRectangle(cap, corner);

    if (on)
    {
        // bloom around the lit cap
        juce::DropShadow(tealBright().withAlpha(0.55f * dim),
                         juce::jmax(3, (int) (cap.getHeight() * 0.45f)), {})
            .drawForPath(g, capPath);

        juce::ColourGradient grad(tealBright().withAlpha(dim), cap.getCentreX(), cap.getY(),
                                  teal().darker(0.1f).withAlpha(dim), cap.getCentreX(),
                                  cap.getBottom(), false);
        g.setGradientFill(grad);
        g.fillPath(capPath);

        g.setColour(juce::Colours::white.withAlpha(0.35f * dim));        // hot centre
        g.fillRoundedRectangle(cap.reduced(cap.getWidth() * 0.24f, cap.getHeight() * 0.32f),
                               corner);
    }
    else
    {
        juce::ColourGradient grad(charcoalDark().darker(0.4f), cap.getCentreX(), cap.getY(),
                                  charcoalDark(), cap.getCentreX(), cap.getBottom(), false);
        g.setGradientFill(grad);
        g.fillPath(capPath);

        g.setColour(teal().withAlpha(0.22f * dim));                      // unlit LED hint
        g.fillRoundedRectangle(cap.reduced(cap.getWidth() * 0.3f, cap.getHeight() * 0.36f),
                               corner * 0.8f);
    }

    g.setColour(on ? tealBright().withAlpha(0.9f * dim)
                   : juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(cap, corner, juce::jmax(1.0f, cap.getHeight() * 0.05f));

    if (down)
    {
        g.setColour(juce::Colours::black.withAlpha(0.15f));
        g.fillPath(capPath);
    }
    else if (highlighted && button.isEnabled())
    {
        g.setColour(cream().withAlpha(0.06f));
        g.fillPath(capPath);
    }

    if (hasText)
    {
        g.setColour(button.findColour(juce::ToggleButton::textColourId)
                          .withMultipliedAlpha(dim));
        g.setFont(condensedFont(juce::jlimit(10.0f, 15.0f, bounds.getHeight() * 0.5f),
                                juce::Font::bold));

        auto textArea = bounds.withTrimmedLeft(frame.getRight() - bounds.getX()
                                               + bounds.getHeight() * 0.22f)
                              .toNearestInt();
        g.drawFittedText(button.getButtonText(), textArea,
                         juce::Justification::centredLeft, 2, 0.9f);
    }
}

//==============================================================================
// ComboBox: recessed charcoal well with teal arrow (preset selector).
void TealLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                   int, int, int, int, juce::ComboBox& box)
{
    const juce::Rectangle<float> r(0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);
    const float corner = juce::jmin(r.getHeight() * 0.18f, 4.0f);

    juce::ColourGradient grad(charcoalDark().darker(0.3f), r.getX(), r.getY(),
                              charcoalDark(), r.getX(), r.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(r, corner);

    g.setColour(box.hasKeyboardFocus(true) ? teal()
                                           : juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(r, corner, juce::jmax(1.0f, r.getHeight() * 0.04f));

    const float zone = juce::jmin((float) height, r.getWidth() * 0.25f);
    const juce::Rectangle<float> arrowArea((float) width - zone, 0.0f, zone, (float) height);
    const float aw = zone * 0.34f;
    const float ah = zone * 0.20f;

    juce::Path arrow;
    arrow.addTriangle(arrowArea.getCentreX() - aw * 0.5f, arrowArea.getCentreY() - ah * 0.4f,
                      arrowArea.getCentreX() + aw * 0.5f, arrowArea.getCentreY() - ah * 0.4f,
                      arrowArea.getCentreX(),             arrowArea.getCentreY() + ah * 0.6f);

    g.setColour(box.findColour(juce::ComboBox::arrowColourId)
                   .withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath(arrow);
}

void TealLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(juce::jmax(4, box.getHeight() / 4), 1,
                    box.getWidth() - box.getHeight() - juce::jmax(6, box.getHeight() / 3),
                    box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void TealLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    g.fillAll(charcoalDark());
    g.setColour(teal().withAlpha(0.45f));
    g.drawRect(0, 0, width, height, 1);
}
} // namespace tk84
