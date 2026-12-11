// DrumCellBorder.h -- the one way a border or outline is stroked on a drum cell. A stroke is centred on its path, so
// the path is inset by half the width and its corners rounded by half the width less: the stroke's outer edge is then
// the cell's own rounded rectangle, the shape its fill is drawn on. Every border on a cell (the resting border, the
// stroke preview, the changed outline and its inner canvas-colour line) goes through here, so they line up with each
// other and with the fill. A hit's fill is inset under the changed outline (changeFillInset) so the fill's
// anti-aliased edge never peeks out past the outline.
#pragma once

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

// How far a hit's fill pulls in from the cell's edge while the changed outline (at `amount`, 0..1) covers that edge.
inline float changeFillInset(float amount) { return amount * kChangeOutlineWidth * 0.5f; }

} // namespace synth::ui::drumcell
