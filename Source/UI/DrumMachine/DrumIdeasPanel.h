#pragma once

#include "DrumIdeas.h"
#include "DrumIdeasCounts.h"
#include "DrumIdeasParts.h"
#include "DrumIdeasState.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PopoverContent.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

/** What the Ideas panel needs to know about the clip it works on, read fresh on every change. */
struct DrumIdeasContext {
    drumideas::Grid grid;
    double secondsPerBeat = 0.5;
    std::vector<synth::MidiNote> notes;
    /** The genre the clip was last filled with (an index of drumideas::Style); -1 when none. */
    int drumStyle = -1;
    /** The id of the newest undo step; 0 when there is none. */
    int undoStep = 0;
    /** The undo command's shortcut as text, empty when unbound. */
    juce::String undoShortcut;
};

class DrumIdeasSliderRow;

/**
 * The Ideas popover of the drum machine: starters by style (the chosen one stays lit and leans the takes), fills, and
 * one of two sides picked by a switch: "Change this pattern" or "Randomize a new pattern". Each side has a slider that
 * says how many hits it means, three takes to hear and "Use this"; nothing in the clip changes before that. It lives
 * in a juce::CallOutBox grown out of the Ideas button, stays open between results and keeps one size. It holds no
 * clip: the owner applies each result as one undo step. Esc closes it; Up/Down step between its controls.
 * docs/timeline/drum-machine.md#ideas.
 */
