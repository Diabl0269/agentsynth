#pragma once

// CurveDrawGesture.h -- the pen on a shape curve: press, drag and release draw a stretch of the curve the way the
// timeline's lane Draw tool does. Sine, Triangle, Saw and Square fill the dragged span with whole cycles (one per grid
// cell while the grid is on; on a Notes, Harmonics or Octaves grid one peak on each line instead, so the peaks sit on
// the chosen notes or harmonics) between the press's and the drag's levels (the default band's height, centred on the
// press, while the drag stays level), Line ramps from press to release, and Free follows the mouse and on release
// becomes a few points with bends. Only the points inside the dragged span change; the rest of the curve stays.
//
// How many cycles (grid Off; a grid's cell sets them otherwise): a plain drag adds cycles sideways at the REMEMBERED
// cycle width and sets the height up and down. Holding Option freezes the box and turns up/down into the count (up =
// more, down = fewer, in the same width); `[` and `]` step it by key, in a drag or between strokes. The width the count
// leaves is remembered for the next stroke (and across windows, through onCycleWidthChanged). A change of count eases
// the drawn preview wave into the new one (DrawCountGlide); the committed curve and the chip are never delayed.
//
// The count rides beside the pointer while the stroke is held (PointerChip); the other chip messages (a refusal, a
// grid setting the count) stay at the top of the plot.
//
// The drag's preview reads `result()`, which runs drawOnCurve over the curve as it stood at the press; the release
// writes commitOnCurve of the same stroke, which differs for Free only (the fit is too slow for a mouse move). A
// release writes ONE gesture bracket (one undo step); Escape cancels and writes nothing. Owned by value by its
// CurveEditorComponent, which hands its mouse presses here while a pen is chosen. Message thread only.
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace synth::ui {

enum class DrawShape; // DrawShape.h; an enum class is complete as declared, and this header must stay cheap to reach
class CurveEditorComponent;
class CycleCountStepper;
class DrawCountGlide;
class PointerChip;
struct ShapeDrawStroke;
struct ShapeDrawResult; // ShapeDrawStroke.h; kept out of here so this header stays cheap to reach

class CurveDrawGesture {
public:
    /** The default band and cycle count a periodic shape draws with (ShapeDrawRange's numbers). */
    struct Band {
        float lo = 0.5f;
        float hi = 0.9f;
        int cycles = 3;
    };

    explicit CurveDrawGesture(CurveEditorComponent& editor);
    ~CurveDrawGesture();

    /** The chosen pen; none means the editor edits points as usual. Choosing one drops a drag in flight. */
    void setPen(std::optional<DrawShape> pen);
    std::optional<DrawShape> getPen() const noexcept { return pen_; }
    void setBand(Band band) noexcept { band_ = band; }
    const Band& getBand() const noexcept { return band_; }

    /** The remembered width of one cycle in the curve's x (0..1); unset, the default band's count across the full
     *  width. Set by the count gesture and the step keys, restored by the window from its saved preference. */
    void setCycleWidth(std::optional<double> width) noexcept { cycleWidth_ = width; }
    std::optional<double> getCycleWidth() const noexcept { return cycleWidth_; }
    /** Default true: while a grid snaps, one cycle per cell. False: the grid only snaps the ends, and the count stays
     *  the user's. */
    void setGridSetsCycles(bool sets) noexcept { gridSetsCycles_ = sets; }
    /** Tells the host the remembered width changed, so it can save it. */
    std::function<void(double width)> onCycleWidthChanged;
    /** A short sentence for the host's status line (the count after a key step, why a key did nothing). */
    std::function<void(const juce::String& note)> onNote;
    /** `[` (delta -1) and `]` (+1): one more or fewer whole cycle in the span being dragged, else across the full
     * width. True when the key was taken (it is taken, saying why, even when a grid sets the count instead). */
    bool stepCount(int delta);

    /** Each returns true when it took the event. A press is taken whenever a pen is chosen. */
    bool press(const juce::MouseEvent& e);
    bool drag(const juce::MouseEvent& e);
    bool release(const juce::MouseEvent& e);
    /** Drops the drag in flight, changing nothing. */
    void cancel();
    bool isActive() const noexcept { return active_; }
    /** The editor's view moved under a stroke: `moved` turns an old pixel x into the new one. */
    void viewChanged(const std::function<float(float)>& moved);

    /** The preview: what the drag so far makes of the curve (a release writes the same, Free with fewer points). */
    ShapeDrawResult result() const;
    /** The live chip ("2 cycles", "8 peaks, one per note"), the refusal while one stands, else empty. */
    juce::String chipText() const;
    /** The part of chipText() that rides beside the pointer: a cycle or peak count, empty for any other message. */
    juce::String pointerChipText() const;
    PointerChip& getPointerChipForTest() noexcept { return *pointerChip_; }

    void paint(juce::Graphics& g) const;
    /** The preview wave as it is painted now, in the editor's pixels: the resting wave, or the blend between the old
     *  and new cycle counts while a change glides. Empty when nothing is previewed. */
    std::vector<juce::Point<float>> drawnPreviewLine() const;
    DrawCountGlide& getCountGlideForTest() noexcept { return *glide_; }

    /** Pixels of Option+vertical drag per cycle added or removed, and the most cycles ever asked for (the pen and the
     *  span lower it to what fits under the curve's point cap: maxDrawableCycles). */
    static constexpr float kCountStepPx = 12.0f;
    static constexpr int kMaxCycles = 256;
    /** Below this many pixels between the press's and the drag's levels a periodic shape keeps the default height. */
    static constexpr float kMinBoxHeightPx = 3.0f;

private:
    std::pair<float, float> boxLevels(const juce::Point<double>& a, const juce::Point<double>& b) const;
    juce::Point<double> drawnAt(const juce::MouseEvent& e) const;
    ShapeDrawStroke stroke(const juce::Point<double>& a, const juce::Point<double>& b) const;
    double effectiveCycleWidth() const;
    bool countApplies() const;
    int maxCycles(double span) const;
    void setCycles(double span, int cycles, bool alreadyOver = false);
    void dragCount(const juce::MouseEvent& e);
    juce::Rectangle<float> boxRect(const ShapeDrawStroke& s) const;
    void updatePointerChip();

    CurveEditorComponent& editor_;
    std::optional<DrawShape> pen_;
    Band band_;
    std::optional<double> cycleWidth_;
    bool gridSetsCycles_ = true;
    bool active_ = false;
    std::unique_ptr<CycleCountStepper>
        stepper_;                           ///< Option is down while it is held: the box is frozen and up/down counts.
    std::unique_ptr<DrawCountGlide> glide_; ///< The preview easing between cycle counts (paint only).
    bool gridHint_ = false;                 ///< Option went down while a grid sets the count: the chip says so.
    bool atLimit_ = false; ///< The last count asked for was more than fits: the chip says the most that fit.
    struct State;          ///< The curve at the press and the Free samples (needs LfoCustomWave, so lives in the .cpp).
    std::unique_ptr<State> s_;
    juce::Point<double> a_, b_;
    std::unique_ptr<PointerChip> pointerChip_;
    juce::Point<float> pointer_; ///< The last mouse event's position, in the editor.
};

} // namespace synth::ui
