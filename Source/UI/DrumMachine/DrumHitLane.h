#pragma once

#include "DrumFocusStepIn.h"
#include "DrumHitBlocks.h"
#include "DrumLaneSpec.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>
#include <vector>

namespace synth::ui {

/**
 * One lane under the drum machine's grid (Loudness, Chance, Repeat, Nudge or Condition, all this one class driven by a
 * `DrumLaneSpec`): one bar per hit of the selected row, as tall as the hit's value, drawn under the grid's columns
 * (from the centre line for a bipolar lane). Pressing and dragging across it sets each hit it crosses to the pointer's
 * height (a straight ramp between two pointer samples), previewed here and reported once on release. In the Loudness
 * lane a step of several hits shows one bar part per hit; its value is the loudest's, and the others move with it. The
 * lane is one Tab stop: Left and Right move between the row's hits, Up and Down change the value by the spec's key step
 * (Shift: its larger step). docs/timeline/drum-machine.md.
 */
class DrumHitLane
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kBarInsetPx = 4;

    struct Hit {
        int step = 0;
        int value = 0;
        drumgrid::CellHits cell{}; ///< the step's notes; may be left empty (one plain bar)
        bool operator==(const Hit& other) const noexcept { return step == other.step && value == other.value; }
    };

    /** How far a note's block is from its place in the grid right now, and how opaque: its bar moves with it. */
    struct BlockGlide {
        juce::Rectangle<float> offset;
        float alpha = 1.0f;
    };

    /** Where the lane's columns are: the component's x range of a step, and the step under an x (-1 for none). */
    struct Mapping {
        std::function<juce::Range<int>(int step)> stepRange;
        std::function<int(int x)> stepAt;
        int gutterWidth = 0;
        /** Every drag event with the pointer and the press (lane coordinates), and the drag's end: the owner's edge
         *  scroll, which measures its edge intent from the press. */
        std::function<void(juce::Point<int> pointer, juce::Point<int> press)> onDragAt;
        std::function<void()> onDragEnd;
        std::function<BlockGlide(synth::NoteId id)> glideOf;                ///< may be left empty (nothing glides)
        std::function<std::vector<drumblocks::BarCut>(int step)> barCutsAt; ///< bar lines inside a step; may be empty
        std::function<std::vector<float>()> barLineXs;                      ///< may be empty
        /** Px a bar of a step gives up at each end for a bar line; drawing only, clicks keep stepRange. */
        std::function<std::pair<int, int>(int step)> barInsets; ///< may be empty
    };

    explicit DrumHitLane(DrumLaneKind kind);

    const DrumLaneSpec& getSpec() const noexcept { return spec_; }
    DrumLaneKind getKind() const noexcept { return spec_.kind; }
    void setMapping(Mapping mapping) { mapping_ = std::move(mapping); }
    /** The hits of the selected row, sorted by step. `rowName` and `colour` name and tint them. With `glide` (the
     *  refresh follows an undo or redo) a hit that kept its step and changed its value eases its bar to the new one
     *  (160 ms; Reduce Motion lands it and fades it in; Animations Off lands it plain). `sameGrid`: a step is the same
     *  place as before, so hits whose notes came back with new ids are known by it. */
    void setHits(std::vector<Hit> hits, const juce::String& rowName, juce::Colour colour, bool glide = false,
                 bool sameGrid = true);
    const std::vector<Hit>& getHits() const noexcept { return hits_; }
    /** Retints the bars, leaving the hits and their glides alone. */
    void setColour(juce::Colour colour) {
        colour_ = colour;
        repaint();
    }
    juce::Colour colour() const noexcept { return colour_; }
    /** The hit the keyboard is on (an index into getHits()), or -1 when there are none. */
    int getFocusedHit() const noexcept { return focusedHit_; }
    void setFocusedHit(int index);
    /** The value shown for the hit at `index` (the drag preview while one is live). */
    int valueOf(int index) const;
    /** The bar of the hit at `index`, in this component's coordinates (empty when out of range). */
    juce::Rectangle<int> barBounds(int index) const;
    /** The bar as drawn right now: where an undo's glide has it (barBounds() while nothing glides). */
    juce::Rectangle<int> drawnBarBounds(int index) const;
    /** How opaque the bar at `index` is drawn (below 1 only during Reduce Motion's fade). */
    float barAlpha(int index) const;
    bool isGliding() const noexcept { return valueTween_.isAnimating(); }
    /** Tests: glide as if the lane were on screen, and step the glide's clock. */
    void forceGlideForTest(bool force) noexcept { valueTween_.forceAnimateForTest(force); }
    void stepGlideForTest(double ms) { valueTween_.stepForTest(ms); }
    /** Tests: the easing of the focused bar in from the ring. */
    drumcell::FocusStepIn& focusStepInForTest() noexcept { return focusStepIn_; }
    juce::String getAccessibilityValueText() const;
    bool isDragging() const noexcept { return dragging_; }
    /** Drops a drag with nothing written. */
    void cancelDrag() { endGesture(false); }
    /** The value a live drag across the lane gives the hit on `step`; none without a drag. */
    std::optional<int> previewAt(int step) const;
    /** Shows the bar on `step` at `value`, with its number: a drag of the same value elsewhere. Nothing is written. */
    void showLinked(int step, int value);
    void clearLinked();
    /** Fired whenever what previewAt() answers changes: a drag's samples, its release and its Escape. */
    std::function<void()> onPreviewChanged;
    /** The columns moved `movedPx` under the still `pointer`: the hits that passed under it take its height. */
    void followScroll(int movedPx, juce::Point<int> pointer);

    /** Left/Right moved the keyboard to the hit on `step`: the owner scrolls it into view. */
    std::function<void(int step)> onHitFocused;
    /** Fired once per gesture (a whole drag, or one key press) with the hits whose value changed. */
    std::function<void(const std::vector<Hit>& changed)> onCommit;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Rectangle<int> barsArea() const;
    juce::Rectangle<int> barFor(int index, double value) const;
    using ValueKey = KeyedPointTween::Key;
    std::map<ValueKey, int> valuesOf(const Hit& hit) const;
    std::map<ValueKey, ValueKey> renamedKeys(const Hit& hit) const;
    BlockGlide glideOf(synth::NoteId id) const;
    bool hasLiveValue(int index) const;
    int reachable(const Hit& hit, int value) const;
    void paintBlocks(juce::Graphics& g, int index);
    int valueAtY(int y) const;
    void applyPoint(int x, int y);
    void endGesture(bool commit);
    void paintGutter(juce::Graphics& g);
    void paintBar(juce::Graphics& g, int index);

    const DrumLaneSpec& spec_;
    Mapping mapping_;
    std::vector<Hit> hits_;
    std::vector<int> preview_;  ///< the value of each hit while a drag is live (same order as hits_)
    std::vector<char> crossed_; ///< per hit: the pointer has crossed its centre during this drag
    juce::String rowName_;
    juce::Colour colour_{juce::Colours::grey};
    int focusedHit_ = -1;
    bool dragging_ = false;
    std::optional<Hit> linked_; ///< the bar showLinked() holds
    int lastX_ = 0;
    int lastY_ = 0;
    /** The drawn value of each bar (x), keyed by step, or by note where a hit has a bar part of its own: an undo or
     * redo eases it instead of popping. */
    KeyedPointTween valueTween_{*this};
    drumcell::FocusStepIn focusStepIn_{*this}; ///< keyed by step

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumHitLane)
};

} // namespace synth::ui
