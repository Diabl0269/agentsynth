// MorphMapDirections.cpp -- the bars on the map's right edge, one per hidden direction (Morph Z, then Morph 4, 5 and
// 6): switching them on and off, where each sits, how they look, the caption naming what they set, and their
// screen-reader names. All four follow one rule: they set the selected dot's place, or the ring's while the ring is
// the selection.
#include "MorphMap.h"
#include "MorphMapInternal.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kKeyStride = 256;          // tween keys: a dot's index (or -1, the ring) plus the axis times this
constexpr float kGreyedAlpha = 0.3f;     // a bar whose direction has too few shapes to count
constexpr float kBarLabelHeight = 11.0f; // "Z", "4", "5", "6" under the bars
constexpr float kCaptionSwatch = 7.0f;

/** The fewest shapes that let Morph `axis` + 3 count. */
int shapesNeeded(int axis) { return axis + 4; }
} // namespace

int MorphMap::hiddenKey(int index, int axis) noexcept { return index + axis * kKeyStride; }

float MorphMap::hiddenValue(int target, int axis) const {
    if (target < 0)
        return axis == 0 ? ringDepth_ : ringExtra_[(size_t)(axis - 1)];
    const auto& dot = dots_[(size_t)target];
    return axis == 0 ? dot.z : dot.extra[(size_t)(axis - 1)];
}

void MorphMap::storeHidden(int target, int axis, float value) {
    if (target < 0)
        (axis == 0 ? ringDepth_ : ringExtra_[(size_t)(axis - 1)]) = value;
    else
        (axis == 0 ? dots_[(size_t)target].z : dots_[(size_t)target].extra[(size_t)(axis - 1)]) = value;
}

float MorphMap::drawnHidden(int target, int axis) const {
    return depthTween_.drawnAt(hiddenKey(target, axis), {hiddenValue(target, axis), 0.0f}).x;
}

bool MorphMap::isAxisShown(int axis) const noexcept {
    return axis == 0 ? depthOn_ : (shownDirections_ & (1u << (axis - 1))) != 0;
}

bool MorphMap::isAxisActive(int axis) const noexcept {
    return axis == 0 ? depthOn_ : (activeDirections_ & (1u << (axis - 1))) != 0;
}

float MorphMap::extraSpan() const noexcept {
    return (float)kExtraPitch * (extraReveal_[0] + extraReveal_[1] + extraReveal_[2]);
}

void MorphMap::setDirections(unsigned shown, unsigned active, bool animate) {
    if (shown == shownDirections_ && active == activeDirections_)
        return;
    endWheelGesture();
    const bool moved = shown != shownDirections_;
    shownDirections_ = shown;
    activeDirections_ = active;
    updateDepthStop();
    refreshStopNames();
    if (!moved) {
        repaint();
        return;
    }
    const auto from = extraReveal_;
    std::array<float, 3> to{};
    for (int i = 0; i < 3; ++i)
        to[(size_t)i] = (shown & (1u << i)) != 0 ? 1.0f : 0.0f;
    const auto land = [this, to] {
        extraReveal_ = to;
        extraAlpha_ = 1.0f;
        layoutStops();
        repaint();
    };
    const bool can = animate && !animationsOff() && (isShowing() || animatesOffScreenForTest());
    if (!can || prefersReducedMotion()) {
        extraDriver_.stop(depthUpdater_);
        land();
        if (can) { // Reduce Motion: the geometry lands at once and the bars fade in
            extraAlpha_ = 0.0f;
            extraDriver_.start(
                depthUpdater_, motionMs(kDepthMotionMs, kDepthMotionMs * 0.5), [](float t) { return t; },
                [this](float t) {
                    extraAlpha_ = t;
                    repaint();
                });
        }
        return;
    }
    extraAlpha_ = 1.0f;
    extraDriver_.start(
        depthUpdater_, kDepthMotionMs, [](float t) { return easeOutCubic(t); },
        [this, from, to](float t) {
            for (size_t i = 0; i < 3; ++i)
                extraReveal_[i] = from[i] + (to[i] - from[i]) * t;
            layoutStops();
            repaint();
        },
        land);
    layoutStops();
    repaint();
}