class DrumIdeasPanel
    : public juce::Component
    , public PopoverContent
    , public AppUndoAware
    , private juce::Timer {
public:
    static constexpr int kWidth = 452;
    static constexpr int kHeight = 414;
    static constexpr int kTakes = drumideas::kTakes;

    explicit DrumIdeasPanel(std::function<DrumIdeasContext()> context);
    ~DrumIdeasPanel() override;

    /** A style was chosen: fill the clip with its starter. */
    std::function<void(drumideas::Style)> onStarter;
    /** A fill button was pressed; the bool is the "Every 4th bar" toggle. */
    std::function<void(drumideas::Fill, bool everyFourthBar)> onFill;
    /** "Use this": the owner replaces this clip's notes with the take. */
    std::function<void(const std::vector<synth::MidiNote>& notes, int takeIndex)> onPick;
    /** The Undo button. */
    std::function<void()> onUndo;
    /** A take's hits play through this, one note on then off. */
    std::function<void(int pitch, int velocity)> onAudition;
    /** The panel closed (Escape, click-away, or destroyed): the owner returns the focus to the Ideas button. */
    std::function<void()> onClosed;

    /** Reads the clip again: takes are kept or cleared, the lit style, the counts and the Undo button follow. */
    void refresh();
    void appUndoneOrRedone() override { refresh(); }

    /** Seeds the generators so results repeat (each generation takes the next number); real use seeds from time. */
    void setSeedForTest(int seed) noexcept {
        seed_ = seed;
        seeded_ = true;
    }
    /** The side the next panel opens on, back to the start of an app session. */
    static void forgetSideForTest();
    /** Works the "Hits that change" count out now rather than in slices. */
    void finishCountsForTest();

    drumideas::Side getSide() const noexcept { return side_; }
    juce::TextButton& getStarterButton(drumideas::Style style) { return *starters_[(size_t)style]; }
    DrumStarterChip& getStarterChip(drumideas::Style style) { return *starters_[(size_t)style]; }
    juce::TextButton& getSnareRollButton() noexcept { return snareRoll_; }
    juce::TextButton& getTomFillButton() noexcept { return tomFill_; }
    juce::ToggleButton& getEveryFourthToggle() noexcept { return everyFourth_; }
    CardSegmentedSwitch& getSideSwitch() noexcept { return sideSwitch_; }
    juce::Slider& getAmountSlider() noexcept;
    juce::Slider& getSlider(drumideas::Side side) noexcept;
    juce::String getCountText() const;
    juce::String getHintText() const { return hint_.getText(); }
    juce::String getLeanText() const { return lean_.getText(); }
    juce::String getFillsNote() const { return fillsNote_.getText(); }
    juce::String getDoneText() const { return done_.getText(); }
    juce::TextButton& getUndoButton() noexcept { return undo_; }
    juce::ToggleButton& getKeepToggle() noexcept { return keep_; }
    juce::TextButton& getMakeTakesButton() noexcept { return make_; }
    DrumMiniGrid& getTakeGrid(int index) noexcept { return *takeGrids_[(size_t)index]; }
    juce::TextButton& getUseButton(int index) noexcept { return *uses_[(size_t)index]; }
    juce::String getTakeCaption(int index) const { return captions_[(size_t)index].getText(); }
    juce::Label& getTakeCaptionLabel(int index) noexcept { return captions_[(size_t)index]; }
    /** The lit style's index (-1 when none). */
    int getSelectedStyle() const noexcept { return selectedStyle_; }
    /** Lights the chip of `style` (-1: none). */
    void setSelectedStyle(int style);
    DrumTakeAudition& getAudition() noexcept { return audition_; }
    /** Where the last Up or Down asked focus to go (null: an end of the panel). */
    juce::Component* getLastKeyStepForTest() const noexcept { return keys_->getLastStepForTest(); }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void onPopoverCancel() override;
    void lookAndFeelChanged() override;

private:
    void setupLabels();
    void setupIdeaButtons();
    void setupSides();
    void setupTakes();
    void setupKeys();
    void applyColours();
    void layoutHeader(juce::Rectangle<int>& area);
    void layoutSides(juce::Rectangle<int>& area);
    void layoutTakes(juce::Rectangle<int>& area);
    void layoutDone();

    void runAction(const juce::String& landed, const std::function<void()>& action);
    void pressStarter(drumideas::Style style);
    void pressFill(drumideas::Fill fill);
    void useTake(int index);
    void makeTakes();
    void remakeTakes();
    void chooseSide(drumideas::Side side);
    void amountChanged(drumideas::Side side);
    void dragChanged(bool dragging);
    void playTake(int index);

    void showSide(drumideas::Side side);
    void updateView();
    void updateDone();
    void updateCounts();
    void updateTakes();
    void advanceCounts(double budgetMs);
    void timerCallback() override;
    void fadeTakesIn();
    void easeTakeDim(bool dim);
    void applyTakeAlpha();
    void keepFocusAlive(juce::Component& leaving);
    void notifyClosed();
    int nextSeed();

    std::function<DrumIdeasContext()> context_;
    drumideas::DrumIdeasState state_;
    drumideas::ChangeCounter counter_;
    DrumIdeasContext seen_; ///< the clip as of the last refresh

    std::array<std::unique_ptr<DrumStarterChip>, drumideas::kStyleCount> starters_;
    juce::Label title_{"title", "Ideas"};
    juce::Label done_;
    juce::TextButton undo_{"Undo"};
    juce::Label startersLabel_{"startersLabel", "Start from a style"};
    juce::Label startersNote_{"startersNote", "replaces this pattern"};
    juce::Label fillsLabel_{"fillsLabel", "Add a fill"};
    juce::Label fillsNote_;
    juce::TextButton snareRoll_{"Snare roll"};
    juce::TextButton tomFill_{"Tom fill"};
    juce::ToggleButton everyFourth_{"Every 4th bar"};
    CardSegmentedSwitch sideSwitch_{"Takes", {"Change this pattern", "Randomize a new pattern"}};
    std::array<std::unique_ptr<DrumIdeasSliderRow>, 2> sliderRows_;
    juce::Label hint_;
    juce::Label lean_;
    juce::ToggleButton keep_{"Keep kick and snare"};
    juce::TextButton make_{"Make 3 takes"};
    std::array<std::unique_ptr<DrumMiniGrid>, kTakes> takeGrids_;
    std::array<juce::Label, kTakes> captions_;
    std::array<std::unique_ptr<juce::TextButton>, kTakes> uses_;

    std::unique_ptr<FadeVisibility> doneFade_, undoFade_, keepFade_, leanFade_;
    std::array<std::unique_ptr<FadeVisibility>, 2> rowFades_;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver takesIn_;
    AnimationDriver takesDim_;
    float inAlpha_ = 1.0f;
    float dimAlpha_ = 1.0f;

    DrumTakeAudition audition_;
    drumideas::Side side_ = drumideas::Side::Change;
    std::array<int, 2> madeAmount_{-1, -1}; ///< the slider value each side's takes were made with
    juce::String landed_;
    int landedStep_ = 0;
    int seed_ = 0;
    bool seeded_ = false;
    bool opened_ = false; ///< the first refresh picked the side
    bool dragging_ = false;
    bool busy_ = false; ///< inside an action: the refreshes it causes are one, at its end
    bool closedNotified_ = false;
    int playingTake_ = -1;
    int selectedStyle_ = -1;
    std::array<int, 2> dividerY_{0, 0};
    std::unique_ptr<DrumIdeasKeys> keys_; // Up/Down step between the controls; last, so it goes first

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumIdeasPanel)
};

} // namespace synth::ui
