// Illuminated stereo needle VU (spec §4.2): one wide teal face, two needles
// (L cream, R bright teal), warm-white radial backlight when powered, dark
// face and needles at rest when bypassed. Entirely vector, proportional.
#include "VUMeterComponent.h"
#include "TealLookAndFeel.h"

#include <array>
#include <cmath>

namespace tk84
{
namespace
{
    // Printed scale marks, -20..+3 VU. Equal angular spacing between marks;
    // needle positions interpolate linearly between adjacent marks.
    constexpr std::array<float, 11> kMarks {
        -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f
    };
    constexpr int kZeroVuIndex = 7;              // index of the 0 VU mark
    constexpr float kHalfSweep = 0.79f;          // radians either side of vertical

    // VU value -> normalised scale position 0..1 (equal-angle per printed mark)
    float vuToT(float v)
    {
        v = juce::jlimit(kMarks.front(), kMarks.back(), v);

        for (size_t i = 0; i + 1 < kMarks.size(); ++i)
            if (v <= kMarks[i + 1])
                return ((float) i + (v - kMarks[i]) / (kMarks[i + 1] - kMarks[i]))
                       / (float) (kMarks.size() - 1);

        return 1.0f;
    }

    juce::String markText(float v)
    {
        const int i = (int) std::lround(v);
        return i > 0 ? "+" + juce::String(i) : juce::String(i);
    }
}

VUMeterComponent::VUMeterComponent()
{
    setOpaque(false);
    setInterceptsMouseClicks(false, false);
}

VUMeterComponent::~VUMeterComponent() = default;

void VUMeterComponent::setPowered(bool p)
{
    if (powered != p)
    {
        powered = p;
        repaint();
    }
}

void VUMeterComponent::setValues(float l, float r, bool pl, bool pr)
{
    if (juce::approximatelyEqual(vuL, l) && juce::approximatelyEqual(vuR, r)
        && pkL == pl && pkR == pr)
        return;

    vuL = l; vuR = r; pkL = pl; pkR = pr;
    repaint();
}

void VUMeterComponent::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    if (bounds.getWidth() < 40.0f || bounds.getHeight() < 30.0f)
        return;

    const float corner = juce::jmin(6.0f, bounds.getHeight() * 0.06f);

