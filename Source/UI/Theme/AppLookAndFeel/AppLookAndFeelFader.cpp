#include "AppLookAndFeelFader.h"
#include "AppLookAndFeel.h"
#include "KnobPainter.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Theme/BipolarMark.h"
#include "UI/Theme/ControlDepth.h"

namespace synth::theme {

// Concern: the fader (linear slider) look -- slot + fill, cap, state overlays; one draw path per style
// (the user's fader style) sharing the slot / cap helpers.

namespace fader {

namespace {

// The thickest ring any built-in theme paints (a light theme's, 2.5 x a 1 px border): the room kept for it.
constexpr float kWidestRingThickness = 2.5f;
constexpr float kSlotOverhang = 2.0f; // the slot runs this far past each end of the travel

// Fits a nominal length inside `available` (never below 4 px so the cap stays visible).
float fit(float nominal, int available) { return juce::jmax(4.0f, juce::jmin(nominal, (float)available)); }

juce::Rectangle<float> slotRect(juce::Rectangle<float> travel, bool vertical, float thickness) {
    const auto centre = travel.getCentre();
    return vertical ? juce::Rectangle<float>(thickness, travel.getHeight() + 2 * kSlotOverhang).withCentre(centre)
                    : juce::Rectangle<float>(travel.getWidth() + 2 * kSlotOverhang, thickness).withCentre(centre);
}

// The start of `area` along the travel (its bottom for a vertical fader), moved `mark` of the way to its middle.
float originIn(juce::Rectangle<float> area, bool vertical, float mark) {
    const float start = vertical ? area.getBottom() : area.getX();
    const float middle = vertical ? area.getCentreY() : area.getCentreX();
    return start + (middle - start) * juce::jlimit(0.0f, 1.0f, mark);
}

// The part of `area` between the fill's origin (the travel's start, or its middle for a bipolar fader) and the cap
// centre.
juce::Rectangle<float> spanTo(juce::Rectangle<float> area, float sliderPos, bool vertical, float mark) {
    const float origin = originIn(area, vertical, mark);
    const float lo = vertical ? area.getY() : area.getX();
    const float hi = vertical ? area.getBottom() : area.getRight();
    const float pos = juce::jlimit(lo, hi, sliderPos);
    const float a = juce::jmin(origin, pos);
    const float b = juce::jmax(origin, pos);
    return vertical ? area.withY(a).withHeight(b - a) : area.withX(a).withWidth(b - a);
}

// The part of `slot` (1 px inset) from the fill's origin up to the cap centre.
juce::Rectangle<float> fillRect(juce::Rectangle<float> slot, float sliderPos, bool vertical, float mark) {
    return spanTo(slot.reduced(1.0f), sliderPos, vertical, mark);
}

void drawSlot(juce::Graphics& g, juce::Colour body, juce::Colour outline, juce::Rectangle<float> slot) {
    const float r = juce::jmin(slot.getWidth(), slot.getHeight()) * 0.5f;
    g.setColour(body);
    g.fillRoundedRectangle(slot, r);
    g.setColour(outline);
    g.drawRoundedRectangle(slot.reduced(0.5f), r - 0.5f, 1.0f);
}

void drawSolidFill(juce::Graphics& g, juce::Colour colour, juce::Rectangle<float> slot, float sliderPos, bool vertical,
                   float mark) {
    const auto fill = fillRect(slot, sliderPos, vertical, mark);
    g.setColour(colour);
    g.fillRoundedRectangle(fill, (juce::jmin(slot.getWidth(), slot.getHeight()) - 2.0f) * 0.5f);
}

// Analog: 11 dots beside the slot, lit in the fader's colour up to the value.
void drawTickDots(juce::Graphics& g, const Theme& theme, juce::Colour colour, juce::Rectangle<float> travel,
                  float sliderPos, bool vertical, const Metrics& m, float mark) {
    constexpr int kDots = 11;
    const auto centre = travel.getCentre();
    const float off = m.slot * 0.5f + 3.5f;
    const float origin = originIn(travel, vertical, mark);
    const float lo = juce::jmin(origin, sliderPos) - 0.5f;
    const float hi = juce::jmax(origin, sliderPos) + 0.5f;
    for (int i = 0; i < kDots; ++i) {
        const float t = (float)i / (float)(kDots - 1);
        const float along =
            vertical ? travel.getBottom() - t * travel.getHeight() : travel.getX() + t * travel.getWidth();
        const bool lit = mark <= 0.0f ? (vertical ? along >= sliderPos - 0.5f : along <= sliderPos + 0.5f)
                                      : along >= lo && along <= hi;
        g.setColour(lit ? colour : theme.colors.textDisabled.withAlpha(0.6f));
        const juce::Point<float> at =
            vertical ? juce::Point<float>(centre.x + off, along) : juce::Point<float>(along, centre.y + off);
        g.fillEllipse(juce::Rectangle<float>(2.0f, 2.0f).withCentre(at));
    }
}

void drawAnalogSlot(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> travel, float sliderPos,
                    bool vertical, const Metrics& m, juce::Colour colour, float mark) {
    const auto& c = theme.colors;
    const auto slot = slotRect(travel, vertical, m.slot);
    drawSlot(g, c.bg0, c.border, slot);
    // Soft inner shadow down the slot's leading side.
    const auto inner = slot.reduced(1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.35f * juce::jlimit(0.0f, 1.0f, theme.treatment.shadow)));
    g.fillRoundedRectangle(vertical ? inner.withWidth(1.5f) : inner.withHeight(1.5f), 0.75f);
    drawTickDots(g, theme, colour, travel, sliderPos, vertical, m, mark);
    const auto fill = fillRect(slot, sliderPos, vertical, mark);
    // 60% at the fill's start (its origin), full at the cap.
    const float origin = originIn(slot.reduced(1.0f), vertical, mark);
    const auto from = vertical ? juce::Point<float>(fill.getX(), origin) : juce::Point<float>(origin, fill.getY());
    const auto to = vertical ? juce::Point<float>(fill.getX(), sliderPos) : juce::Point<float>(sliderPos, fill.getY());
    if (from.getDistanceFrom(to) > 1.0f)
        g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.6f), from, colour, to, false));
    else
        g.setColour(colour);
    g.fillRoundedRectangle(fill, (m.slot - 2.0f) * 0.5f);
}

