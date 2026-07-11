// 12-segment amber LED gain-reduction ladder (spec §4.1). Entirely vector,
// proportional to the component bounds (spec §8).
#include "LedGRMeter.h"
#include "TealLookAndFeel.h"

#include <array>
#include <cmath>

namespace tk84
{
namespace
{
    // x1 scale thresholds, top (gentlest) to bottom (deepest). The x0.5
    // high-resolution range halves every value (spec §3.9 / §4.1).
    constexpr std::array<float, 12> kThresholdsX1 {
        0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 15.0f, 20.0f
    };

    juce::String formatThreshold(float v)
    {
        const float r1 = std::round(v);
        if (std::abs(v - r1) < 0.01f)
            return juce::String((int) r1);

        const float r10 = std::round(v * 10.0f);
        if (std::abs(v * 10.0f - r10) < 0.01f)
            return juce::String(v, 1);

        return juce::String(v, 2);
    }
}

LedGRMeter::LedGRMeter()
{
    setOpaque(false);
    setInterceptsMouseClicks(false, false);
}

LedGRMeter::~LedGRMeter() = default;

void LedGRMeter::setRangeScale(float scale)
{
    if (! juce::approximatelyEqual(rangeScale, scale))
    {
        rangeScale = scale;
        repaint();
    }
}

void LedGRMeter::setValues(float grDbIn, float peakHoldDbIn)
{
    if (juce::approximatelyEqual(gr, grDbIn)
        && juce::approximatelyEqual(peakHold, peakHoldDbIn))
        return;

    gr = grDbIn;
    peakHold = peakHoldDbIn;
    repaint();
}

void LedGRMeter::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    if (bounds.getWidth() < 8.0f || bounds.getHeight() < 24.0f)
        return;

    const float corner = juce::jmin(4.0f, bounds.getWidth() * 0.08f);

    // ---- recessed well ------------------------------------------------------
    {
        juce::ColourGradient grad(TealLookAndFeel::charcoalDark().darker(0.35f),
                                  bounds.getX(), bounds.getY(),
                                  TealLookAndFeel::charcoalDark(),
                                  bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(bounds, corner);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), corner,
                               juce::jmax(1.0f, bounds.getWidth() * 0.02f));
    }

    auto inner = bounds.reduced(bounds.getWidth() * 0.10f, bounds.getHeight() * 0.025f);

    // ---- caption ("GAIN REDUCTION") at the bottom ---------------------------
    const float captionH = juce::jlimit(14.0f, 26.0f, bounds.getHeight() * 0.085f);
    auto captionArea = inner.removeFromBottom(captionH);
    {
        juce::Font f(captionH * 0.42f, juce::Font::bold);
        f.setHorizontalScale(0.9f);
        f.setExtraKerningFactor(0.06f);
        g.setFont(f);
        g.setColour(TealLookAndFeel::cream().withAlpha(0.8f));
        g.drawFittedText("GAIN REDUCTION", captionArea.toNearestInt(),
                         juce::Justification::centred, 2, 0.8f);
    }

    // ---- "dB" unit header at the top ----------------------------------------
    const float headerH = juce::jlimit(10.0f, 18.0f, bounds.getHeight() * 0.05f);
    auto headerArea = inner.removeFromTop(headerH);
    {
        juce::Font f(headerH * 0.75f, juce::Font::plain);
        g.setFont(f);
        g.setColour(TealLookAndFeel::cream().withAlpha(0.5f));
        g.drawFittedText("dB", headerArea.toNearestInt(),
                         juce::Justification::centred, 1, 0.8f);
    }

    // ---- ladder: 12 rows, gentlest (0.5 dB) at the top, 20 dB at the bottom -
    const int numSegs = (int) kThresholdsX1.size();
    const float rowH = inner.getHeight() / (float) numSegs;
    const float ledW = inner.getWidth() * 0.44f;
    const float ledH = rowH * 0.58f;
    const float ledCorner = juce::jmin(2.5f, ledH * 0.3f);

    // Peak-hold: segment whose threshold is nearest to the held value.
    int holdIndex = -1;
    if (peakHold > 0.0f)
    {
        float best = 1.0e9f;
        for (int i = 0; i < numSegs; ++i)
        {
            const float t = kThresholdsX1[(size_t) i] * rangeScale;
            const float d = std::abs(peakHold - t);
            if (d < best) { best = d; holdIndex = i; }
        }
    }

    const auto amber = TealLookAndFeel::amber();

    for (int i = 0; i < numSegs; ++i)
    {
        const float threshold = kThresholdsX1[(size_t) i] * rangeScale;
        const float rowY = inner.getY() + rowH * (float) i;

        const juce::Rectangle<float> led(inner.getX(),
                                         rowY + (rowH - ledH) * 0.5f,
                                         ledW, ledH);

        const bool lit  = gr >= threshold - 0.001f;
        const bool hold = (i == holdIndex);

        if (lit || hold)
        {
            // soft bloom behind the lit segment
            g.setColour(amber.withAlpha(hold && ! lit ? 0.45f : 0.32f));
            g.fillRoundedRectangle(led.expanded(ledH * 0.28f, ledH * 0.28f),
                                   ledCorner * 1.6f);

            g.setColour(hold ? amber.brighter(0.35f) : amber);
            g.fillRoundedRectangle(led, ledCorner);

            // hot centre highlight
            g.setColour(juce::Colours::white.withAlpha(hold ? 0.4f : 0.28f));
            g.fillRoundedRectangle(led.reduced(led.getWidth() * 0.2f,
                                               led.getHeight() * 0.34f),
                                   ledCorner * 0.7f);

            if (hold)
            {
                g.setColour(TealLookAndFeel::cream().withAlpha(0.9f));
                g.drawRoundedRectangle(led.expanded(1.0f), ledCorner,
                                       juce::jmax(1.0f, ledH * 0.12f));
            }
        }
        else
        {
            // unlit but faintly visible
            g.setColour(amber.withAlpha(0.10f));
            g.fillRoundedRectangle(led, ledCorner);
            g.setColour(juce::Colours::black.withAlpha(0.35f));
            g.drawRoundedRectangle(led, ledCorner, 0.8f);
        }

        // small cream dB legend to the right of the LED
        const juce::Rectangle<float> legend(led.getRight() + inner.getWidth() * 0.08f,
                                            rowY, inner.getWidth() - ledW - inner.getWidth() * 0.08f,
                                            rowH);
        juce::Font f(juce::jlimit(8.0f, 13.0f, rowH * 0.55f), juce::Font::plain);
        f.setHorizontalScale(0.9f);
        g.setFont(f);
        g.setColour(TealLookAndFeel::cream().withAlpha(lit ? 0.9f : 0.6f));
        g.drawFittedText(formatThreshold(threshold), legend.toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.7f);
    }
}
} // namespace tk84
