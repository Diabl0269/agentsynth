#pragma once

#include "DrumLaneSpec.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/**
 * One lane under the drum machine's grid (Loudness, Chance, Repeat, Nudge or Condition, all this one class driven by a
 * `DrumLaneSpec`): one bar per hit of the selected row, as tall as the hit's value, drawn under the grid's columns
 * (from the centre line for a bipolar lane). Pressing and dragging across it sets each hit it crosses to the pointer's
 * height (a straight ramp between two pointer samples), previewed here and reported once on release. The lane is one
 * Tab stop: Left and Right move between the row's hits, Up and Down change the value by the spec's key step (Shift: its
 * larger step). docs/timeline/drum-machine.md.
 */
class DrumHitLane
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kBarInsetPx = 4;

    struct Hit {
        int step = 0;
        int value = 0;
        bool operator==(const Hit& other) const noexcept { return step == other.step && value == other.value; }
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
    };

    explicit DrumHitLane(DrumLaneKind kind);

    const DrumLaneSpec& getSpec() const noexcept { return spec_; }
    DrumLaneKind getKind() const noexcept { return spec_.kind; }
    void setMapping(Mapping mapping) { mapping_ = std::move(mapping); }
    /** The hits of the selected row, sorted by step. `rowName` and `colour` name and tint them (an invalid colour
     *  paints in the theme's accent). With `glide` (the refresh follows an undo, a redo or an accent toggle) a hit that
     *  kept its step and changed its value eases its bar to the new one. Another row always glides: bars that kept
     *  their step ease to the new values, new ones grow from the baseline, ones that went shrink away, and the colour
     *  cross-fades (160 ms; Reduce Motion lands the bars and fades them in; Animations Off lands it plain). */
    void setHits(std::vector<Hit> hits, const juce::String& rowName, juce::Colour colour, bool glide = false);
    const std::vector<Hit>& getHits() const noexcept { return hits_; }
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
    /** The colour the bars are drawn in right now: the row's colour (the theme's accent when it has none), mid-way
     *  between the old and the new row's while a row switch glides. */
    juce::Colour drawnBarColour() const;
    bool isGliding() const noexcept { return valueTween_.isAnimating(); }
    /** Tests: glide as if the lane were on screen, and step the glide's clock. */
    void forceGlideForTest(bool force) noexcept { valueTween_.forceAnimateForTest(force); }
    void stepGlideForTest(double ms) { valueTween_.stepForTest(ms); }
    juce::String getAccessibilityValueText() const;
    bool isDragging() const noexcept { return dragging_; }
    /** The columns moved `movedPx` under the still `pointer`: the hits that passed under it take its height. */
    void followScroll(int movedPx, juce::Point<int> pointer);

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
    juce::Rectangle<int> barForStep(int step, double value) const;
    int valueAtY(int y) const;
    void applyPoint(int x, int y);
    void endGesture(bool commit);
    void paintGutter(juce::Graphics& g);
    void paintBar(juce::Graphics& g, int index);
    void paintLeavingBars(juce::Graphics& g);
    int baselineValue() const;
    juce::Colour resolved(juce::Colour rowColour) const;

    const DrumLaneSpec& spec_;
    Mapping mapping_;
    std::vector<Hit> hits_;
    std::vector<int> preview_;  ///< the value of each hit while a drag is live (same order as hits_)
    std::vector<char> crossed_; ///< per hit: the pointer has crossed its centre during this drag
    juce::String rowName_;
    juce::Colour colour_;      ///< the row's colour; transparent (the default) means the theme's accent
    juce::Colour prevColour_;  ///< the colour before the last row switch, which the glide fades from
    std::vector<Hit> leaving_; ///< bars of the row left behind that shrink away while the switch glides
    int focusedHit_ = -1;
    bool dragging_ = false;
    int lastX_ = 0;
    int lastY_ = 0;
    /** The drawn value of each hit (x), keyed by step: an undo or redo eases a bar instead of popping it. */
    KeyedPointTween valueTween_{*this};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumHitLane)
};

} // namespace synth::ui