void drawNeonSlot(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> travel, float sliderPos, bool vertical,
                  const Metrics& m, juce::Colour colour, float mark) {
    const auto slot = slotRect(travel, vertical, m.slot);
    drawSlot(g, theme.colors.bg0, theme.colors.border, slot);
    const auto fill = fillRect(slot, sliderPos, vertical, mark);
    const auto full = slot.reduced(1.0f);
    const float along = vertical ? full.getHeight() : full.getWidth();
    const float pos01 = along > 0.0f ? (vertical ? fill.getHeight() : fill.getWidth()) / along : 0.0f;
    const float glow = neonGlowStrength(theme, pos01);
    const float radius = (m.slot - 2.0f) * 0.5f;
    const float alphas[] = {0.18f, 0.32f, 0.55f};
    const float grows[] = {4.0f, 2.5f, 1.0f};
    for (int i = 0; i < 3; ++i) {
        g.setColour(colour.withAlpha(0.55f * glow * alphas[i]));
        g.fillRoundedRectangle(fill.expanded(grows[i]), radius + grows[i]);
    }
    drawSolidFill(g, colour, slot, sliderPos, vertical, mark);
}

void drawRingSlot(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> travel, float sliderPos, bool vertical,
                  juce::Colour colour, float mark) {
    const auto slot = slotRect(travel, vertical, 2.0f);
    g.setColour(theme.colors.border);
    g.fillRoundedRectangle(slot, 1.0f);
    const auto fill = spanTo(slot, sliderPos, vertical, mark);
    g.setColour(colour);
    g.fillRoundedRectangle(fill, 1.0f);
}

void drawSlotAndFill(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> travel, float sliderPos,
                     bool vertical, const Metrics& m, KnobStyle style, juce::Colour colour, float mark) {
    const auto& c = theme.colors;
    switch (style) {
    case KnobStyle::Analog:
        drawAnalogSlot(g, theme, travel, sliderPos, vertical, m, colour, mark);
        return;
    case KnobStyle::Neon:
        drawNeonSlot(g, theme, travel, sliderPos, vertical, m, colour, mark);
        return;
    case KnobStyle::Ring:
        drawRingSlot(g, theme, travel, sliderPos, vertical, colour, mark);
        return;
    case KnobStyle::Hardware: {
        const auto slot = slotRect(travel, vertical, m.slot);
        drawSlot(g, c.knobSkirt, c.border, slot);
        drawSolidFill(g, colour, slot, sliderPos, vertical, mark);
        return;
    }
    case KnobStyle::Classic:
        break;
    }
    const auto slot = slotRect(travel, vertical, m.slot);
    drawSlot(g, c.bg0, c.border, slot);
    drawSolidFill(g, colour, slot, sliderPos, vertical, mark);
}

juce::Colour capOutline(const Theme& theme, const State& state, juce::Colour restColour) {
    return state.dragging ? theme.colors.accent : state.hover ? theme.colors.textMuted : restColour;
}

