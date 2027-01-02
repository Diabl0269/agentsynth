#pragma once

#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "TestMode/TestModeStateSource.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/DrumMachine/DrumLanes.h"
#include "UI/DrumMachine/DrumPatternHost.h"
#include "UI/Graph/CardBody/CardBodyViews.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/ModuleViews/DrumSequencer/DrumPassMarks.h"
#include "UI/ModuleViews/DrumSequencer/DrumPatternRow.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class AppUndoManager;

namespace synth::ui {

class CardStepper;
class DrumMachineComponent;
class StepGridPageStrip;
class MotionFramePump;

/** What the card gives the view. Every hook is optional: without them the grid still edits the module. */
struct DrumSequencerCardHooks {
    /** One finished edit of the module's extra state, as one undo step. */
    std::function<void(const juce::var& before, const juce::var& after)> recordEdit;
    /** The view's height changed; `makeRoom` when the person opened or closed something. */
    std::function<void()> layoutChanged;
    std::function<void()> makeRoom;
    /** The cabled kit's rows; false when no Drum Kit hears the module. */
    std::function<bool(KitRows& rows)> kitRows;
    std::function<void()> toggleShowAllPads;
    std::function<void(const std::vector<int>& pads, bool shown)> setPadsShown;
    std::function<void(int pitch, float velocity01, bool on)> audition;
    /** The Put in the song button: a press (with the button), and what a drag of it carries. */
    std::function<void(juce::Component&)> putInSong;
    std::function<juce::var()> songDragPayload;
    /** False once the card's module is out of the graph. */
    std::function<bool()> moduleIsLive;
    AppUndoManager* undoManager = nullptr;
    juce::ApplicationProperties* settings = nullptr;
};

/**
 * The Drum Sequencer's card view: the drum machine's own grid (never a copy of it) on the picked pattern, with the
 * pattern row, the whole-pattern tools, the steps and pages, and the picked drum's Density and Chance round it.
 *
 * The grid edits a scratch document that holds the picked pattern as its one clip. Every edit is written back to the
 * module and reported through `recordEdit`; an undo, a load or a new pick comes in through poll(). The module must
 * outlive the view. Message thread only. docs/modules/drum-sequencer.md#the-card.
 */
class DrumSequencerCardView
    : public juce::Component
    , public CardAnimatedHeightView
    , public testmode::StateSource {
public:
    explicit DrumSequencerCardView(DrumSequencerModule& module);
    ~DrumSequencerCardView() override;

    static int preferredHeightFor(DrumSequencerModule& module);
    int currentLayoutHeight() const override;

    void setHooks(DrumSequencerCardHooks hooks);
    bool hasHooks() const noexcept { return hooksSet_; }

    /** Follows the module, the kit and the playback; call from the card's timer. */
    void poll();
    /** Takes a kit just cabled at once instead of on a later tick, so the neighbours make room inside the cable's undo
     *  step; `animate` false for a card that is still coming in. */
    void takeKitNow(bool animate);

    /** The card is letting go of its module: from here on the view reads and writes nothing of it. */
    void detach() noexcept { detached_ = true; }

    /** Run on or off, as its pill does. */
    void toggleRun();
    void pickPattern(int index);
    /** The picked pattern was replaced as a whole (a clip copied onto it): that change, its undo and its redo
     *  cross-fade like a new pick, instead of gliding hit by hit. `before` and `after` are clips as clipToVar gives. */
    void noteReplaced(const juce::var& before, const juce::var& after);
    /** The pattern the grid shows. */
    int getShownPattern() const noexcept { return shown_; }

    DrumMachineComponent& getGrid() noexcept { return *grid_; }
    DrumPatternRow& getPatternRow() noexcept { return patterns_; }
    juce::Button& getRandomizeButton() noexcept { return *randomize_; }
    juce::Button& getShiftButton(int direction) noexcept { return direction < 0 ? *left_ : *right_; }
    juce::Button& getPutInSongButton() noexcept { return *putInSong_; }
    CardStepper& getStepsField() noexcept { return *steps_; }
    CardStepper& getDrumDensityField() noexcept { return *density_; }
    CardStepper& getDrumChanceField() noexcept { return *chance_; }
    StepGridPageStrip& getPageStrip() noexcept { return *pages_; }
    const DrumPassMarks& getPassMarks() const noexcept { return marks_; }
    juce::String getHint() const { return hintWanted_; }

    /** Every control in Tab order: the tools, the patterns, the grid as one stop, the rows, the lanes. */
    std::vector<juce::Component*> keyboardStops();
    /** Puts the keyboard on the first step. */
    void focusFirstStep();

    void resized() override;
    void paint(juce::Graphics& g) override;
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    // DrumSequencerCardView.cpp
    void setupHost();
    void setupTools();
    void setupDrumFields();
    void onHeightMoved(DrumHeightStage stage);
    bool takeUserResize();
    std::uint8_t lanesMask() const;
    void refreshTools();
    void refreshDrumFields();
    void refreshPages();
    void refreshHint();
    void refreshSteps();
    void refreshAll();

    // DrumSequencerCardPattern.cpp
    const Clip& scratchClip() const { return *scratch_.getClip(scratchId_); }
    void loadScratch();
    void storeScratch();
    bool moduleGone() const;
    void recordEdit(const std::function<void()>& edit);
    void reloadFromModule();
    void syncPattern();
    bool patternDiffers() const;
    bool changeIsReplacement() const;
    void setupAmount(CardStepper& field, bool density);
    void applyAmount(int percent, bool density);
    void endAmountGesture();
    int filledMask() const;
    int pickedPattern() const;
    bool followFrame();
    void refreshMarks(bool snap);

    DrumSequencerModule& module_;
    DrumSequencerCardHooks hooks_;
    bool hooksSet_ = false;
    bool detached_ = false;

    // The scratch document and the host outlive the grid, which reads them until it is gone.
    TimelineDoc scratch_;
    ClipId scratchId_;
    juce::var scratchShell_;
    DrumPatternHost host_;
    int shown_ = 0;
    int seenGeneration_ = -1;
    int seenRestore_ = 0;
    int ticks_ = 0;
    bool seenShowAll_ = false;

    std::unique_ptr<DrumMachineComponent> grid_;
    DrumPatternRow patterns_;
    std::unique_ptr<juce::Button> randomize_, left_, right_, putInSong_;
    std::unique_ptr<CardStepper> steps_, density_, chance_;
    std::unique_ptr<StepGridPageStrip> pages_;
    juce::Rectangle<int> moveCaption_, patternCaption_, stepsCaption_, densityCaption_, chanceCaption_, hintBounds_;

    DrumPassMarks marks_;
    /** What the marks were worked out from. */
    struct MarksKey {
        std::int64_t pass = -1;
        double density = 0.0;
        double variation = 0.0;
        int generation = -1;
        int pattern = -1;
        bool operator==(const MarksKey&) const = default;
    };
    MarksKey marksKey_;
    std::unique_ptr<MotionFramePump> frames_;
    bool followsPages_ = true;
    int playingStep_ = -1;
    bool stepsHeld_ = false; // the Steps field is being dragged

    bool settling_ = false;
    bool roomOwed_ = false;   // a fold the person asked for: the neighbours close up once it lands
    juce::var amountsBefore_; // the module's state when a Density or Chance gesture began, else void

    std::optional<bool> canMove_;
    std::vector<std::pair<juce::var, juce::var>> replacements_; // noteReplaced
    FadeAmount hint_{*this};
    juce::String hintShown_, hintWanted_; // the words on screen, and the ones to fade to

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumSequencerCardView)
};

} // namespace synth::ui
