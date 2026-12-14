// DrumCellBorder.h -- the one way a border or outline is stroked on a drum cell. A stroke is centred on its path, so
// the path is inset by half the width and its corners rounded by half the width less: the stroke's outer edge is then
// the cell's own rounded rectangle, the shape its fill is drawn on. Every border on a cell (the resting border, the
// stroke preview, the changed outline and its inner canvas-colour line) and the keyboard focus ring (strokeFocusRing:
// concentric with the cell, its inner edge overlapping the cell's edge a fraction of a pixel) goes through here, so
// they line up with each other and with the fill. A hit's fill is inset under the changed outline (changeFillInset) so
// the fill's anti-aliased edge never peeks out past the outline.
#pragma once

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <juce_graphics/juce_graphics.h>

namespace synth::ui::drumcell {

constexpr float kRestingBorderWidth = 1.0f;
constexpr float kStrokeOutlineWidth = 1.5f;
constexpr float kChangeOutlineWidth = 1.5f;

// Strokes a border whose outer edge is `area` (corner radius `radius`), `inset` px further in.
inline void strokeBorder(juce::Graphics& g, juce::Rectangle<float> area, float radius, float width,
                         float inset = 0.0f) {
    const float shrink = inset + width * 0.5f;
    g.drawRoundedRectangle(area.reduced(shrink), std::max(0.0f, radius - shrink), width);
}

// How far the focus ring's inner edge reaches into the cell, so the cell's anti-aliased edge never shows as a seam.
constexpr float kFocusRingOverlap = 0.5f;

// The keyboard focus ring on a cell (or a bar) whose own rounded shape is `cell` / `radius`: the theme's ring
// thickness, in the accent, outside the cell and concentric with it (outer radius = radius + reach), so no corner
// leaves a sliver of the background between the ring and the cell. A square cell (radius 0) gets square corners.
inline void strokeFocusRing(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<float> cell,
                            float radius) {
    const float thickness = synth::ui::focusRingThickness(theme);
    const float reach = thickness - kFocusRingOverlap; // how far the ring's outer edge stands off the cell
    g.setColour(theme.colors.accent);
    strokeBorder(g, cell.expanded(reach), radius > 0.0f ? radius + reach : 0.0f, thickness);
}

// How far a hit's fill pulls in from the cell's edge while the changed outline (at `amount`, 0..1) covers that edge.
inline float changeFillInset(float amount) { return amount * kChangeOutlineWidth * 0.5f; }

} // namespace synth::ui::drumcell