// A line across the cap, centred `shift` px off its centre along the travel.
void drawCapLine(juce::Graphics& g, juce::Rectangle<float> cap, bool vertical, float half, float shift,
                 juce::Colour colour, float width) {
    const auto centre = cap.getCentre();
    juce::Path line;
    if (vertical)
        line.addLineSegment({centre.x - half, centre.y + shift, centre.x + half, centre.y + shift}, 0.0f);
    else
        line.addLineSegment({centre.x + shift, centre.y - half, centre.x + shift, centre.y + half}, 0.0f);
    g.setColour(colour);
    g.strokePath(line, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// Ring style: a round pointer dot instead of the pill (the pill rectangle stays the hit area).
void drawRingCap(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> cap, const State& state) {
    const float d = juce::jmin(cap.getWidth(), cap.getHeight());
    const auto dot = juce::Rectangle<float>(d, d).withCentre(cap.getCentre());
    g.setColour(theme.colors.knobPointer);
    g.fillEllipse(dot);
    if (state.dragging || state.hover) {
        g.setColour(capOutline(theme, state, theme.colors.textDisabled));
        g.drawEllipse(dot.reduced(0.5f), 1.0f);
    }
}

void drawCap(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> cap, bool vertical, const Metrics& m,
             const State& state, juce::Colour colour) {
    const auto& c = theme.colors;
    if (state.style == KnobStyle::Ring) {
        drawRingCap(g, theme, cap, state);
        return;
    }

    // Cheap drop shadow: an offset translucent copy of the cap, no blur. The Depth level (ControlDepth, the same
    // numbers a knob cap uses) sets it: none at Flat, as drawn today at Soft, deeper and larger at Rich.
    const float reach = capShadowReach(theme);
    const float shadow = capShadowAlpha(0.35f * juce::jlimit(0.0f, 1.0f, theme.treatment.shadow), theme);
    if (shadow > 0.0f) {
        g.setColour(juce::Colours::black.withAlpha(shadow));
        g.fillRoundedRectangle(cap.expanded((reach - 1.0f) * 1.5f).translated(0.0f, 1.0f * reach),
                               m.radius + (reach - 1.0f) * 1.5f);
    }

    if (state.style == KnobStyle::Neon) {
        g.setColour(c.knobBody);
    } else if (capIsFlat(theme)) {
        g.setColour(c.surfaceHi);
    } else {
        const auto from = cap.getTopLeft();
        const auto to = vertical ? cap.getBottomLeft() : cap.getTopRight();
        g.setGradientFill(juce::ColourGradient(c.surfaceHi, from, c.knobBody, to, false));
    }
    g.fillRoundedRectangle(cap, m.radius);

    if (state.style == KnobStyle::Hardware && !capIsFlat(theme)) {
        g.setColour(c.knobCapHighlight);
        const auto inner = cap.reduced(1.0f);
        g.fillRoundedRectangle(vertical ? inner.withHeight(cap.getHeight() * 0.45f)
                                        : inner.withWidth(cap.getWidth() * 0.45f),
                               juce::jmax(0.0f, m.radius - 1.0f));
    }

    // Rest outline in textDisabled: border is too close to the cap fill on dark themes.
    g.setColour(capOutline(theme, state, c.textDisabled));
    g.drawRoundedRectangle(cap.reduced(0.5f), juce::jmax(0.0f, m.radius - 0.5f), 1.0f);
    paintCapRimRect(g, cap, m.radius, theme);

    // Centre line: the exact value position, like the rotary knob's pointer.
    const float half = vertical ? m.groove * 0.5f : m.groove * 0.5f - 2.0f;
    if (state.style == KnobStyle::Hardware) {
        drawCapLine(g, cap, vertical, half, -2.5f, c.knobPointer.withAlpha(0.8f), 1.0f);
        drawCapLine(g, cap, vertical, half, 2.5f, c.knobPointer.withAlpha(0.8f), 1.0f);
    } else {
        drawCapLine(g, cap, vertical, half, 0.0f, state.style == KnobStyle::Neon ? colour : c.knobPointer, 1.5f);
    }
}

void drawCentreNotches(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> travel, bool vertical,
                       const Metrics& m, float mark) {
    if (mark <= 0.0f)
        return;
    const auto [a, b] = centreNotches(travel, vertical, m);
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(mark));
    g.drawLine(a, 1.5f);
    g.drawLine(b, 1.5f);
}

void drawFocusRing(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> cap, const Metrics& m) {
    const float reach = synth::ui::kFocusRingGap + synth::ui::focusRingThickness(theme);
    synth::ui::paintFocusRingForTheme(g, theme, cap.expanded(reach), m.radius + reach);
}

} // namespace

float fillOrigin(juce::Rectangle<float> travel, bool vertical, float mark) { return originIn(travel, vertical, mark); }

