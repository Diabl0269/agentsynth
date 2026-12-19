#pragma once

#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

// FrozenTrackLook: how a frozen track reads, in one place so the header's lit chip, the clip lane's dimmed clips and
// the mixer strip agree. `amount` is 0 (live) to 1 (frozen) and moves with TrackFreezeFade, so every surface eases
// over the same time. Colours come from the theme tokens passed in, never from literals.
namespace synth::ui {

/** The share of a clip's colour that is pulled toward the cool tint once the track is frozen. */
inline constexpr float kFrozenTintMix = 0.32f;
/** How much of a clip's colour strength is left once frozen (less saturated, a little darker). */
inline constexpr float kFrozenColourKeep = 0.55f;

/** A frozen track's clip body: `base` drained of colour and pulled toward `tint`, `amount` of the way. */
inline juce::Colour frozenClipColour(juce::Colour base, juce::Colour tint, float amount) {
    if (amount <= 0.0f)
        return base;
    const float a = juce::jlimit(0.0f, 1.0f, amount);
    const auto drained = base.withSaturation(base.getSaturation() * (1.0f - a * (1.0f - kFrozenColourKeep)));
    return drained.interpolatedWith(tint.withAlpha(base.getFloatAlpha()), kFrozenTintMix * a);
}

/** The diagonal hatch over a frozen clip, in `ink` (a theme text colour). */
inline juce::Colour frozenHatchColour(juce::Colour ink, float amount) {
    return ink.withAlpha(0.16f * juce::jlimit(0.0f, 1.0f, amount));
}

/** The fill of the lit Freeze chip: the accent, `amount` of the way up from nothing. */
inline juce::Colour frozenChipFill(juce::Colour accent, float amount) {
    return accent.withMultipliedAlpha(juce::jlimit(0.0f, 1.0f, amount));
}

/** The glyph ink on the Freeze chip: muted when live, the page colour on the lit fill once frozen. */
inline juce::Colour frozenChipInk(juce::Colour muted, juce::Colour onLit, float amount) {
    return muted.interpolatedWith(onLit, juce::jlimit(0.0f, 1.0f, amount));
}

/** A snowflake in `area` (three lines through the centre, each arm with a small V near its tip): the chip's glyph and
 *  the frozen mark on a clip. */
inline void paintSnowflake(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink) {
    const auto centre = area.getCentre();
    const float radius = area.getWidth() * 0.5f;
    const float tick = radius * 0.32f;
    juce::Path flake;
    for (int arm = 0; arm < 6; ++arm) {
        const float angle = juce::MathConstants<float>::pi / 3.0f * (float)arm;
        const juce::Point<float> direction(std::cos(angle), std::sin(angle));
        const auto mid = centre + direction * (radius * 0.62f);
        flake.startNewSubPath(centre);
        flake.lineTo(centre + direction * radius);
        for (const float side : {-1.0f, 1.0f}) {
            const float branch = angle + side * juce::MathConstants<float>::pi * 0.28f;
            flake.startNewSubPath(mid);
            flake.lineTo(mid + juce::Point<float>(std::cos(branch), std::sin(branch)) * tick);
        }
    }
    g.setColour(ink);
    g.strokePath(flake, juce::PathStrokeType(1.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}

/** Diagonal hatch lines (rising to the right) over `visible`, with their phase anchored to `anchorX`, the true left
 *  edge of the clip, never to `visible`. A repaint of a narrow strip (the playhead's) therefore draws the same stripes
 *  the whole clip would; a phase taken from the repainted area shifts per strip and shows as upright bands. The line
 *  offset is reduced modulo `gap` in double, so a very wide clip at deep zoom keeps its precision. */
inline void paintAnchoredHatch(juce::Graphics& g, juce::Rectangle<float> visible, double anchorX, float gap) {
    if (visible.isEmpty() || gap <= 0.0f)
        return;
    const double height = (double)visible.getHeight();
    const double first = std::ceil(((double)visible.getX() - height - anchorX) / (double)gap);
    const double firstX = anchorX + first * (double)gap;
    // Lines start at their bottom end; the stripe at `x` runs up to `x + height`.
    for (double x = firstX; x < (double)visible.getRight(); x += (double)gap)
        g.drawLine((float)x, visible.getBottom(), (float)(x + height), visible.getY(), 1.0f);
}

/** What a frozen clip carries over its body: a diagonal hatch and, when it is wide enough, a snowflake in its lower
 *  right corner, both `amount` of the way in. `body` is the visible span of the clip's body and `whole` all of it (the
 *  same when it is all showing): the hatch phase, the snowflake's place and whether it fits follow `whole`, so a
 *  repaint of a narrow strip draws what one whole paint does. `ink` is a theme text colour. */
inline void paintFrozenClipOverlay(juce::Graphics& g, juce::Rectangle<float> body, juce::Rectangle<float> whole,
                                   float corner, juce::Colour ink, float amount) {
    if (amount <= 0.0f)
        return;
    constexpr float kHatchGap = 7.0f;
    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path shape;
        shape.addRoundedRectangle(body, corner);
        g.reduceClipRegion(shape);
        g.setColour(frozenHatchColour(ink, amount));
        paintAnchoredHatch(g, body, whole.getX(), kHatchGap);
    }
    constexpr float kMarkSize = 9.0f;
    if (whole.getWidth() >= 4.0f * kMarkSize && whole.getHeight() >= 2.0f * kMarkSize)
        paintSnowflake(g,
                       juce::Rectangle<float>(kMarkSize, kMarkSize)
                           .withCentre({whole.getRight() - kMarkSize, whole.getBottom() - kMarkSize}),
                       ink.withAlpha(0.7f * juce::jlimit(0.0f, 1.0f, amount)));
}

/** The chip's screen-reader name; it names the verb the press will do. */
inline juce::String freezeChipTitle(const juce::String& trackName, bool frozen) {
    return (frozen ? "Unfreeze " : "Freeze ") + (trackName.isNotEmpty() ? trackName : juce::String("track"));
}

/** The chip's tooltip, without its shortcut. */
inline juce::String freezeChipTooltip(bool frozen) {
    return frozen ? "Frozen: this track plays a rendered copy of its sound. Unfreeze brings its instrument and "
                    "effects back exactly as they were."
                  : "Freeze: render this track to audio and switch its instrument and effects off to save CPU. "
                    "Unfreeze brings it back exactly as it was.";
}

/** The track row menu's Freeze item id (the id space of TimelineTrackHeaderComponent's k*MenuId constants). */
inline constexpr int kFreezeTrackMenuId = 2012;

/** The status-bar line for an edit a frozen track refuses. */
inline juce::String frozenEditMessage(const juce::String& trackName) {
    return "Unfreeze " + (trackName.isNotEmpty() ? trackName : juce::String("this track")) + " to edit it";
}

/** The menu item that does what the chip does. */
inline juce::String freezeMenuText(bool frozen) { return frozen ? "Unfreeze Track" : "Freeze Track"; }

} // namespace synth::ui
