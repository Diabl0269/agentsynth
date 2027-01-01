#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

// Body-layout metrics and the run layouts a card body is built from: a stack of combos, rows of
// toggles, a knob grid and a full-width view. Each run takes its widgets (a null entry takes its space
// unpainted: a plan never built, or an empty swap cell) and a y cursor and returns the y below it; it positions widgets
// only when `apply` is true, so one function both measures and places (docs/layout/module-card.md#body-layout).
namespace synth::cardbody {

// Column widths can re-round by a pixel on a re-layout; a swap treats such a nudge as not moved, or it would blink.
inline constexpr int kRoundingPx = 2;
inline bool movedCell(juce::Rectangle<int> from, juce::Rectangle<int> to) {
    return std::abs(from.getX() - to.getX()) > kRoundingPx || std::abs(from.getY() - to.getY()) > kRoundingPx ||
           std::abs(from.getRight() - to.getRight()) > kRoundingPx ||
           std::abs(from.getBottom() - to.getBottom()) > kRoundingPx;
}

// Three knobs per row: the body sits below every jack, so it can use nearly the full card width.
inline constexpr int kKnobColumns = 3;
inline constexpr int kContentMargin = 12;       // left/right gutter for body content
inline constexpr int kNarrowContentWidth = 200; // combos/toggles/load row stay this narrow, centred
// A caption's box is as tall as its text: the font's ascent plus descent, so the tail of a g or y is never cut by the
// label's bottom edge. Every layout run takes the box (and the slot built on it) from here, so one knob cannot be
// shorter than another. CaptionHeightFitTests checks the box against the font a caption really draws in.
inline constexpr int kCaptionBoxHeight = 16;
inline constexpr int kCaptionGap = 6; // between a caption's box and the widget it names (one spacing unit)
inline constexpr int kLabelHeight =
    kCaptionBoxHeight + kCaptionGap; // a caption's slot: its box, the gap, then the widget
// A caption's text stays this far inside its slot's left and right edges, so Edit Layout's outline around the cell
// keeps kCaptionClear of room beside the text; a longer caption squeezes or elides.
inline constexpr int kCaptionSideInset = 8;
// A caption whose words repeat its group's title (the group's one control, titled the same) is emptied and takes no
// slot: the word shows once, in the title. The label carries this property.
inline constexpr const char* kCaptionMergedProperty = "captionMergedIntoTitle";
inline constexpr int kRowHeight = 24;          // combo box / toggle / button
inline constexpr int kKnobHeight = 58;         // rotary + its text box
inline constexpr int kKnobLargeHeight = 80;    // a 60 px dial + its text box
inline constexpr int kFaderVHeight = 96;       // a vertical fader's travel + its text box
inline constexpr int kFaderVLongHeight = 144;  // a long vertical fader: half again the travel
inline constexpr int kButtonHeight = 28;       // a Macros knob shown as a button (CardButton::kHeight)
inline constexpr int kButtonWidth = 56;        // its widest face; a narrower cell narrows it
inline constexpr int kXYPadWidth = 104;        // an XY pad: its square plot (CardXYPad::kSize)
inline constexpr int kXYPadHeight = 120;       // the pad and the readout under it (CardXYPad::kHeight)
inline constexpr int kXYPadStripsHeight = 156; // a Macros pad: an axis strip either side (CardXYPad::kStripsHeight)
inline constexpr int kFaderHHeight = 28;       // a horizontal fader, cap, modulation bar and text box
inline constexpr int kWaveformHeight = 72;
inline constexpr int kFilterPictureHeight = 120;     // the Filter's response picture, shown (without the strip)
inline constexpr int kFilterPictureStripHeight = 28; // the row of icon toggles above the picture, always there
inline constexpr int kPanelGap = 6;                  // between the controls and a response or scope panel under them
// The one gap between a button row and the map or curve under it, between neighbouring map/curve blocks, and between
// a control row and the captioned row under it: wide enough that Edit Layout's outlines, which keep clear room round
// every caption, do not touch the row above.
inline constexpr int kBlockGap = 16;
// Between two stacked toggles: the pills' ink is shorter than their row, and Edit Layout's outlines keep clear room
// round every control's ink, so the next row starts far enough down for the two outlines not to touch.
inline constexpr int kToggleRunGap = 12;
// The one gap between the body above (the controls, footer rows and panels) and the More button under it, on every
// card in every mode, so the button never touches the fader value boxes or pills above it.
inline constexpr int kMoreRowGap = kBlockGap;
inline constexpr int kSectionHeaderHeight = 18; // a titled section's header row
inline constexpr int kSectionTrailGap = 8; // the room a titled group keeps under its last row, before the next title
inline constexpr int kTabStripGap = 8;     // above a tab strip, and between it and its tab's controls
inline constexpr int kBottomPadding = 12;
// The gap a block keeps under the body controls: kPanelGap unless a toggle row or another block sits above it.
inline constexpr int gapUnderBodyControls(bool somethingAbove) { return somethingAbove ? 0 : kPanelGap; }
// A port label box spans its jack centre +/- 10; clear it by a bit more before placing any content.
inline constexpr int kPortLabelClearance = 16;
inline constexpr int kFooterRowHeight = 28;  // one footer row: a horizontal fader's height
inline constexpr int kFooterGap = 16;        // between footer items and a mode row's neighbours
inline constexpr int kFooterRowGap = 16;     // between wrapped footer rows, and the body and the first row
inline constexpr int kFooterMinStretch = 72; // the narrowest a footer fader or combo gets

// Show Response's words; Show Spectrum's and Show Envelope Graph's are in UI/Layout/ActionTexts.h.
inline constexpr const char* kShowResponseText = "Show Response";

// The tooltip every Out lane output control carries (Level, Output, Makeup, Gain, Ceiling): one sentence, so the four
// names read as the one job they are (docs: module-card-layout.md#lane-presentation).
inline constexpr const char* kOutputControlTip =
    "Output, Gain, Makeup and Level do the same job here: the module's final "
    "volume.";
inline bool isOutputControlId(const juce::String& paramId) {
    return paramId == "outputLevel" || paramId == "level" || paramId == "makeupGain" || paramId == "ceiling" ||
           paramId == "gain" || paramId == "outputGain";
}

// The Macros card's output jacks sit in the right-edge gutter, labels to their left; its body keeps clear of it.
inline constexpr int kMacroJackGutter = 68;

/** Where body content may go on a card of `width`. */
struct BodyGeometry {
    int width = 0;
    int rightGutter = 0; ///< Kept clear of body content; a card is "double width" only without it.
    int contentX = 0;
    int contentW = 0;
    int narrowX = 0; ///< The centred band combos use.
    int narrowW = 0;
    int modeSelectorLead = 0; ///< Room kept left of the mode row's selector for a card's own button.
    /** Card pixels a freely placed lane control must stay inside; empty when only measuring. */
    juce::Rectangle<int> freeArea;

