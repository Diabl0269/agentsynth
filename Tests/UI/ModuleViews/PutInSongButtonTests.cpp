// The Put in the song button on the sequencer cards: one Tab stop with a name and a tooltip that says why it is grey,
// a press that asks the app once and a drag that never counts as a press; and a pattern copied onto the Drum
// Sequencer's card cross-fades. Kinds: keyboard-reach, silent-disabled.
#include "DrumSequencer/DrumSequencerCardFixture.h"
#include "StepGrid/StepGridCardFixture.h"
#include "Timeline/TimelineDoc/ClipVar.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Layout/PatternDrag.h"
#include "UI/ModuleViews/StepGrid/StepGridTools.h"

using Tool = synth::ui::StepGridTools::Tool;

namespace {

// The press and release a real click makes. The button only counts a release while the pointer is on it, which has no
// meaning without a window, so the test says it is.
void pressAndRelease(juce::Button& button, juce::Point<float> letGoAt) {
    const juce::Point<float> from(5.0f, 5.0f);
    const auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    const auto at = [&](juce::Point<float> p, juce::ModifierKeys mods) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, mods, 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &button, &button, now, from, now, 1, p != from);
    };
    juce::Component& c = button;
    c.mouseDown(at(from, left));
    if (letGoAt != from)
        c.mouseDrag(at(letGoAt, left));
    button.setState(juce::Button::buttonDown);
    c.mouseUp(at(letGoAt, {}));
}

} // namespace

TEST(PutInSongButton, OnTheDrumSequencerItIsATabStopThatIsGreyUntilThereIsAHit) {
    drumcard_test::DrumCard c;
    auto& button = c.view().getPutInSongButton();
    c.tick(1);
    EXPECT_FALSE(button.isEnabled());
    EXPECT_EQ(button.getTooltip(), "Add a hit first");

    c.click(drumcard_test::kKick, 0);
    c.tick(1);
    EXPECT_TRUE(button.isEnabled());
    EXPECT_NE(button.getTooltip(), "Add a hit first");
    EXPECT_NE(button.getTooltip(), button.getButtonText()) << "the tooltip says more than the label";
    EXPECT_TRUE(button.getTitle().isNotEmpty());
    const auto stops = c.card().getKeyboardControls();
    EXPECT_EQ(std::count(stops.begin(), stops.end(), &button), 1);
}

TEST(PutInSongButton, OnTheStepCardsItIsATabStopThatIsGreyWhenEveryStepIsOff) {
    for (const char* type : {"Sequencer", "Poly Sequencer"}) {
        stepgrid_test::SeqCard c(type);
        auto& button = c.grid->getTools().getButton(Tool::PutInSong);
        EXPECT_TRUE(button.isEnabled()) << type;
        const auto stops = c.card->getKeyboardControls();
        EXPECT_EQ(std::count(stops.begin(), stops.end(), &button), 1) << type;
        // Regression test for FRO3466: Tab stepped over every tool of the step grid. It reads the grid, then its row of
        // tools from left to right.
        const auto grid = std::find(stops.begin(), stops.end(), c.grid);
        ASSERT_NE(grid, stops.end()) << type;
        int last = -1, tools = 0;
        for (auto stop = std::next(grid); stop != stops.end() && c.grid->getTools().isParentOf(*stop);
             ++stop, ++tools) {
            EXPECT_GT((*stop)->getX(), last) << type << ": " << (*stop)->getTitle();
            last = (*stop)->getX();
        }
        EXPECT_GE(tools, 7) << type;
        EXPECT_EQ(std::count(stops.begin(), stops.end(), &c.grid->getChipRow()), 1) << type;

        stepgrid_test::SeqCard silent(type, [](synth::SequencerModuleBase& module) {
            auto pattern = module.getPattern();
            for (auto& step : pattern.steps)
                step.on = false;
            module.setPattern(pattern);
        });
        auto& grey = silent.grid->getTools().getButton(Tool::PutInSong);
        EXPECT_FALSE(grey.isEnabled()) << type;
        EXPECT_EQ(grey.getTooltip(), "Add a note first") << type;
    }
}

