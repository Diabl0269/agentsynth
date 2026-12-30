#pragma once

#include "Modules/Sequencer/SequencerModuleBase.h"
#include "StepGridChordPicker.h"
#include "StepGridChords.h"
#include "StepGridLayout.h"
#include "StepGridModel.h"
#include "StepGridPageStrip.h"
#include "StepGridRandomizePanel.h"
#include "StepGridTools.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/CardBody/CardBodyViews.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/LaneChips/LaneChipRow.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui {

class PopoverSlot;
class StepGridPolyHint;

/** What the card gives the step grid after it is built: the undo record, and the card's height hooks. */
struct StepGridHooks {
    /** One finished edit (a drag, a key, a click): the module's extra state before and after. */
    std::function<void(const juce::var& before, const juce::var& after)> recordEdit;
    /** Like recordEdit, plus one parameter of the module (normalised values) changed with it: both are ONE undo step.
     */
    std::function<void(const juce::var& before, const juce::var& after, const juce::String& paramId, float oldValue,
                       float newValue)>
        recordEditWithParameter;
    /** The view's height changed (every frame of a lane folding in or out): the card measures itself again. */
    std::function<void()> layoutChanged;
    /** The neighbours make room: once when a lane starts to open, once when a lane has closed. */
    std::function<void()> makeRoom;
    /** The hint's link was pressed: turn Poly on for the module the card named, as one undo step. */
    std::function<void()> turnPolyOn;
    /** The Put in the song button: a press (with the button), and what a drag of it carries. */
    std::function<void(juce::Component&)> putInSong;
    std::function<juce::var()> songDragPayload;
    /** Where "Hear notes while editing" is kept; null keeps it on for the session. */
    juce::ApplicationProperties* settings = nullptr;
};

/**
 * The sequencer card's step grid: a page strip, the Pitch lane as a mini piano roll, a row of step pads, the lane
 * chips and the other lanes stacked under them, editing the module's pattern (extra state) directly. 16 columns
 * show the viewed page; steps past Steps are dimmed, never removed. One Tab stop for the grid; the page strip and
 * the chip row are their own. Lanes shown are saved with the node (CardViewState::stepGridLanes). Edits are one undo
 * step per gesture through StepGridHooks. docs/modules/sequencer-design.md#card, docs/layout/lane-chips.md.
 */
class StepGridComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public synth::CardAnimatedHeightView
    , public synth::testmode::StateSource {
public:
    explicit StepGridComponent(SequencerModuleBase& module);
    ~StepGridComponent() override;

    /** The height at the lanes the module remembers, for a static measure; needs no component. */
    static int preferredHeightFor(SequencerModuleBase& module);

    void setHooks(StepGridHooks hooks) {
        hooks_ = std::move(hooks);
        tools_.setHearNotesSettings(hooks_.settings);
        StepGridTools::setDragPayload(tools_.getButton(StepGridTools::Tool::PutInSong), hooks_.songDragPayload);
    }
    bool hasHooks() const noexcept { return static_cast<bool>(hooks_.recordEdit); }

    /** The 15 Hz tick from the card: playhead, pattern generation and the parameters the grid draws. */
    void poll();
    /** The song key a following module plays in (nullopt = No key); read on the next poll. */
    void setSongKey(const std::optional<MusicalScale>& key) { songKey_ = key; }

    // ---- Lanes ---------------------------------------------------------------------------------------
    std::uint16_t getLanes() const noexcept { return lanes_; }
    /** Shows exactly `mask` (lanes the module cannot show are dropped), remembers it on the module and folds lanes
     *  in or out with motion. */
    void setLanes(std::uint16_t mask);
    LaneChipRow& getChipRow() noexcept { return chips_; }
    int currentLayoutHeight() const override;

    // ---- Pattern tools -------------------------------------------------------------------------------
    StepGridTools& getTools() noexcept { return tools_; }
    /** Runs `tool` as a click on its button does: one undo step, the bars glide. Randomize opens its popover. */
    void applyTool(StepGridTools::Tool tool);
    /** Randomizes once with `settings` (a Roll): one undo step, the bars glide. */
    void roll(const sequencer_ops::RandomizeSettings& settings);
    /** What the Randomize popover starts from and was last left at; kept for the session, never saved. */
    const sequencer_ops::RandomizeSettings& getRandomizeSettings() const noexcept { return randomize_; }

    // ---- Chords (Poly Sequencer) ---------------------------------------------------------------------
    /** Opens the chord picker for `step`, growing out of its label. A no-op on the mono Sequencer. */
    void openChordPicker(int step);
    /** Sets `step`'s chord: one undo step, the label cross-fades. */
    void pickChord(int step, SequencerChord chord);
    /** Plays `chord` as the step would play it through the module output (nullopt ends it); the picker calls this. */
    void auditionChord(int step, std::optional<SequencerChord> chord);
    /** The label's hit rectangle for `step` in this component's coordinates; empty when no label is drawn. */
    juce::Rectangle<int> chordLabelBounds(int step) const;
    /** The outer edge of `step`'s label pill as drawn (the hit rectangle lies inside it); empty when none is drawn. */
    juce::Rectangle<float> chordPillBounds(int step) const;
    /** The clear width between a chord label and each of its column's edges, for the current theme. */
    float chordLabelPad() const;
    /** The width a label's name is fitted to: the narrowest pill less its outline on each side, the same on every step.
     */
    float chordTextRoom(int step) const;
    /** The step whose chord label the pointer is over (-1 none), and how far its hover outline has eased in (0..1). */
    int hoveredChordStepForTest() const noexcept { return hoverChordStep_; }
    float chordHoverAmountForTest() const noexcept { return chordHover_.value(); }

    // ---- Poly hint (Poly Sequencer) ------------------------------------------------------------------
    /** The module the card's Midi output feeds that plays one note at a time ("Oscillator"); empty when none. Shows or
     *  hides the hint line and sets the chord picker's footer. */
    void setMonoDestination(const juce::String& moduleName);
    const juce::String& getMonoDestination() const noexcept { return monoDestination_; }
    StepGridPolyHint& getPolyHint() noexcept { return *polyHint_; }

    // ---- Pages ---------------------------------------------------------------------------------------
    StepGridPageStrip& getPageStrip() noexcept { return pages_; }
    int getViewedPage() const noexcept { return page_; }
    /** Views `page` (clamped); the columns slide 160 ms unless motion is off or the view is not showing. */
    void setViewedPage(int page);
    bool isFollowing() const noexcept { return follow_; }
    void setFollowing(bool follow);

    // ---- Focus and geometry (keyboard, tests) --------------------------------------------------------
    int getFocusedStep() const noexcept { return focusStep_; }
    SequencerLane getFocusedLane() const noexcept { return focusLane_; }
    /** The cell of `step` in `lane`, in this component's coordinates; empty when the lane is folded. */
    juce::Rectangle<int> cellBounds(SequencerLane lane, int step) const;
    juce::Rectangle<int> padBounds(int step) const;
    /** The outline of the note `step` was written at when a scale moved its bar elsewhere; empty when none is drawn. */
    juce::Rectangle<float> writtenOutlineBounds(int step) const;
    /** The words a screen reader hears for the focused cell: "Step 5 of 16, F2, on, chance 100 percent". */
    juce::String describeFocus() const;
    /** The note a Pitch lane bar sits at: the pitch the step plays. */
    int playedPitchOf(int step) const;
    /** Test seams: land every running motion at once. */
    void finishMotionForTest();
    bool isMotionRunning() const;
    /** Test seam: advances the glide and the Steps dim `ms` after their first frame (off-screen grids get no VBlank).
     */
    void stepMotionForTest(double ms);
    static constexpr float kDimWashAlpha = 0.6f; ///< how far the Pitch rows wash toward the lane fill past Steps
    static constexpr float kStepsMarkerWidth = 2.0f;
    static constexpr float kDimmedStrength = 0.4f; ///< the share of full strength a step past Steps draws at
    /** How dark the Steps shade over `step` is right now: 0 plays, 1 is past Steps, in between while it slides. */
    float dimAmountForTest(int step) const { return dimAmount(step); }
    /** The x of the end-of-pattern line as drawn now (the first of its up to two cross-fading copies), or -1 if none.
     */
    float stepsMarkerXForTest() const {
        const auto m = stepsMarkers();
        return m.count > 0 ? m.x[0] : -1.0f;
    }
    int stepsMarkerCountForTest() const { return stepsMarkers().count; }
    /** The pitch step `step`'s bar is drawn at right now: between the old and the new note while a glide runs. */
    float drawnPitchForTest(int step) const { return shownPitch(step); }
    /** The colour the Pitch lane paints a row of `pitch` (its shade and root wash) right now. */
    juce::Colour rowColourForTest(int pitch) const { return rowFill(pitch); }
    /** The box of `step`'s bar in the Pitch lane as drawn right now (empty when the lane is folded). */
    juce::Rectangle<float> pitchBarBoundsForTest(int step) const {
        return laneShown(SequencerLane::Pitch)
                   ? pitchBarRect(step, shownPitch(step), currentLayout().lanes[(size_t)SequencerLane::Pitch])
                   : juce::Rectangle<float>();
    }
    /** The opacity (0..1) of the written-note outline of `step` while undo, redo or Fit glide it: `fromSide` is the one
     *  fading out (the old note), otherwise the one fading in (the current note). */
    float writtenOutlineAlpha(int step, bool fromSide) const;

    void addTestModeState(juce::DynamicObject& into) const override;
    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    juce::MouseCursor getMouseCursor() override;
    bool keyPressed(const juce::KeyPress& key) override;
    juce::String getTooltip() override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    struct Hit {
        enum class Kind { None, Pad, Lane } kind = Kind::None;
        SequencerLane lane = SequencerLane::Pitch;
        int step = 0;
    };
    struct Gesture {
        bool active = false;
        Hit start;
        juce::var before;
        int lastStep = -1;
        float lastNormal = 0.0f;
        bool paintOn = false; ///< Pads: the state the stroke paints.
        int startPlayed = 0;  ///< Pitch: the played pitch when the drag began.
        std::optional<stepgrid::PitchRange> frozenRange;
    };

    // StepGridComponent.cpp
    void syncSettings();
    void syncPattern();
    void updatePages();
    void layoutParts();
    void layoutPolyHint(juce::Rectangle<int> stripRow);
    stepgrid::StepGridLayout currentLayout() const;
    void rebuildScale();
    void refreshPitchRange();
    bool laneShown(SequencerLane lane) const noexcept { return (lanes_ & sequencerLaneBit(lane)) != 0; }
    double columnWidth() const;
    double columnLeft(int step) const;
    double columnLeftAt(double step) const; ///< columnLeft for a fractional step (the sliding end-of-pattern line)
    Hit hitTest(juce::Point<int> p) const;
    int stepAtX(int x) const;
    int stepCount() const { return stepsParam_ != nullptr ? stepsParam_->get() : 8; }
    int runningStep() const;

    // StepGridMotion.cpp
    void startRevealMotion(std::uint16_t from, std::uint16_t to);
    void startPageSlide(float toPage);
    void startGlide(const SequencerPattern& from);
    void startGlide(const SequencerPattern& from, const MusicalScale& fromScale, int fromTranspose);
    void startDim();
    void captureDrawnAsGlideStart(const SequencerPattern& from, const MusicalScale& fromScale, int fromTranspose);
    float glideMix(int step) const;
    /** How far the Pitch lane's row shading has travelled to the new key (0..1): the bars' eased progress with no
     *  stagger, and 1 at once under Reduce Motion. */
    float rowShadeMix() const;
    /** How strongly a row is shaded as in the scale (`inScale`) and as the root (`root`), each 0..1. */
    struct RowShade {
        float inScale = 0.0f;
        float root = 0.0f;
    };
    static RowShade rowShadeOf(const MusicalScale& scale, int pitch);
    RowShade rowShade(int pitch) const;    ///< as drawn now: blended from the old key while a glide runs
    juce::Colour rowFill(int pitch) const; ///< the row's fill with the root wash, as drawn now
    float dimAmount(int step) const;
    /** The end-of-pattern line(s) to draw now: one sliding line, or two cross-fading ones when the slide would leave
     * the visible page (or end at "no line", Steps at its maximum). */
    struct StepsMarkers {
        std::array<float, 2> x{};
        std::array<float, 2> alpha{};
        int count = 0;
    };
    StepsMarkers stepsMarkers() const;
    double markerStep() const;
    /** How strongly step `step`'s bars, pads and labels draw: 1 for a step that plays, kDimmedStrength past Steps. */
    float columnStrength(int step) const;
    void paintStepsMarker(juce::Graphics& g, const stepgrid::StepGridLayout& layout);

    // StepGridChordActions.cpp, StepGridPaint.cpp: the chord label as a control (hover outline, hand cursor, tooltip)
    void updateChordHover(juce::Point<int> p);
    void paintChordLabelOutline(juce::Graphics& g, int step, juce::Rectangle<float> label) const;
    int hoverChordStep_ = -1; ///< the step whose label the pointer is over
    int hoverDrawnStep_ = -1; ///< the step whose label wears the hover outline (it stays while the outline fades out)
    FadeAmount chordHover_{*this};

    // StepGridPaint.cpp
    void paintGutter(juce::Graphics& g, const stepgrid::StepGridLayout& layout);
    void paintColumnBackdrop(juce::Graphics& g, const stepgrid::StepGridLayout& layout);
    void paintPitchLane(juce::Graphics& g, juce::Rectangle<int> lane);
    void paintBarLane(juce::Graphics& g, SequencerLane laneId, juce::Rectangle<int> lane);
    void paintSlideLane(juce::Graphics& g, juce::Rectangle<int> lane);
    void paintConditionLane(juce::Graphics& g, juce::Rectangle<int> lane);
    void paintPads(juce::Graphics& g, juce::Rectangle<int> row);
    void paintFocus(juce::Graphics& g, const stepgrid::StepGridLayout& layout);
    float shownNormal(SequencerLane lane, int step) const;
    float shownPitch(int step) const;
    stepgrid::ChordLabel labelOf(SequencerChord chord, int playedRoot, int step) const;
    stepgrid::ChordLabel labelOf(SequencerChord chord, int playedRoot, int step,
                                 stepgrid::ChordSymbolStyle style) const;
    /** A written-note outline and how opaque it is. */
    struct WrittenOutline {
        juce::Rectangle<float> rect;
        float alpha = 0.0f;
    };
    /** [0] the old note's outline fading out and [1] the current one fading in while a glide runs; outside a glide only
     *  [1]. Both are the same rectangle once, at full alpha, when the note did not move. */
    std::array<WrittenOutline, 2> writtenOutlines(int step, juce::Rectangle<int> lane) const;
    juce::Rectangle<float> outlineRectFor(int step, int written, int played, juce::Rectangle<int> lane) const;
    juce::Rectangle<float> pitchBarRect(int step, float played, juce::Rectangle<int> lane) const;
    juce::Rectangle<float> chordLabelRect(const juce::Rectangle<float>& bar, juce::Rectangle<int> lane, int step) const;
    bool labelsShown() const;
    void paintLabel(juce::Graphics& g, const stepgrid::ChordLabel& label, juce::Rectangle<float> area,
                    float alpha) const;
    void paintStepLabel(juce::Graphics& g, int step, int playedRoot, juce::Rectangle<float> area) const;

    // StepGridEdit.cpp
    void beginGesture(const Hit& hit);
    void cancelPressGlide();
    void applyAt(const Hit& hit, juce::Point<int> p, bool shift);
    void endGesture();
    /** Plays `step` as it now sounds, when it is on and Hear notes while editing is on. */
    void hearStep(int step);
    void editStep(int step, const std::function<void(SequencerStep&)>& edit);
    void commit(const juce::var& before);
    void setPlayedPitch(int step, int played);
    int pitchAtY(int y, const stepgrid::StepGridLayout& layout) const;
    void openConditionMenu(int step);
    void setStepCondition(int step, int hit, int of);

    // StepGridChordActions.cpp
    bool chordLabelAt(juce::Point<int> p, int step) const;
    void startLabelFade();
    /** A Chord symbols change: every label fades from its name in `from` to its name in the style now in force. */
    void startStyleFade(stepgrid::ChordSymbolStyle from);
    void runLabelFade();

    // StepGridToolActions.cpp
    void commitPatternTool(const SequencerPattern& next, std::optional<int> newSteps);
    void openRandomizePanel();
    std::unique_ptr<StepGridRandomizePanel> makeRandomizePanel();
    void seedRandomizeRange();
    void saveRandomizeRange(int lo, int hi);
    /** An undo, redo or preset changed the pattern: an open Randomize panel shows the range it now has. */
    void syncOpenRandomizePanel();
    bool randomizeRangeTouched() const noexcept {
        return randomize_.minPitch != seededRange_.first || randomize_.maxPitch != seededRange_.second;
    }
    void updateToolAvailability();
    SequencerPattern inPlayedDomain(const SequencerPattern& pattern,
                                    const std::function<SequencerPattern(const SequencerPattern&)>& op) const;

    // StepGridKeys.cpp
    bool moveFocus(int dx, int dy, bool shift);
    bool changeFocusedValue(int direction, bool shift);
    void moveFocusLane(int direction);
    void setFocusStep(int step);

    SequencerModuleBase& module_;
    juce::AudioParameterInt* stepsParam_ = nullptr;
    juce::AudioParameterBool* runParam_ = nullptr;
    StepGridHooks hooks_;
    StepGridTools tools_;
    std::unique_ptr<StepGridPolyHint> polyHint_;
    juce::String monoDestination_;
    sequencer_ops::RandomizeSettings randomize_;
    bool randomizeSeeded_ = false;
    std::unique_ptr<PopoverSlot> randomizeSlot_; ///< the Randomize popover while it is open: the button toggles it
    juce::Component::SafePointer<StepGridRandomizePanel> randomizePanel_; ///< the panel last built, if still alive
    bool randomizeFromSaved_ = false; ///< randomize_'s range came from the pattern's saved range, not a seed.
    StepGridPageStrip pages_;
    LaneChipRow chips_;

    std::uint16_t lanes_ = kDefaultSequencerLanes;
    std::array<float, kSequencerLaneCount> reveal_{};
    bool settling_ = false;
    std::uint16_t revealTarget_ = kDefaultSequencerLanes;

    int page_ = 0;
    float slidePos_ = 0.0f; ///< The viewed page while columns slide (fractional between pages).
    bool follow_ = false;

    int seenGeneration_ = -1;
    SequencerPattern lastSeen_;
    stepgrid::ChordSymbolStyle seenChordStyle_ = stepgrid::chordSymbolStyle(); // repaint when it changes
    int seenActive_ = -1;
    int seenSteps_ = -1;
    int seenTranspose_ = 0;
    int seenRoot_ = -1;
    std::uint16_t seenMask_ = 0;
    std::optional<MusicalScale> songKey_;
    int seededRoot_ = 0;
    std::pair<int, int> seededRange_{48, 72};
    bool seenRunning_ = false;
    MusicalScale scale_;
    int transpose_ = 0;
    stepgrid::PitchRange pitchRange_;

    Gesture gesture_;
    int focusStep_ = 0;
    SequencerLane focusLane_ = SequencerLane::Pitch;

    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver revealAnim_;
    AnimationDriver pageAnim_;
    AnimationDriver glideAnim_;
    AnimationDriver dimAnim_;
    AnimationDriver labelFadeAnim_;
    float labelFadeT_ = 1.0f;
    bool labelFading_ = false;
    /** Set while the fade is a style change: the old label is the same chord in this style, never glideFrom_'s. */
    std::optional<stepgrid::ChordSymbolStyle> styleFadeFrom_;
    std::array<float, kSequencerLaneCount> revealFrom_{};
    std::array<float, kSequencerLaneCount> revealTo_{};
    float pageFrom_ = 0.0f;
    SequencerPattern glideFrom_;
    float glideElapsed_ = 1.0f; ///< 0..1 of the whole glide including the stagger.
    bool gliding_ = false;
    std::array<float, kMaxSequencerSteps> dimFrom_{}; ///< each column's shade when the running dim began
    int dimToSteps_ = -1; ///< the Steps the running dim heads for (-1: none yet, read it live)
    float dimT_ = 1.0f;
    double markerFrom_ = 0.0; ///< the end-of-pattern line's step position when the running dim began (as drawn then)
    MusicalScale glideFromScale_; ///< the scale the glide's old pattern was played through
    int glideFromTranspose_ = 0;
    /** A glide that interrupts a running one starts from what is DRAWN at that moment, not from the old pattern: these
     *  hold each step's drawn pitch and lane values then (valid while fromDrawn_). */
    bool fromDrawn_ = false;
    std::array<float, kMaxSequencerSteps> fromPitch_{};
    /** The Pitch lane's row shading per pitch class at that moment (valid while fromDrawn_), like fromPitch_. */
    std::array<RowShade, 12> fromRowShade_{};
    std::array<std::array<float, kMaxSequencerSteps>, kSequencerLaneCount> fromNormal_{};
    bool pressGlide_ = false;     ///< the glide the press started is running: a drag past the slop cancels it
    juce::Point<int> pressPoint_; ///< where that press landed
    static constexpr int kPressGlideSlopPx = 3;
    int glideStarts_ = 0;        ///< counts startGlide calls, so one poll can tell a glide began in it
    bool glideThisPoll_ = false; ///< a pattern glide already began in this card tick
    bool inPatternSync_ = false; ///< syncPattern is running (it starts its own glide)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StepGridComponent)
};

namespace test_hooks {
/** When set, opening the Randomize popover hands the panel here instead of launching a CallOutBox (which cannot open
 *  in a headless test). The test keeps the pointer alive. */
std::function<void(std::unique_ptr<StepGridRandomizePanel>)>& randomizePanelHookForTest();
/** The same for the chord picker. */
std::function<void(std::unique_ptr<StepGridChordPicker>)>& chordPickerHookForTest();
} // namespace test_hooks

} // namespace synth::ui