/** Bar `axis` stands one pitch right of the bars shown before it, growing out as it is revealed. */
juce::Rectangle<float> MorphMap::getHiddenStripBounds(int axis) const {
    const float reveal = axis == 0 ? reveal_ : extraReveal_[(size_t)(axis - 1)];
    if (reveal <= 0.0f)
        return {};
    const auto travel = getTravelArea();
    float x = getPlotArea().getRight() + kStripGap * reveal_;
    for (int i = 0; i < axis; ++i)
        x += (float)kExtraPitch * extraReveal_[(size_t)i];
    return {x, travel.getY(), (float)kStripThickness * reveal, travel.getHeight()};
}

/** The bar stops exist only while their bars show; one that leaves while it holds the keyboard hands it to the
    cursor. */
void MorphMap::updateDepthStop() {
    for (int axis = 0; axis < kHiddenAxes; ++axis) {
        auto& stop = *stripStops_[2 + axis];
        const bool shown = isAxisShown(axis) && depthOn_ && cursorVisible_;
        if (!shown && stop.hasKeyboardFocus(false))
            takeFocus(*cursorStop_);
        stop.setVisible(shown);
        if (shown)
            stop.placeOver(getHiddenStripBounds(axis).expanded(2.0f));
    }
}

juce::String MorphMap::targetName() const {
    const int target = depthTarget();
    if (target < 0)
        return "Position";
    return dotName(target);
}

juce::String MorphMap::getBarsCaption() const {
    return depthOn_ && cursorVisible_ ? "Bars: " + targetName() : juce::String();
}

/** Each bar's stop says what it sets: the selected shape's place or the position (the ring), its value, and for a
    greyed bar why it does nothing. */
void MorphMap::refreshHiddenStopNames() {
    const int target = depthTarget();
    const bool onDot = target >= 0;
    const auto kind = words_.dot.toLowerCase();
    for (int axis = 0; axis < kHiddenAxes; ++axis) {
        auto& stop = *stripStops_[2 + axis];
        const juce::String value(isAxisShown(axis) ? hiddenValue(target, axis) : 0.5f, 2);
        if (axis == 0) {
            stop.setComponentID("morphStripZ");
            const auto name = words_.axis + " Z";
            stop.setTitle(onDot ? targetName() + " depth, " + value : name + ", " + value);
            stop.setDescription(onDot ? "Slider for the selected " + kind + "'s depth"
                                      : "Slider for the " + words_.ring + "'s depth");
            stop.setTooltip(onDot ? "Depth of the selected " + kind +
                                        " - drag up and down. Click the ring to set the position"
                                  : name + " - drag to move the " + words_.ring + " in depth. Click a dot to set its " +
                                        kind + "'s place");
            continue;
        }
        const auto name = words_.axis + " " + juce::String(axis + 3);
        stop.setComponentID("morphStrip" + juce::String(axis + 3));
        if (!isAxisActive(axis)) {
            const auto reason = name + " needs " + juce::String(shapesNeeded(axis)) + " " + kind + "s";
            stop.setTitle(reason);
            stop.setDescription("No effect until the map has enough " + kind + "s. Its menu can remove it");
            stop.setTooltip(reason + ". It has no effect until then; right-click to remove it");
            continue;
        }
        stop.setTitle(onDot ? targetName() + " " + name + ", " + value : name + ", " + value);
        stop.setDescription(onDot ? "Slider for the selected " + kind + "'s place on " + name
                                  : "Slider for the position's place on " + name);
        stop.setTooltip(
            onDot ? name + " of the selected " + kind + " - drag up and down. Click the ring to set the position"
                  : name + " of the position - drag up and down. Click a dot to set its " + kind + "'s place");
    }
}

