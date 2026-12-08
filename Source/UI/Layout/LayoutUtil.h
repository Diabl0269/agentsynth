#pragma once
#include "Modules/ModuleBase.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

namespace synth::LayoutUtil {

// ---- Constants (canvas pixels) ----
inline constexpr int kGridSize = 8;         // snap quantum
inline constexpr int kCollisionGap = 12;    // min clear gap enforced between module bounding boxes
inline constexpr int kSpiralStep = 8;       // spiral ring step (== kGridSize so results stay on-grid)
inline constexpr int kSpiralMaxRings = 256; // hard cap; 256*8 = 2048px search radius before giving up
// ---- Auto-arrange spacing ----
inline constexpr int kLayerGapX = 80;          // horizontal gap between adjacent layer columns
inline constexpr int kIntraLayerGapY = 40;     // vertical gap between stacked modules in the same layer
inline constexpr int kArrangeOriginX = 40;     // left margin where layer 0 starts
inline constexpr int kArrangeOriginY = 40;     // top margin where each layer column starts
inline constexpr int kOutputDockCardGapX = 40; // gap between neighbouring output-dock cards (Master, Rec Tap, Output)
// Horizontal reach of an OPEN macro's hull past its member union, on each side: the hull margin (14) plus the
// fixed port strip (96). Anything that must sit clear of an open hull (a track head's x floor, Master right of a
// channel's Strip) budgets this. MacroGroupControllerGeometry.cpp static_asserts it equals margin + strip width.
inline constexpr int kMacroHullSideOutset = 110;
// How far an input port's widget overhangs the open hull's left border, so its boundary jack sits on the border.
// The hull's left edge must stay this far inside the canvas for the widget to be painted and clickable.
inline constexpr int kMacroPortOverhang = 5;
// Room a card placed by the app keeps from the canvas wall (x = 0): the jack's radius plus the approach of the cable
// that arrives from the left, so the card's input jacks are whole dots with their cable visible. A multiple of
// kGridSize. Hand drags may still reach the wall; every automatic placement (Poly MIDI, new module beside its
// connections, AI add, paste, snippet insert, duplicate, a load sliding an old patch onto the canvas) keeps this much.
inline constexpr int kWallCableRoom = 5 * kGridSize;
// ---- Module width buckets ----
inline constexpr int kNarrowWidth = 40;  // Attenuverter
inline constexpr int kSingleWidth = 280; // standard module
inline constexpr int kDoubleWidth = 560; // Sequencer / PolySequencer / MidiKeyboard (= 2 × kSingleWidth)
// Note: kColumnStride = kSingleWidth + kLayerGapX = 280 + 80 = 360 (no duplicate constant needed)

enum class ModuleWidthBucket { Narrow, Single, Double };

// Maps a ModuleType to its width bucket.
ModuleWidthBucket getModuleWidthBucket(ModuleType t);

// Returns the pixel width for a given bucket or module type.
int moduleWidth(ModuleWidthBucket b);
int moduleWidth(ModuleType t);

using NodeID = juce::AudioProcessorGraph::NodeID;

int snap(int v); // round-to-nearest grid multiple, negative-safe
juce::Point<int> snap(juce::Point<int> p);

struct Box {
    NodeID id;
    juce::Rectangle<int> rect;
};

// True if candidate (inflated test against each other box inflated by gap) intersects any box in
// others except the one whose id == selfId.
bool intersectsAny(const juce::Rectangle<int>& candidate, const std::vector<Box>& others, NodeID selfId,
                   int gap = kCollisionGap);

// Starting at desired (top-left, snap it inside), find nearest snapped top-left whose (w x h) box does
// not intersect any others (inflated by gap). Returns desired-snapped if already clear. Square spiral on
// grid, step=kSpiralStep, up to kSpiralMaxRings rings. Clamp to x,y >= 0 only (the canvas frame grows to fit).
juce::Point<int> findFreeSlot(juce::Point<int> desired, int w, int h, const std::vector<Box>& others, NodeID selfId,
                              int gap = kCollisionGap);
/** How many boxes findFreeSlot and intersectsAny have tested a spot against; message thread only (ScaleHangTests). */
struct FreeSlotSearchCounters {
    long long boxTests = 0;
};
FreeSlotSearchCounters& freeSlotSearchCountersForTest() noexcept;

// Like findFreeSlot, but the search only walks DOWN from `desired` (snapped, clamped to x,y >= 0) in kGridSize
// steps, so the result keeps the desired x: the first clear row under a spot beside a card. Gives up after
// kWalkDownMaxSteps steps and returns the last row tried.
inline constexpr int kWalkDownMaxSteps = 2048;
juce::Point<int> findFreeSlotBelow(juce::Point<int> desired, int w, int h, const std::vector<Box>& others,
                                   int gap = kCollisionGap);

// Where a Poly MIDI card goes just before the card `fed` it feeds, inside the room already there: from `desired` (a
// layer gap left of `fed`) nudged right, row by row down `span` (the box of the members of the macro it joins; empty
// when it joins none, then only `fed`'s own row), to the first spot left of `fed` that clears `blockers`. A `desired`
// at or left of the span's edge starts at that edge, never rounded outside it, and the search never starts left of
// kWallCableRoom. nullopt when no spot is clear. The ONE rule both ways a Poly MIDI card appears use (a new poly track,
// and Poly toggled on), so they cannot place it differently.
std::optional<juce::Point<int>> findPolyMidiSlotBefore(const juce::Rectangle<int>& fed, juce::Point<int> desired,
                                                       juce::Point<int> size, const juce::Rectangle<int>& span,
                                                       const std::vector<Box>& blockers);

// ---- Making room when something grows (docs/layout/layout.md#making-room-when-something-grows) ----
//
// One sibling on the canvas (a loose module, or a whole macro as ONE rigid unit) has grown; every
// unit it now overlaps is pushed clear, and pushed units push what they land on in the same direction.
struct LayoutUnit {
    juce::String key;
    juce::Rectangle<int> rect;
    bool pinned = false; // never moves, and pushed units are redirected around it
    // Grower only, optional: the rect it occupied before it grew. A neighbour wholly on one side of it is pushed away
    // from that side (one below a card that opened goes down), not the way that happens to need the least travel.
    juce::Rectangle<int> before;
    bool hull = false; // an open macro's hull, which spans many cards
    // Grower only, optional: the rect it had before a resize in place (same top-left, its old size). A unit that
    // already sat within the gap of it was crowded before the resize, so the grower leaves it alone: a resize only
    // pushes what its own growth newly covers.
    juce::Rectangle<int> grewFrom;
};

struct UnitMove {
    juce::String key;
    juce::Point<int> delta;
};

// Backstop on cascade rounds. Displacements
// only ever grow, so the cascade settles well before this.
inline constexpr int kDisplacementMaxRounds = 64;

// Pure and deterministic. The grower never moves. Returns only units whose delta is non-zero; a unit blocked on
// every side (canvas wall, pinned neighbours) is left where it is. Deltas are multiples of kGridSize.
std::vector<UnitMove> resolveDisplacement(const juce::String& growerKey, const std::vector<LayoutUnit>& units,
                                          int gap = kCollisionGap);

// The output dock (Master, Rec Tap, Audio Output -- always the rightmost cards). Pure: `content` is every layout
// unit that is NOT a dock card, `dockSizes` the dock cards' (w,h) in chain order, `dockTopY` the shared top y.
// Returns one snapped top-left per dock card, in the same order: left edge = snapUp(rightmost content edge) +
// kLayerGapX (kArrangeOriginX when there is no content), cards kOutputDockCardGapX apart, all on snap(dockTopY).
std::vector<juce::Point<int>> computeOutputDock(const std::vector<LayoutUnit>& content,
                                                const std::vector<juce::Point<int>>& dockSizes, int dockTopY);

} // namespace synth::LayoutUtil