// A notch starts 1.5 px off the slot's edge and reaches 4 px out, so it reads as a mark on the track, not a part of
// its fill, and stays inside the cap's width so the slider's bounds hold it.
std::pair<juce::Line<float>, juce::Line<float>> centreNotches(juce::Rectangle<float> travel, bool vertical,
                                                              const Metrics& m) {
    const auto c = travel.getCentre();
    const float near = m.slot * 0.5f + 1.5f;
    const float far = juce::jmin(near + 4.0f, juce::jmax(near + 1.0f, (vertical ? m.capW : m.capH) * 0.5f + 1.0f));
    if (vertical)
        return {{c.x - far, c.y, c.x - near, c.y}, {c.x + near, c.y, c.x + far, c.y}};
    return {{c.x, c.y - far, c.x, c.y - near}, {c.x, c.y + near, c.x, c.y + far}};
}

juce::Rectangle<float> capBounds(juce::Rectangle<float> travel, float sliderPos, bool vertical, const Metrics& m) {
    const auto centre = travel.getCentre();
    const juce::Point<float> at =
        vertical ? juce::Point<float>(centre.x, sliderPos) : juce::Point<float>(sliderPos, centre.y);
    return juce::Rectangle<float>(m.capW, m.capH).withCentre(at);
}

Metrics metricsFor(bool vertical, int width, int height) {
    if (!vertical)
        return {4.0f, 10.0f, fit(18.0f, height - 2), 3.0f, 10.0f};
    if (width >= kLargeMinWidth && height >= kLargeMinHeight)
        return {6.0f, fit(30.0f, width), 14.0f, 4.0f, 18.0f};
    return {4.0f, fit(18.0f, width), 7.0f, 2.0f, 10.0f};
}

int thumbRadiusFor(bool vertical, int width, int height) {
    const auto m = metricsFor(vertical, width, height);
    const float along = vertical ? m.capH : m.capW;
    // A horizontal fader sits beside its value box: its cap and focus ring (the shared gap plus its stroke beyond the
    // cap) end a clear gap before the box, so the ring never touches the text at the maximum.
    const float margin = vertical ? 2.0f : synth::ui::kFocusRingGap + kWidestRingThickness + 2.0f;
    return (int)std::ceil(along * 0.5f + margin);
}

void paint(juce::Graphics& g, const Theme& theme, juce::Rectangle<int> travelBounds, juce::Point<int> sliderSize,
           float sliderPos, bool vertical, const State& state) {
    const auto travel = travelBounds.toFloat();
    const auto m = metricsFor(vertical, sliderSize.x, sliderSize.y);
    const auto cap = capBounds(travel, sliderPos, vertical, m);

    const bool greyed = !state.enabled || state.dimmed;
    if (greyed)
        g.beginTransparencyLayer(AppLookAndFeel::kDisabledControlAlpha);
    const juce::Colour colour = !state.enabled                      ? theme.colors.textDisabled
                                : state.valueColour.isTransparent() ? theme.colors.accent
                                                                    : state.valueColour;
    drawSlotAndFill(g, theme, travel, sliderPos, vertical, m, state.style, colour, state.bipolarMark);
    drawCentreNotches(g, theme, travel, vertical, m, state.bipolarMark);
    drawCap(g, theme, cap, vertical, m, state, colour);
    if (greyed)
        g.endTransparencyLayer();

    if (state.focused && state.enabled)
        drawFocusRing(g, theme, cap, m);
}

} // namespace fader

int AppLookAndFeel::getSliderThumbRadius(juce::Slider& slider) {
    if (!slider.isBar() && (slider.isHorizontal() || slider.isVertical()))
        return fader::thumbRadiusFor(slider.isVertical(), slider.getWidth(), slider.getHeight());
    return LookAndFeel_V4::getSliderThumbRadius(slider);
}

void AppLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                      float /*minSliderPos*/, float /*maxSliderPos*/, juce::Slider::SliderStyle style,
                                      juce::Slider& slider) {
    const bool vertical = (style == juce::Slider::LinearVertical || style == juce::Slider::LinearBarVertical);
    fader::State state;
    state.enabled = slider.isEnabled();
    state.dimmed = paintsDimmed(slider);
    state.dragging = slider.isMouseButtonDown();
    state.hover = slider.isMouseOverOrDragging() && !state.dragging;
    // Its own parts count (the value box being typed in), a switch inside it does not: that one rings itself.
    const auto* holder = juce::Component::getCurrentlyFocusedComponent();
    state.focused = slider.hasKeyboardFocus(true) && synth::ui::focusMarksShownOn(holder) &&
                    dynamic_cast<const synth::ui::CardSegmentedSwitch*>(holder) == nullptr;
    state.style = faderStyleFor(slider);
    state.valueColour = knobValueColour(slider);
    state.bipolarMark = bipolarMarkOf(slider);
    fader::paint(g, theme, {x, y, width, height}, {slider.getWidth(), slider.getHeight()}, sliderPos, vertical, state);
}

} // namespace synth::theme