    // ---- bezel ---------------------------------------------------------------
    {
        juce::ColourGradient grad(TealLookAndFeel::charcoal().brighter(0.10f),
                                  bounds.getX(), bounds.getY(),
                                  TealLookAndFeel::charcoalDark().darker(0.4f),
                                  bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(bounds, corner);
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), corner,
                               juce::jmax(1.0f, bounds.getHeight() * 0.015f));
    }

    const auto face = bounds.reduced(bounds.getWidth() * 0.045f,
                                     bounds.getHeight() * 0.075f);
    const float faceCorner = corner * 0.7f;
    const float H = face.getHeight();
    const float W = face.getWidth();

    // Needle geometry: pivot sits below the face
    const float R = juce::jmin(H * 1.05f, W * 0.60f);
    const float cx = face.getCentreX();
    const float arcTopY = face.getY() + H * 0.30f;
    const float py = arcTopY + R;

    auto pointAt = [cx, py] (float t, float radius)
    {
        const float a = -kHalfSweep + t * 2.0f * kHalfSweep;
        return juce::Point<float>(cx + radius * std::sin(a), py - radius * std::cos(a));
    };

    const auto warmWhite = juce::Colour(0xfff6ecd2);
    const auto faceLitCentre = warmWhite.interpolatedWith(TealLookAndFeel::teal(), 0.10f);
    const auto faceLitEdge   = warmWhite.interpolatedWith(TealLookAndFeel::teal(), 0.45f)
                                        .darker(0.18f);
    const auto faceDark      = TealLookAndFeel::teal().darker(0.82f);

    const auto inkColour  = powered ? juce::Colour(0xff26302f)
                                    : TealLookAndFeel::cream().withAlpha(0.28f);
    const auto redColour  = powered ? TealLookAndFeel::ledRed().darker(0.15f)
                                    : TealLookAndFeel::ledRed().darker(0.6f).withAlpha(0.5f);

    juce::Path facePath;
    facePath.addRoundedRectangle(face, faceCorner);

    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(facePath);

        // ---- face + warm-white radial backlight glow -------------------------
        if (powered)
        {
            juce::ColourGradient glow(faceLitCentre, cx, face.getY() + H * 0.42f,
                                      faceLitEdge, face.getX(), face.getBottom(), true);
            glow.addColour(0.55, faceLitCentre.interpolatedWith(faceLitEdge, 0.4f));
            g.setGradientFill(glow);
            g.fillRect(face);

            // hot spot of the backlight lamp
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.fillEllipse(cx - W * 0.28f, face.getY() + H * 0.16f, W * 0.56f, H * 0.55f);
        }
        else
        {
            juce::ColourGradient dark(faceDark.brighter(0.06f), cx, face.getY(),
                                      faceDark.darker(0.25f), cx, face.getBottom(), false);
            g.setGradientFill(dark);
            g.fillRect(face);
        }

        // ---- scale arc --------------------------------------------------------
        const float arcW = juce::jmax(1.2f, H * 0.018f);
        const float tZero = (float) kZeroVuIndex / (float) (kMarks.size() - 1);

        auto strokeArc = [&] (float t0, float t1, float radius, float width,
                              juce::Colour c)
        {
            juce::Path p;
            p.addCentredArc(cx, py, radius, radius, 0.0f,
                            -kHalfSweep + t0 * 2.0f * kHalfSweep,
                            -kHalfSweep + t1 * 2.0f * kHalfSweep, true);
            g.setColour(c);
            g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::butt));
        };

        strokeArc(0.0f, tZero, R, arcW, inkColour);
        strokeArc(tZero, 1.0f, R, arcW * 2.2f, redColour);   // red zone above 0 VU

        // ---- ticks + printed marks --------------------------------------------
        const int numMarks = (int) kMarks.size();
        juce::Font markFont(juce::jlimit(7.0f, 13.0f, H * 0.095f), juce::Font::bold);
        markFont.setHorizontalScale(0.9f);

        for (int i = 0; i < numMarks; ++i)
        {
            const float t = (float) i / (float) (numMarks - 1);
            const bool red = i >= kZeroVuIndex;
            const bool major = (i == 0 || i == kZeroVuIndex || i == numMarks - 1);
            const float tickLen = H * (major ? 0.085f : 0.06f);

            juce::Path tick;
            tick.startNewSubPath(pointAt(t, R - tickLen * 0.35f));
            tick.lineTo(pointAt(t, R + tickLen * 0.65f));
            g.setColour(red ? redColour : inkColour);
            g.strokePath(tick, juce::PathStrokeType(juce::jmax(1.0f, H * (major ? 0.016f : 0.011f))));

            // minor half-way tick between printed marks
            if (i + 1 < numMarks)
            {
                const float tm = (t + (float) (i + 1) / (float) (numMarks - 1)) * 0.5f;
                juce::Path minor;
                minor.startNewSubPath(pointAt(tm, R));
                minor.lineTo(pointAt(tm, R + H * 0.035f));
                g.setColour((i + 1 > kZeroVuIndex ? redColour : inkColour).withMultipliedAlpha(0.7f));
                g.strokePath(minor, juce::PathStrokeType(juce::jmax(0.8f, H * 0.008f)));
            }

            const auto lp = pointAt(t, R + H * 0.16f);
            const float lw = H * 0.28f;
            g.setFont(markFont);
            g.setColour(red ? redColour : inkColour);
            g.drawFittedText(markText(kMarks[(size_t) i]),
                             juce::Rectangle<float>(lp.x - lw * 0.5f, lp.y - H * 0.06f,
                                                    lw, H * 0.12f).toNearestInt(),
                             juce::Justification::centred, 1, 0.6f);
        }

        // ---- face legends -----------------------------------------------------
        {
            juce::Font vuFont(H * 0.24f, juce::Font::bold);
            vuFont.setExtraKerningFactor(0.08f);
            g.setFont(vuFont);
            g.setColour(powered ? inkColour.withAlpha(0.75f)
                                : TealLookAndFeel::cream().withAlpha(0.2f));
            g.drawText("VU", juce::Rectangle<float>(cx - W * 0.2f, face.getY() + H * 0.52f,
                                                    W * 0.4f, H * 0.26f).toNearestInt(),
                       juce::Justification::centred, false);

            juce::Font brandFont(H * 0.075f, juce::Font::bold);
            brandFont.setExtraKerningFactor(0.25f);
            g.setFont(brandFont);
            g.setColour(powered ? inkColour.withAlpha(0.55f)
                                : TealLookAndFeel::cream().withAlpha(0.16f));
            g.drawText("TEAL", juce::Rectangle<float>(cx - W * 0.2f, face.getY() + H * 0.78f,
                                                      W * 0.4f, H * 0.1f).toNearestInt(),
                       juce::Justification::centred, false);
        }

        // ---- needles (L cream, R bright teal; at rest when unpowered) ---------
        auto drawNeedle = [&] (float vu, juce::Colour c)
        {
            const float t = vuToT(powered ? vu : kMarks.front());
            const auto tip = pointAt(t, R * 1.02f);
            const auto tail = pointAt(t, R * 0.10f);
            const float nw = juce::jmax(1.2f, H * 0.016f);

            juce::Path needle;
            needle.startNewSubPath(tail);
            needle.lineTo(tip);

            // soft shadow under the needle sells depth on the lit face
            g.setColour(juce::Colours::black.withAlpha(powered ? 0.30f : 0.15f));
            g.strokePath(needle, juce::PathStrokeType(nw * 1.9f,
                                                      juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
            g.setColour(powered ? c : c.withAlpha(0.4f));
            g.strokePath(needle, juce::PathStrokeType(nw, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        };

        drawNeedle(vuL, TealLookAndFeel::cream().darker(0.12f));
        drawNeedle(vuR, TealLookAndFeel::tealBright());

        // needle hub peeking above the bottom edge
        const float hubR = H * 0.10f;
        g.setColour(TealLookAndFeel::charcoalDark().darker(0.3f));
        g.fillEllipse(cx - hubR, face.getBottom() - hubR * 0.9f, hubR * 2.0f, hubR * 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawEllipse(cx - hubR, face.getBottom() - hubR * 0.9f, hubR * 2.0f, hubR * 2.0f,
                      1.0f);

        // ---- per-channel red PEAK LEDs (lower corners) -------------------------
        auto drawPeakLed = [&] (bool leftSide, bool lit, const juce::String& chan)
        {
            const float ledR = juce::jmax(2.5f, H * 0.045f);
            const float ledX = leftSide ? face.getX() + W * 0.075f
                                        : face.getRight() - W * 0.075f;
            const float ledY = face.getBottom() - H * 0.155f;

            const bool on = powered && lit;
            const auto red = TealLookAndFeel::ledRed();

            if (on)
            {
                g.setColour(red.withAlpha(0.35f));
                g.fillEllipse(ledX - ledR * 2.0f, ledY - ledR * 2.0f, ledR * 4.0f, ledR * 4.0f);
            }

            g.setColour(on ? red : red.darker(0.75f).withAlpha(powered ? 0.8f : 0.4f));
            g.fillEllipse(ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f);
            g.setColour(juce::Colours::black.withAlpha(0.5f));
            g.drawEllipse(ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f, 0.8f);

            if (on)
            {
                g.setColour(juce::Colours::white.withAlpha(0.55f));
                g.fillEllipse(ledX - ledR * 0.35f, ledY - ledR * 0.5f, ledR * 0.7f, ledR * 0.7f);
            }

            juce::Font f(juce::jlimit(6.5f, 11.0f, H * 0.075f), juce::Font::bold);
            f.setExtraKerningFactor(0.08f);
            g.setFont(f);
            g.setColour(powered ? inkColour.withAlpha(0.8f)
                                : TealLookAndFeel::cream().withAlpha(0.25f));

            const juce::Rectangle<float> textArea(
                leftSide ? ledX + ledR * 1.6f : ledX - ledR * 1.6f - W * 0.16f,
                ledY - H * 0.055f, W * 0.16f, H * 0.11f);
            g.drawFittedText(chan + " PEAK", textArea.toNearestInt(),
                             leftSide ? juce::Justification::centredLeft
                                      : juce::Justification::centredRight, 1, 0.7f);
        };

        drawPeakLed(true,  pkL, "L");
        drawPeakLed(false, pkR, "R");

        // ---- glass highlight ----------------------------------------------------
        juce::ColourGradient glass(juce::Colours::white.withAlpha(powered ? 0.10f : 0.05f),
                                   face.getX(), face.getY(),
                                   juce::Colours::transparentWhite,
                                   face.getX(), face.getY() + H * 0.45f, false);
        g.setGradientFill(glass);
        g.fillRect(face.withHeight(H * 0.45f));
    }

    // face rim
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.drawRoundedRectangle(face, faceCorner, juce::jmax(1.0f, H * 0.015f));
}
} // namespace tk84
