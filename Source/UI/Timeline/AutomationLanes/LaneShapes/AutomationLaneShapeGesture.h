#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/LaneRangeSelection.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TimelineViewState.h"
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class AutomationLaneEditor;
class DrawCountGlide;
class PointerChip;
class CycleCountStepper; // CycleCountStepper.h; held by pointer so this header stays cheap to reach

// The shape half of one automation lane editor: the Draw tool's box stamp (Sine/Triangle/Saw/Square),
// the Range tool's lane-range drag, and the verbs that act on a lane range (stamp a shape, delete the
// points). Owned by value by its AutomationLaneEditor, which forwards its mouse/key/paint calls here
// first. How many cycles a box stamps: one per snap step while Snap is on (the grid sets them), else the remembered
// cycle width in beats (a beat until set). With Snap off, holding Option during a Draw drag freezes the box and turns
// up/down into the count in the same width (CycleCountStepper, shared with the shape windows' curve pen), and `[` and
// `]` step it by key, in a drag or between strokes; the preview wave eases into the new count (DrawCountGlide). The
// count is held to what fits under the lane's point cap, so the count asked is the count drawn. Every edit is ONE
// TimelineDoc::editBreakpoints call in ONE undo step. The count rides beside the pointer while a box is held
// (PointerChip); the grid message and the status and note lines stay on the lane. Noise takes its seed once per
// stroke, so the preview and the commit draw the same values and `[` `]` keep the values of the steps they keep.
// Message thread only.
class AutomationLaneShapeGesture : private juce::Timer {
public:
    AutomationLaneShapeGesture(AutomationLaneEditor& editor, TimelineViewState& viewState);
    ~AutomationLaneShapeGesture() override;

    /** A change of shape drops the chip beside the pointer; the next drag step brings back what then applies. */
    void setDrawShape(DrawShape shape) noexcept;
    DrawShape getDrawShape() const noexcept { return shape_; }
    /** How far a Noise step eases into its value, 0 (hard steps) to 1. */
    void setNoiseSmooth(double smooth) noexcept;
    double getNoiseSmooth() const noexcept { return noiseSmooth_; }
    /** One cycle of what the Formula shape stamps. */
    void setFormulaWave(const synth::LfoCustomWave& wave) { formulaWave_ = wave; }
    const synth::LfoCustomWave& getFormulaWave() const noexcept { return formulaWave_; }
    /** The seed the Noise stroke in hand (or the last one) draws with; a new one for every stroke. */
    std::uint64_t getNoiseSeedForTest() const noexcept { return noiseSeed_; }
    void setNoiseSeedSourceForTest(std::function<std::uint64_t()> source) { noiseSeedSource_ = std::move(source); }
    /** The shared lane range; non-owning, may be null (no lane ranges then). */
    void setLaneRange(LaneRangeSelection* range) noexcept { laneRange_ = range; }
    const LaneRangeSelection* getLaneRange() const noexcept { return laneRange_; }

    // ---- Editor hooks: each returns true when it took the event ----
    /** `followedTool` is the timeline edit tool the editor follows, nullopt when a tool was set directly. */
    bool mouseDown(const juce::MouseEvent& e, std::optional<EditTool> followedTool);
    bool mouseDrag(const juce::MouseEvent& e);
    bool mouseUp(const juce::MouseEvent& e);
    /** `followedTool` as for mouseDown: `[` and `]` step the cycle count only while the Draw tool is followed and the
     *  shape is periodic, and never while a text field has the keyboard. */
    bool keyPressed(const juce::KeyPress& key, std::optional<EditTool> followedTool = std::nullopt);
    void paintUnderCurve(juce::Graphics& g);
    void paintOverCurve(juce::Graphics& g);
    /** Drops any gesture in flight, changing nothing. */
    void cancel();
    bool isActive() const noexcept { return mode_ != Mode::None; }

    // ---- Lane-range verbs (no-ops unless the range sits on this editor's lane) ----
    /** True while the shared range is active and was begun on this editor. */
    bool rangeIsOnThisLane() const;
    /** Stamps `shape` over the range at the lane's full height; Line ramps between the curve's values at the edges. */
    bool stampOverRange(DrawShape shape);
    /** Removes every point inside the range. */
    bool deleteRangePoints();

