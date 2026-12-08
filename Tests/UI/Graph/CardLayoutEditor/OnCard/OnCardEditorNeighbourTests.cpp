// OnCardEditorNeighbourTests.cpp -- the cards around the one being edited: opening Edit Layout clears any that crowd
// it, as no undo step, so undoing or redoing a change made in the editor never puts a card back under it.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/FX/DelayModule.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"

using namespace oncard_test;

namespace {

constexpr int kOverlap = 20;

/** A card with one neighbour overlapping its right edge and one overlapping its bottom, as a saved project can have. */
struct CrowdedRig {
    OnCardRig rig;
    NodeID edited, right, below;

    explicit CrowdedRig(std::unique_ptr<juce::AudioProcessor> processor) {
        edited = rig.add(std::move(processor), 200, 200);
        const auto card = rig.card(edited)->getBounds();
        right = rig.add(std::make_unique<DelayModule>(), card.getRight() - kOverlap, card.getY());
        below = rig.add(std::make_unique<DelayModule>(), card.getX(), card.getBottom() - kOverlap);
    }

    juce::Rectangle<int> bounds(NodeID id) { return rig.card(id)->getBounds(); }
    std::pair<juce::Point<int>, juce::Point<int>> neighbours() {
        return {bounds(right).getPosition(), bounds(below).getPosition()};
    }
    bool isClear(NodeID id) { return !bounds(edited).intersects(bounds(id)); }
};

/** Places the first control that can be placed 1 px further down, and writes it: a change that resizes nothing. */
bool nudgeOneControl(CrowdedRig& crowded, CardLayoutOnCardEditor& editor) {
    for (const auto& cell : synth::ui::collectCells(*crowded.rig.card(crowded.edited))) {
        auto* outline = editor.getOutlineForTest(cell.key);
        if (outline == nullptr || outline->isPanelOnly())
            continue;
        const int mods = cell.lane ? juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier : 0;
        outline->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys(mods), 0));
        editor.flushNudgeForTest();
        editor.runQueuedSyncForTest();
        if (crowded.rig.canvas.undo.canUndo())
            return true;
    }
    return false;
}

void undo(CrowdedRig& crowded, CardLayoutOnCardEditor& editor) {
    ASSERT_TRUE(crowded.rig.canvas.undo.undo());
    editor.runQueuedSyncForTest();
}

void redo(CrowdedRig& crowded, CardLayoutOnCardEditor& editor) {
    ASSERT_TRUE(crowded.rig.canvas.undo.redo());
    editor.runQueuedSyncForTest();
}

} // namespace

TEST(OnCardEditorNeighbours, OpeningClearsTheCardsCrowdingItAsNoUndoStep) {
    CrowdedRig crowded(std::make_unique<DelayModule>());
    const auto edited = crowded.bounds(crowded.edited);
    ASSERT_FALSE(crowded.isClear(crowded.right));
    ASSERT_FALSE(crowded.isClear(crowded.below));

    ASSERT_NE(crowded.rig.openOnCard(crowded.edited), nullptr);

    EXPECT_TRUE(crowded.isClear(crowded.right));
    EXPECT_TRUE(crowded.isClear(crowded.below));
    EXPECT_EQ(crowded.bounds(crowded.edited), edited) << "the edited card itself never moves";
    EXPECT_FALSE(crowded.rig.canvas.undo.canUndo());
}

// Regression test for FRO2645: Cmd+Z after a change in Edit Layout put the neighbours back under the edited card.
TEST(OnCardEditorNeighbours, UndoAndRedoOfAChangeLeaveTheNeighboursWhereOpeningPutThem) {
    CrowdedRig crowded(std::make_unique<DelayModule>());
    auto* editor = crowded.rig.openOnCard(crowded.edited);
    ASSERT_NE(editor, nullptr);
    const auto opened = crowded.neighbours();
    ASSERT_TRUE(nudgeOneControl(crowded, *editor));
    EXPECT_EQ(crowded.neighbours(), opened);

    undo(crowded, *editor);
    EXPECT_EQ(crowded.neighbours(), opened);
    EXPECT_TRUE(crowded.isClear(crowded.right));
    EXPECT_TRUE(crowded.isClear(crowded.below));
    EXPECT_FALSE(crowded.rig.canvas.undo.canUndo()) << "one change, one step";

    redo(crowded, *editor);
    EXPECT_EQ(crowded.neighbours(), opened);
}

TEST(OnCardEditorNeighbours, DoneAndCancelKeepTheNeighboursClear) {
    for (const bool keep : {true, false}) {
        SCOPED_TRACE(keep ? "Done" : "Cancel");
        CrowdedRig crowded(std::make_unique<DelayModule>());
        auto* editor = crowded.rig.openOnCard(crowded.edited);
        ASSERT_NE(editor, nullptr);
        ASSERT_TRUE(nudgeOneControl(crowded, *editor));
        const auto written = crowded.neighbours();

        keep ? editor->done() : editor->cancel();

        EXPECT_EQ(crowded.neighbours(), written);
        EXPECT_TRUE(crowded.isClear(crowded.right));
        EXPECT_TRUE(crowded.isClear(crowded.below));
    }
}

TEST(OnCardEditorNeighbours, EveryBuiltInCardsNeighboursStayClearThroughAChangeItsUndoAndRedo) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int checked = 0;
    for (const auto& type : types) {
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        SCOPED_TRACE(type.toStdString());
        CrowdedRig crowded(std::move(processor));
        auto* editor = crowded.rig.openOnCard(crowded.edited);
        if (editor == nullptr)
            continue; // no Edit Layout on this card
        const auto opened = crowded.neighbours();
        EXPECT_TRUE(crowded.isClear(crowded.right));
        EXPECT_TRUE(crowded.isClear(crowded.below));
        if (!nudgeOneControl(crowded, *editor))
            continue; // nothing on this card can be placed
        undo(crowded, *editor);
        EXPECT_EQ(crowded.neighbours(), opened);
        redo(crowded, *editor);
        EXPECT_EQ(crowded.neighbours(), opened);
        ++checked;
    }
    EXPECT_GE(checked, 15) << "the sweep reaches the module cards";
}