TEST(PutInSongButton, APressAsksOnceForThisCard) {
    drumcard_test::DrumCard c;
    c.click(drumcard_test::kKick, 0);
    c.tick(1);
    std::vector<juce::uint32> asked;
    c.canvas.editor.drumKit.putPatternInSong = [&](NodeID id, juce::Component&) { asked.push_back(id.uid); };
    auto& button = c.view().getPutInSongButton();

    pressAndRelease(button, {5.0f, 5.0f});
    EXPECT_EQ(asked, std::vector<juce::uint32>{c.id.uid});
}

TEST(PutInSongButton, LettingGoOfADragIsNotAPress) {
    int pressed = 0;
    juce::var carried;
    struct Window
        : juce::Component
        , juce::DragAndDropContainer {
    } window;
    auto button = synth::ui::StepGridTools::makeButton(Tool::PutInSong);
    window.setSize(400, 200);
    window.addAndMakeVisible(*button);
    button->setBounds(10, 10, 120, 24);
    button->onClick = [&] { ++pressed; };
    synth::ui::StepGridTools::setDragPayload(*button, [&] {
        carried = synth::ui::makePatternPayload(7);
        return carried;
    });

    pressAndRelease(*button, {7.0f, 5.0f});
    EXPECT_EQ(pressed, 1) << "a hand that trembles still presses";
    EXPECT_TRUE(carried.isVoid());
    pressAndRelease(*button, {90.0f, 80.0f});
    EXPECT_EQ(pressed, 1) << "a drag is not a press";
    EXPECT_EQ(synth::ui::sequencerOfPayload(carried), std::optional<juce::uint32>(7));
    pressAndRelease(*button, {5.0f, 5.0f});
    EXPECT_EQ(pressed, 2) << "and the next press counts again";
}

TEST(PutInSongButton, TheToolRowsKeepEveryButtonInsideTheCard) {
    drumcard_test::DrumCard drums;
    EXPECT_TRUE(drums.view().getLocalBounds().contains(drums.view().getPutInSongButton().getBounds()));
    EXPECT_FALSE(drums.view().getPutInSongButton().getBounds().intersects(
        drums.view().getLocalArea(&drums.grid(), drums.grid().getShowAllButton().getBounds())));
    for (const char* type : {"Sequencer", "Poly Sequencer"}) {
        stepgrid_test::SeqCard c(type);
        auto& tools = c.grid->getTools();
        EXPECT_TRUE(tools.getLocalBounds().contains(tools.getButton(Tool::PutInSong).getBounds())) << type;
    }
}

// A pattern copied onto the card swaps under a fade; the same change without that note pops its hits in one by one.
TEST(PutInSongButton, APatternCopiedOntoTheCardIsSwappedWholeBothWays) {
    drumcard_test::DrumCard c;
    c.click(drumcard_test::kKick, 0);
    c.tick(1);
    synth::ui::DrumMachineComponent::setAnimateOffScreenForTest(true);
    const auto replace = [&](int step, bool tell) {
        synth::Clip clip;
        clip.lengthBeats = 4.0;
        synth::MidiNote hit;
        hit.pitch = drumcard_test::kKick;
        hit.startBeat = step * 0.25;
        hit.lengthBeats = 0.25;
        clip.notes = {hit};
        const auto before = synth::clipToVar(c.module().getPattern(0).clip);
        EXPECT_TRUE(c.module().setPatternClip(0, clip));
        if (tell)
            c.view().noteReplaced(before, synth::clipToVar(c.module().getPattern(0).clip));
        c.tick(1);
        return c.grid().hitScaleForTest(c.grid().rowOfPitch(drumcard_test::kKick), step);
    };
    EXPECT_FLOAT_EQ(replace(4, true), 1.0f);
    EXPECT_EQ(c.stepsOf(drumcard_test::kKick), (drumcard_test::Steps{4}));
    EXPECT_LT(replace(9, false), 1.0f);
    synth::ui::DrumMachineComponent::setAnimateOffScreenForTest(false);
}
