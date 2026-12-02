// OnCardEditorEveryControlTests.cpp -- the guard behind "every control can be moved": on every built-in card, a cell
// the on-card editor holds fixed (panelOnly) must have a reason written here, and every other cell must be a draggable
// grid cell or a lane cell that the keys can nudge.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include <algorithm>

using namespace oncard_test;

namespace {

constexpr int kShift = juce::ModifierKeys::shiftModifier;
constexpr int kAlt = juce::ModifierKeys::altModifier;

// The reasons a cell may stay outline-only. Anything else that is panelOnly fails the test.
struct Kind {
    bool footer = false;
    bool tab = false;
    bool mode = false;
    bool lane = false;
    bool hasReason() const {
        return footer || tab || mode;
    } // footer: card chrome; tab: the strip chooses; mode row: a look switch
};

} // namespace

TEST(OnCardEditor, EveryNonFooterControlOfEveryCardCanBeDraggedAndNudged) {
    ModuleLibraryComponent library;
    auto types = library.getDraggableModuleNames();
    for (const char* extra : {"Amp Env", "Filter Env"})
        types.addIfNotAlreadyThere(extra);
    int cellsChecked = 0;
    int laneNudged = 0;
    for (const auto& type : types) {
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        OnCardRig rig;
        const auto id = rig.add(std::move(processor), 200, 200);
        const auto* body = rig.card(id) != nullptr ? rig.card(id)->getCardBody() : nullptr;
        if (body == nullptr || !body->drawsFromLayout())
            continue;
        auto* editor = rig.openOnCard(id);
        if (editor == nullptr)
            continue;
        const auto cells = synth::ui::collectCells(*rig.card(id));
        std::vector<Kind> kinds; // copied up front: a write rebuilds the card and its plan
        for (const auto& section : rig.card(id)->getCardBody()->getPlan().sections)
            kinds.push_back({section.footer, section.tabGroup >= 0, section.mode, section.lane});
        for (const auto& cell : cells) {
            SCOPED_TRACE(type.toStdString() + ": " + cell.key.toStdString());
            const auto section = kinds[(size_t)cell.section];
            auto* outline = editor->getOutlineForTest(cell.key);
            ASSERT_NE(outline, nullptr);
            ++cellsChecked;
            if (cell.panelOnly) {
                EXPECT_TRUE(section.hasReason()) << "a control that cannot be moved needs a written reason";
                EXPECT_TRUE(outline->isPanelOnly());
                continue;
            }
            EXPECT_FALSE(outline->isPanelOnly());
            EXPECT_EQ(cell.lane, section.lane) << "a lane cell is lane-dragged, any other cell grid-dragged";
            EXPECT_EQ(outline->isLane(), section.lane);
            if (!cell.lane)
                continue;
            // A lane cell with room nudges by keys, and the nudge is written.
            const auto start = editor->getCellRectForTest(cell.key);
            outline->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys(kShift | kAlt), 0));
            editor->flushNudgeForTest();
            editor->runQueuedSyncForTest();
            const auto moved = editor->getCellRectForTest(cell.key);
            if (moved != start) {
                EXPECT_EQ(moved.getY(), start.getY() + 1);
                ++laneNudged;
                rig.canvas.undo.undo();
                editor->runQueuedSyncForTest();
                EXPECT_EQ(editor->getCellRectForTest(cell.key), start);
            } else {
                EXPECT_NE(editor->getLastAnnouncementForTest().indexOf("No room"), -1)
                    << "a cell with no room says so instead of staying silent";
            }
        }
    }
    EXPECT_GT(cellsChecked, 150);
    EXPECT_GT(laneNudged, 20) << "the walk reached lane cells that have room to nudge";
}
