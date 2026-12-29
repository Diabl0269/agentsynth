// DrumSequencerCardKeysTests.cpp -- the Drum Sequencer's card from the keyboard: the grid is one Tab stop, every
// control is reached once in reading order, arrows move along the patterns, Return draws, and Shift+Space is Run from
// any control in the card. Kind: keyboard-reach.
#include "DrumSequencerCardFixture.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/ModuleViews/StepGrid/StepGridPageStrip.h"
#include <set>

using namespace drumcard_test;
namespace ids = synth::drum_sequencer_ids;

namespace {
const juce::KeyPress kShiftSpace(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, 0);

int indexOf(const std::vector<juce::Component*>& stops, const juce::Component* c) {
    const auto it = std::find(stops.begin(), stops.end(), c);
    return it != stops.end() ? (int)(it - stops.begin()) : -1;
}
} // namespace

TEST(DrumSequencerCardKeys, TabReachesEveryControlOnceInReadingOrder) {
    DrumCard c;
    c.click(kKick, 0); // the Move arrows are live
    const auto stops = c.card().getKeyboardControls();
    EXPECT_EQ(std::set<juce::Component*>(stops.begin(), stops.end()).size(), stops.size()) << "no stop twice";

    auto& view = c.view();
    const std::vector<juce::Component*> order{&view.getRandomizeButton(),  &view.getShiftButton(-1),
                                              &view.getShiftButton(1),     &view.getGrid().getIdeasButton(),
                                              &view.getPatternRow(),       &view.getGrid().getStepsCombo(),
                                              &view.getStepsField(),       &view.getGrid(),
                                              &view.getDrumDensityField(), &view.getDrumChanceField()};
    int last = -1;
    for (auto* stop : order) {
        const int at = indexOf(stops, stop);
        EXPECT_GT(at, last) << stop->getTitle();
        last = at;
    }
    for (const char* id :
         {ids::kRun, ids::kSync, ids::kDensity, ids::kChance, ids::kVariation, ids::kSwing, ids::kBpm, ids::kPattern}) {
        auto* widget = c.card().getCardBody()->findWidget(id);
        ASSERT_NE(widget, nullptr) << id;
        EXPECT_GT(indexOf(stops, widget), last) << id << " comes after the pattern";
    }
}

TEST(DrumSequencerCardKeys, EveryControlHasANameAndATooltip) {
    DrumCard c;
    c.click(kKick, 0);
    for (auto* stop : c.view().keyboardStops()) {
        EXPECT_TRUE(stop->getTitle().isNotEmpty()) << stop->getName() << " " << stop->getBounds().toString();
        if (auto* tip = dynamic_cast<juce::TooltipClient*>(stop); tip != nullptr && stop != &c.grid())
            EXPECT_TRUE(tip->getTooltip().isNotEmpty()) << stop->getTitle();
    }
}

TEST(DrumSequencerCardKeys, TabStepsThroughTheCardAndLeavesAtItsEnd) {
    DrumCard c;
    c.click(kKick, 0);
    auto& card = c.card();
    card.setRecordFocusForTest(true);
    ASSERT_TRUE(card.enterFromKeyboard());
    const auto stops = card.getKeyboardControls();
    const juce::KeyPress tab(juce::KeyPress::tabKey);
    for (size_t i = 0; i < stops.size(); ++i) {
        ASSERT_EQ(card.getRecordedFocusForTest(), stops[i]) << i << " " << stops[i]->getTitle();
        card.keyPressed(tab);
    }
    EXPECT_EQ(card.getRecordedFocusForTest(), &c.canvas.editor);
}

TEST(DrumSequencerCardKeys, ReturnDrawsAndRemovesAHitOnTheFocusedStep) {
    DrumCard c;
    auto& grid = c.grid();
    grid.setFocusCell({grid.rowOfPitch(kKick), 0});
    grid.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_EQ(c.stepsOf(kKick), (Steps{1}));
    grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_TRUE(c.notes().empty());
}

TEST(DrumSequencerCardKeys, ArrowsMoveAlongThePatternsAndReturnPicks) {
    DrumCard c;
    auto& row = c.view().getPatternRow();
    row.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    row.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    EXPECT_EQ(c.view().getShownPattern(), 0) << "moving picks nothing";
    row.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_EQ(c.view().getShownPattern(), 2);
}

TEST(DrumSequencerCardKeys, ShiftSpaceIsRunFromAnyControlAndPlainSpaceIsLeftToTheSong) {
    DrumCard c;
    c.click(kKick, 0);
    auto& card = c.card();
    card.setRecordFocusForTest(true);
    ASSERT_TRUE(card.enterFromKeyboard());
    for (auto* stop : card.getKeyboardControls()) {
        ASSERT_EQ(card.getRecordedFocusForTest(), stop);
        const float before = c.get(ids::kRun);
        const float follow = c.get(ids::kSync);
        if (!stop->keyPressed(kShiftSpace))
            card.keyPressed(kShiftSpace);
        EXPECT_NE(c.get(ids::kRun), before) << stop->getTitle();
        EXPECT_EQ(c.get(ids::kSync), follow) << stop->getTitle() << " must not take it as a press";
        card.keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
    }
    EXPECT_FALSE(c.grid().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(c.view().getPatternRow().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
}
