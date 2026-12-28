// MorphMapPaint.cpp -- how the morph map looks: the plot, one coloured dot per shape, the dark cursor, the
// optional names and the lit edge a cable is about to land on.
#include "MorphMap.h"
#include "MorphMapPalette.h"
#include "MorphPlot.h"
#include "UI/Graph/CardWidgets/CardFaderModBar.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

void MorphMap::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    morphplot::paintPlot(g, bounds, getTravelArea(), colors);

    g.setFont(juce::Font(10.0f));
    for (const int i : getStackOrder()) {
        const auto c = toPixels(getDrawnDot(i).x, getDrawnDot(i).y);
        const auto colour = getDrawnDotColour(i);
        const float scale = getDotScale(i) * getDotDepthScale(i);
        const float alpha = getDotAlpha(i) * moveTween_.alphaFor(i) * getDotDepthAlpha(i);
        const float r = kDotRadius * scale;
        if (i == selected_) {
            g.setColour(colors.textPrimary.withAlpha(0.9f * alpha));
            g.drawEllipse(c.x - (kDotRadius + kDotRingGap) * scale, c.y - (kDotRadius + kDotRingGap) * scale,
                          (kDotRadius + kDotRingGap) * 2.0f * scale, (kDotRadius + kDotRingGap) * 2.0f * scale, 1.5f);
        }
        g.setColour(colour.withMultipliedAlpha(alpha));
        g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        if (showLabels_ && dots_[(size_t)i].name.isNotEmpty()) {
            g.setColour(colors.textMuted.withMultipliedAlpha(alpha * juce::jlimit(0.0f, 1.0f, scale)));
            const bool leftSide = c.x > getWidth() * 0.65f;
            const auto textArea = juce::Rectangle<float>(72.0f, 14.0f).withCentre({c.x, c.y - 14.0f});
            g.drawText(dots_[(size_t)i].name, textArea.withX(leftSide ? c.x - 76.0f : c.x + 4.0f).toNearestInt(),
                       leftSide ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
        }
    }

    for (const auto& m : motions_) {
        if (!m.leaving)
            continue;
        const auto c = toPixels(m.dot.x, m.dot.y);
        const float scale = motionReduced_ ? 1.0f : control_motion::shrinkScale(m.progress);
        const float alpha = motionReduced_ ? 1.0f - easeInCubic(m.progress) : 1.0f;
        const float r = kDotRadius * scale;
        g.setColour(morphShapeColour(colors, m.colourIndex, m.dot.colour).withMultipliedAlpha(alpha));
        g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    }

    if (cursorVisible_) {
        const auto c = toPixels(getDrawnCursor().x, getDrawnCursor().y);
        const float fade = moveTween_.alphaFor(kCursorKey);
        morphplot::paintCursor(g, c, fade, colors);
    }

    if (cursorVisible_) {
        paintStrips(g);
        paintDepthStrip(g);
    }
}

/** The Morph Z slider: a track, a fill from the bottom in the target's colour, a thumb, and the ring's modulation bar,
    which fades out while a dot is selected. */
void MorphMap::paintDepthStrip(juce::Graphics& g) const {
    if (reveal_ <= 0.0f)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto strip = getStripBounds(Axis::Z);
    const float value = getShownDepth();
    const float alpha = revealAlpha_ * reveal_;
    g.setColour(colors.border.withAlpha(0.8f * alpha));
    g.fillRoundedRectangle(strip, 3.0f);
    g.setColour(getDepthSliderColour().withMultipliedAlpha(alpha));
    const float height = juce::jmax(6.0f, strip.getHeight() * value);
    g.fillRoundedRectangle(strip.withTop(strip.getBottom() - height), 3.0f);
    const juce::Point<float> thumb{strip.getCentreX(), strip.getBottom() - strip.getHeight() * value};
    const float radius = 5.0f * reveal_;
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.fillEllipse(thumb.x - radius, thumb.y - radius, radius * 2.0f, radius * 2.0f);
    if (stripAt(synth::ui::pointerIn(*this).toFloat()) == Axis::Z && !isDragReadoutShown()) {
        g.setColour(colors.textPrimary.withAlpha(0.35f * alpha)); // the thumb's soft hover ring
        g.drawEllipse(thumb.x - radius - 3.0f, thumb.y - radius - 3.0f, radius * 2.0f + 6.0f, radius * 2.0f + 6.0f,
                      1.5f);
    }
    if (const float bar = depthModAlpha_ * alpha; bar > 0.0f) {
        g.beginTransparencyLayer(bar);
        paintStripModulation(g, Axis::Z);
        g.endTransparencyLayer();
    }
}

/** Each routing's modulation beside its slider, painted by the helper a card fader's bar uses: the reachable range
    faint underneath (it answers how far the slider could move, so it shows at rest too) and the live bar from the
    slider's value to value plus CV on top. */
void MorphMap::paintStripModulation(juce::Graphics& g, Axis axis) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    for (const auto& m : stripModulation_[(int)axis - 1]) {
        const auto bandColour = m.bandNegative ? colors.modRingNegative : colors.modRingPositive;
        paintCardFaderModBar(g, getModBarBetween(axis, m.bandStart, m.bandEnd), bandColour.withAlpha(0.35f), false);
        paintCardFaderModBar(g, getModBarBetween(axis, m.baseNorm, m.modNorm),
                             m.positive ? colors.modRingPositive : colors.modRingNegative, m.hovered);
    }
}

/** Thin sliders: a track, the accent fill from the start to the value, a thumb at the cursor, and an outline in the
    wire colour while a cable is about to land on it. */
void MorphMap::paintStrips(juce::Graphics& g) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    for (const Axis axis : {Axis::X, Axis::Y}) {
        const auto strip = getStripBounds(axis);
        const float value = axis == Axis::X ? getDrawnCursor().x : getDrawnCursor().y;
        g.setColour(colors.border.withAlpha(0.8f));
        g.fillRoundedRectangle(strip, 3.0f);
        g.setColour(colors.accent);
        if (axis == Axis::X)
            g.fillRoundedRectangle(strip.withWidth(juce::jmax(6.0f, strip.getWidth() * value)), 3.0f);
        else
            g.fillRoundedRectangle(strip.withHeight(juce::jmax(6.0f, strip.getHeight() * value)), 3.0f);
        const auto thumb = axis == Axis::X
                               ? juce::Point<float>(strip.getX() + strip.getWidth() * value, strip.getCentreY())
                               : juce::Point<float>(strip.getCentreX(), strip.getY() + strip.getHeight() * value);
        g.setColour(colors.textPrimary);
        g.fillEllipse(thumb.x - 5.0f, thumb.y - 5.0f, 10.0f, 10.0f);
        paintStripModulation(g, axis);
    }
}

void MorphMap::paintOverChildren(juce::Graphics& g) {
    // The ring stands the shared gap off the plot, so it is centred on it however the strips and bars are laid round
    // it.
    paintFocusRing(g, getPlotArea().expanded(kFocusRingGap), *this, morphplot::kCornerRadius + kFocusRingGap);
}

} // namespace synth::ui