    /** The box drag's live chip ("4 cycles · 1 bar"), empty when no box is being drawn. */
    juce::String getChipText() const;
    /** The part of getChipText() that rides beside the pointer: the count, empty for any other message. */
    juce::String pointerChipText() const;
    PointerChip& getPointerChipForTest() noexcept { return *pointerChip_; }
    /** The box's preview wave as it is painted now, one point per pixel column: the resting wave, or the blend between
     *  the old and new cycle counts while a change glides. Empty when no box is being drawn. */
    std::vector<juce::Point<float>> drawnPreviewLine() const;
    DrawCountGlide& getCountGlideForTest() noexcept { return *glide_; }
    /** The last refusal shown on the lane ("Too many points..."), empty once it has faded. */
    juce::String getStatusText() const { return statusText_; }
    /** The last hint shown on the lane ("3 cycles per bar", why a count key did nothing), empty once it has faded. */
    juce::String getNoteText() const { return noteText_; }
    /** The remembered width of one cycle in beats; unset, a beat. Held for this lane editor's life, not saved. */
    std::optional<double> getCycleWidthBeats() const noexcept { return cycleWidthBeats_; }
    void setCycleWidthBeats(std::optional<double> beats) noexcept { cycleWidthBeats_ = beats; }

private:
    enum class Mode { None, Box, Range };

    void timerCallback() override;
    double snappedBeatAt(int x) const;
    double clampValue(double value) const;
    bool countApplies() const;
    double cycleBeatsFor(double startBeat, double endBeat) const;
    long long pointsKeptOutside(double startBeat, double endBeat) const;
    long long pointCount(DrawShape shape, double startBeat, double endBeat, double cycleBeats) const;
    std::vector<synth::AutomationLane::Breakpoint> stampPoints(DrawShape shape, double startBeat, double endBeat,
                                                               double cycleBeats, double lo, double hi) const;
    int maxCycles(double startBeat, double endBeat) const;
    bool cycleCountClamped(double startBeat, double endBeat) const;
    void setCycles(double span, int cycles, bool over);
    void dragCount(const juce::MouseEvent& e);
    void updatePointerChip();
    bool stepCount(int delta);
    void showNote(const juce::String& message);
    void newNoiseSeed();
    juce::String countText(double count) const;
    double beatsPerBar() const;
    bool commitReplace(double startBeat, double endBeat, std::vector<synth::AutomationLane::Breakpoint> points);
    bool commitStamp(DrawShape shape, double startBeat, double endBeat, double lo, double hi);
    bool refuse(const juce::String& message);
    juce::Rectangle<float> boxRect() const;
    std::vector<juce::Point<float>> restingPreviewLine() const;
    void paintBoxPreview(juce::Graphics& g, juce::Colour accent);
    void paintChip(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> anchor, juce::Colour colour);

    AutomationLaneEditor& editor_;
    TimelineViewState& viewState_;
    LaneRangeSelection* laneRange_ = nullptr;
    DrawShape shape_ = DrawShape::Free;
    double noiseSmooth_ = 0.0;
    synth::LfoCustomWave formulaWave_;
    std::uint64_t noiseSeed_ = 0;
    std::function<std::uint64_t()> noiseSeedSource_;
    Mode mode_ = Mode::None;

    double boxStartBeat_ = 0.0;
    double boxEndBeat_ = 0.0;
    double boxStartValue_ = 0.0;
    double boxEndValue_ = 0.0;
    juce::String statusText_;
    juce::String noteText_;
    std::optional<double> cycleWidthBeats_;
    std::unique_ptr<CycleCountStepper> stepper_;
    std::unique_ptr<DrawCountGlide> glide_; ///< The preview wave easing between cycle counts (paint only).
    bool gridHint_ = false;                 ///< Option went down while Snap sets the count: the chip says so.
    bool atLimit_ = false; ///< The last count asked for was more than fits: the chip says the most that fit.
    std::unique_ptr<PointerChip> pointerChip_;
    juce::Point<float> pointer_; ///< The last mouse event's position, in the editor.
};

} // namespace synth::ui