/** Above the plot: a swatch in the target's colour and "Bars: <shape>" or "Bars: Position". */
void MorphMap::paintCaption(juce::Graphics& g) const {
    if (reveal_ <= 0.0f || !cursorVisible_)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const float alpha = revealAlpha_ * reveal_;
    const juce::Font font{juce::FontOptions(11.0f)};
    const auto text = "Bars: " + targetName(); // not getBarsCaption(): it is empty while the flat map fades this out
    const float width = juce::GlyphArrangement::getStringWidth(font, text);
    const float right = (float)getWidth() - 4.0f;
    const auto area = juce::Rectangle<float>(width + 2.0f, (float)kCaptionHeight).withRightX(right).withY(2.0f);
    g.setFont(font);
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.drawText(text, area, juce::Justification::centredRight, false);
    g.setColour(getDepthSliderColour().withMultipliedAlpha(alpha));
    g.fillEllipse(area.getX() - kCaptionSwatch - 3.0f, area.getCentreY() - kCaptionSwatch * 0.5f, kCaptionSwatch,
                  kCaptionSwatch);
}

/** One bar: a track, a fill from the bottom in the target's colour, a thumb, and the ring's modulation bar, which fades
    out while a dot is selected. A greyed bar is its faint track alone. */
void MorphMap::paintHiddenStrip(juce::Graphics& g, int axis) const {
    const auto strip = getHiddenStripBounds(axis);
    if (strip.isEmpty())
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const float reveal = axis == 0 ? reveal_ : extraReveal_[(size_t)(axis - 1)];
    const float alpha = (axis == 0 ? revealAlpha_ : extraAlpha_) * reveal;
    const bool greyed = axis > 0 && !isAxisActive(axis);
    g.setColour(colors.border.withAlpha(0.8f * alpha * (greyed ? kGreyedAlpha * 2.0f : 1.0f)));
    g.fillRoundedRectangle(strip, 3.0f);
    if (extraSpan() > 0.0f) { // more than one bar: say which is which
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.setColour(colors.textMuted.withMultipliedAlpha(alpha * (greyed ? kGreyedAlpha * 2.0f : 1.0f)));
        const auto label = juce::Rectangle<float>(16.0f, kBarLabelHeight)
                               .withCentre({strip.getCentreX(), getPlotArea().getBottom() + kBarLabelHeight * 0.5f});
        g.drawText(axis == 0 ? juce::String("Z") : juce::String(axis + 3), label, juce::Justification::centred, false);
    }
    if (greyed)
        return;
    const int target = depthTarget();
    const float value = drawnHidden(target, axis);
    g.setColour(getDepthSliderColour().withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(strip.withTop(strip.getBottom() - juce::jmax(6.0f, strip.getHeight() * value)), 3.0f);
    const juce::Point<float> thumb{strip.getCentreX(), strip.getBottom() - strip.getHeight() * value};
    const float radius = 5.0f * reveal;
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.fillEllipse(thumb.x - radius, thumb.y - radius, radius * 2.0f, radius * 2.0f);
    const Axis self = static_cast<Axis>((int)Axis::Z + axis);
    if (stripAt(synth::ui::pointerIn(*this).toFloat()) == self && !isDragReadoutShown()) {
        g.setColour(colors.textPrimary.withAlpha(0.35f * alpha)); // the thumb's soft hover ring
        g.drawEllipse(thumb.x - radius - 3.0f, thumb.y - radius - 3.0f, radius * 2.0f + 6.0f, radius * 2.0f + 6.0f,
                      1.5f);
    }
    if (const float bar = depthModAlpha_ * alpha; bar > 0.0f) {
        g.beginTransparencyLayer(bar);
        paintStripModulation(g, self);
        g.endTransparencyLayer();
    }
}

} // namespace synth::ui
