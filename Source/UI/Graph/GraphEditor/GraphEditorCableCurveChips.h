#pragma once

// The chips drawn on a cable's wire: the curve chips beside the amount knob of a modulation cable when the preference
// "Show curves on cables" is on (one rectangle serves both the paint and the hit test, so what is pressed is what is
// drawn), and the "xN" voice-count badge of a poly bus (polyBadgeRect). docs/layout/cables.md.

#include "GraphEditorTypes.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

class GraphEditor;

namespace synth::ui::cable_curve_chips {

/** Where the chip of an attenuverter-chain cable starts out, in canvas coordinates: just right of its own knob, clear
 * of the knob's grab radius. Where it is really drawn is `layout`'s answer: that spot, unless a neighbour's knob or
 * chip is there. */
juce::Rectangle<float> chipRect(const graph_editor_types::VisibleCable& cable);

/** Every attenuverter-chain cable's chip, by the cable's attenuverter uid, in canvas coordinates. Each chip sits at its
 *  starting spot (`chipRect`) or, when that spot is on another cable's knob grab area or another chip, at the nearest
 *  free one beside its own knob (left, above, below, then stepped away), so all of them are visible and pressable.
 *  Chips never overlap each other, any chain cable's knob or a card (`cards`: the visible cards' canvas bounds), as far
 * as a free spot exists. Pure geometry of `cables`: the paint, the hit test, the tooltip and the morph repaint all read
 * this one answer. */
using ChipLayout = std::vector<std::pair<uint32_t, juce::Rectangle<float>>>;
ChipLayout layout(const std::vector<graph_editor_types::VisibleCable>& cables,
                  const std::vector<juce::Rectangle<int>>& cards = {});

/** `layout` for what `editor` shows now: its visible cables and, as `cards`, its visible cards (the cable layer paints
 *  behind them, so a chip under a card is not seen). */
ChipLayout layoutFor(GraphEditor& editor);

/** The chip of attenuverter `attenUid` in `chips`, or an empty rectangle when it has none. */
juce::Rectangle<float> rectOf(const ChipLayout& chips, uint32_t attenUid);

/** Draws the chip for `cable` (an attenuverter chain) where `chips` puts it. Draws nothing when the preference is off.
 */
void paint(juce::Graphics& g, GraphEditor& editor, const graph_editor_types::VisibleCable& cable,
           const ChipLayout& chips);

/** The editor's tick: repaints, on `canvas`, the chips whose curve is morphing (ModCurveGlyphMorph.h). */
void repaintMorphing(GraphEditor& editor, juce::Component& canvas);

/** The attenuverter whose chip is under `canvasPos`, or uid 0. Always 0 while the preference is off. */
juce::AudioProcessorGraph::NodeID chipAt(GraphEditor& editor, juce::Point<float> canvasPos);

/** A press at `canvasPos`: opens that cable's curve box and returns true when it landed on a chip. `canvas` is the
 *  component `canvasPos` is relative to. */
bool press(GraphEditor& editor, juce::Component& canvas, juce::Point<float> canvasPos);

/** The "xN" label of a poly bus and the width of its pill. */
struct PolyBadgeLabel {
    juce::String text;
    float width = 0.0f;
};
PolyBadgeLabel polyBadgeFor(const graph_editor_types::VisibleCable& cable);

/** The canvas's own tooltip (what hovering empty canvas says). */
juce::String canvasHintTooltip();

/** The tooltip for what is under `canvasPos`: the poly badge ("Poly bus: N voices travel on this one cable ...") or
 *  a curve chip, else the canvas's own hint. The text explains the thing, never repeats its label. */
juce::String tooltipAt(GraphEditor& editor, juce::Point<float> canvasPos);

/** Where the "xN" voice badge of a poly bus (a pill `width` wide) is drawn: beside the cable's midpoint, or, when a
 * card (`cards`: the visible cards' canvas bounds) covers that spot (the cable layer paints behind cards), slid along
 * the wire to the nearest spot no card covers, so the whole label shows. Canvas coordinates. Falls back to the midpoint
 * when the whole wire is under cards (the paint then draws it over the cards: polyBadgeRectIfClear). */
juce::Rectangle<float> polyBadgeRect(const graph_editor_types::VisibleCable& cable, float width,
                                     const std::vector<juce::Rectangle<int>>& cards);

/** The same spot, or nothing when every spot along the wire is under a card. The caller then draws the pill in the pass
 *  that paints over the cards, at polyBadgeRect's midpoint spot, so it never shows only its "x". */
std::optional<juce::Rectangle<float>> polyBadgeRectIfClear(const graph_editor_types::VisibleCable& cable, float width,
                                                           const std::vector<juce::Rectangle<int>>& cards);

} // namespace synth::ui::cable_curve_chips