    /** `rightGutter` keeps the card's right edge clear of the jack labels (the Macros card, whose body sits beside
     *  its jacks); 0 for a card whose body sits below them. */
    static BodyGeometry forCardWidth(int width, int rightGutter = 0);
    bool isDoubleWidth() const;
};

/** A widget and the caption above it; either may be null (measure only). */
using CaptionedWidget = std::pair<juce::Component*, juce::Component*>;

/** The width of one knob/fader grid cell: the content width over `columns` (doubled on a double-width card). */
int gridCellWidth(int columns, const BodyGeometry& g);
/** Combos with their labels: one per row, or two per row on a double-width card. */
int layoutChoiceRun(const std::vector<CaptionedWidget>& combos, int y, const BodyGeometry& g, bool apply);
/** Toggles, one full-width row each. */
int layoutToggleRun(const std::vector<juce::Component*>& toggles, int y, const BodyGeometry& g, bool apply);
/** Knobs with their labels, `columns` per row (doubled on a double-width card). */
int layoutKnobRun(const std::vector<CaptionedWidget>& knobs, int columns, int y, const BodyGeometry& g, bool apply);
/** layoutKnobRun with any cell height; a `widgetWidth` above 0 centres a narrower widget in its cell. */
int layoutGridRun(const std::vector<CaptionedWidget>& cells, int columns, int cellHeight, int widgetWidth, int y,
                  const BodyGeometry& g, bool apply);
/** One cell of a mixed grid run: the widget and its caption, the cell's own height under the caption, and the widest
 *  its widget draws (0 = the whole cell). */
struct GridCell {
    CaptionedWidget widgets;
    int cellHeight = 0;
    int widgetWidth = 0;
    int below = 0; ///< room kept under the widget (a length knob's S | T | D picker); the widget is not made taller
};
/** Cells of different grid kinds (knobs, large knobs, faders) in one `columns` grid: row r holds cells
 *  r * columns ..., each placed as layoutGridRun places a cell of its own height and width, and a row is as tall as
 *  its tallest cell. A run of one kind lays out exactly as layoutGridRun does. */
int layoutMixedGridRun(const std::vector<GridCell>& cells, int columns, int y, const BodyGeometry& g, bool apply);
/** One captioned widget per row, `rowHeight` tall, across the content width or (`wide` false) the
 *  narrow band. */
int layoutCaptionedRows(const std::vector<CaptionedWidget>& rows, int rowHeight, bool wide, int y,
                        const BodyGeometry& g, bool apply);
/** One full-width view `height` tall. */
int layoutViewRow(juce::Component* view, int height, int y, const BodyGeometry& g, bool apply);

} // namespace synth::cardbody
