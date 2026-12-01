// OnCardLaneDragTests.cpp -- Edit Layout on a lane card (Delay): a lane control drags to a lane slot with a preview
// that is the commit, one undo step per move, Esc and invalid drops restore, Shift+drag and Shift+Alt+arrows nudge
// inside the cell, Alt+arrows move by slot with an announcement, and the saved layout reloads as it was.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Layout/PointerState.h"

using namespace oncard_test;
namespace cb = synth::cardbody;

namespace {

constexpr int kShift = juce::ModifierKeys::shiftModifier;
constexpr int kAlt = juce::ModifierKeys::altModifier;

struct DelayRig {
    OnCardRig rig;
    NodeID id{};
    CardLayoutOnCardEditor* editor = nullptr;

    DelayRig() {
        id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
        editor = rig.openOnCard(id);
    }

    ModuleComponent& card() { return *rig.card(id); }

    cb::LaneGridView view() {
        return cb::laneGridView(card().getCardBody()->getPlan(), card().bodyGeometry().contentW);
    }

    const cb::LaneCellView* cellOf(const cb::LaneGridView& v, const juce::String& key) {
        for (const auto& c : v.cells)
            if (std::find(c.paramIds.begin(), c.paramIds.end(), key) != c.paramIds.end())
                return &c;
        return nullptr;
    }

    std::vector<juce::String> laneOrder(int lane) {
        std::vector<juce::String> out;
        for (const auto& c : view().cells)
            if (c.lane == lane)
                out.push_back(c.paramIds[0]);
        return out;
    }

    /** A control whose cell has room to move down (the Delay lanes leave some). */
    juce::String roomyControl() {
        for (const auto& c : view().cells)
            if (c.slack.down > 8 && c.slack.up > 8)
                return c.paramIds[0];
        return {};
    }

    void key(const juce::String& control, int code, int mods = 0) {
        editor->getOutlineForTest(control)->keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0));
    }

    void settle() {
        editor->flushNudgeForTest();
        editor->runQueuedSyncForTest();
    }
};

} // namespace

TEST(OnCardLaneDrag, ALaneControlIsMovableNotPanelOnlyAndSaysHowToMoveIt) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    auto* outline = d.editor->getOutlineForTest("feedback");
    ASSERT_NE(outline, nullptr);
    EXPECT_FALSE(outline->isPanelOnly());
    EXPECT_TRUE(outline->isLane());
    EXPECT_NE(outline->getTitle().indexOf("Alt plus arrows"), -1);
    EXPECT_NE(outline->getTooltip().indexOf("Shift+drag"), -1);
}

TEST(OnCardLaneDrag, EditorCellRectsAreTheLaneGridRects) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto v = d.view();
    for (const auto& c : v.cells) {
        const auto rect = d.editor->getCellRectForTest(c.paramIds[0]);
        EXPECT_EQ(rect.getX(), c.rect.getX()) << c.paramIds[0];
        EXPECT_EQ(rect.getWidth(), c.rect.getWidth()) << c.paramIds[0];
    }
}

TEST(OnCardLaneDrag, DraggingToAnotherSlotIsOneUndoStepAndEscRestores) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto before = d.laneOrder(d.cellOf(d.view(), "feedback")->lane);
    ASSERT_EQ(before.size(), 2u);
    const auto start = d.editor->getCellRectForTest("pingPong");
    {
        Pointer p(*d.editor, "pingPong");
        p.moveBy({-(start.getWidth() + 6), 0});
        EXPECT_GE(d.editor->getLaneDropSlotForTest(), 0);
        p.release();
    }
    d.settle();
    const auto after = d.laneOrder(d.cellOf(d.view(), "pingPong")->lane);
    EXPECT_NE(after, before);
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("Ping-Pong moved to"), -1)
        << d.editor->getLastAnnouncementForTest();
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "feedback")->lane), before);
}

TEST(OnCardLaneDrag, EscMidDragWritesNothing) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto start = d.editor->getCellRectForTest("pingPong");
    const auto stored = d.rig.card(d.id)->getCardBody()->explicitLayout();
    Pointer p(*d.editor, "pingPong");
    p.moveBy({-(start.getWidth() + 6), 0});
    d.key("pingPong", juce::KeyPress::escapeKey);
    EXPECT_EQ(d.editor->getCellRectForTest("pingPong"), start);
    EXPECT_EQ(juce::JSON::toString(d.rig.card(d.id)->getCardBody()->explicitLayout().toVar()),
              juce::JSON::toString(stored.toVar()));
}

TEST(OnCardLaneDrag, ShiftDragNudgesInsideTheCellWithABadgeAndOneUndoStep) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto control = d.roomyControl();
    ASSERT_FALSE(control.isEmpty());
    const auto home = d.editor->getCellRectForTest(control);
    {
        const synth::ui::ScopedSyntheticModifiers held{juce::ModifierKeys(kShift)};
        Pointer p(*d.editor, control);
        p.moveBy({0, 400}, kShift); // far past any limit
        EXPECT_TRUE(d.editor->isNudgingForTest());
        EXPECT_TRUE(d.editor->getNudgeBadgeForTest().isVisible());
        p.release();
    }
    d.settle();
    const auto moved = d.editor->getCellRectForTest(control).getPosition() - home.getPosition();
    EXPECT_EQ(moved.x, 0);
    EXPECT_GT(moved.y, 0);
    EXPECT_LE(moved.y, cb::kLaneNudgeMax);
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.editor->getCellRectForTest(control), home);
}

TEST(OnCardLaneDrag, ShiftAltArrowsNudgeAndShiftAlt0Resets) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto control = d.roomyControl();
    ASSERT_FALSE(control.isEmpty());
    const auto home = d.editor->getCellRectForTest(control);
    d.key(control, juce::KeyPress::downKey, kShift | kAlt);
    d.key(control, juce::KeyPress::downKey, kShift | kAlt);
    EXPECT_EQ(d.editor->getPendingLaneNudgeKeyForTest(), control);
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("nudged 2 px down"), -1)
        << d.editor->getLastAnnouncementForTest();
    d.settle();
    EXPECT_EQ(d.editor->getCellRectForTest(control).getY(), home.getY() + 2);
    d.key(control, '0', kShift | kAlt);
    d.settle();
    EXPECT_EQ(d.editor->getCellRectForTest(control), home);
}

TEST(OnCardLaneDrag, AltArrowsMoveBySlotAndAnnounce) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const int lane = d.cellOf(d.view(), "pingPong")->lane;
    d.key("pingPong", juce::KeyPress::leftKey, kAlt);
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "pingPong")->lane).front(), "pingPong");
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("moved to"), -1) << d.editor->getLastAnnouncementForTest();
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("slot 1"), -1);
    (void)lane;
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "feedback")->lane).front(), "feedback");
}

TEST(OnCardLaneDrag, TheOutLanesCellsDoNotMove) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto v = d.view();
    const int outLane = (int)v.slots.size() - 1;
    for (const auto& c : v.cells)
        if (c.lane == outLane) {
            const auto before = d.editor->getCellRectForTest(c.paramIds[0]);
            d.key(c.paramIds[0], juce::KeyPress::leftKey, kAlt);
            d.settle();
            EXPECT_EQ(d.editor->getCellRectForTest(c.paramIds[0]), before) << c.paramIds[0];
            return;
        }
}

TEST(OnCardLaneDrag, AMoveAndANudgeSurviveASaveAndRestore) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto control = d.roomyControl();
    ASSERT_FALSE(control.isEmpty());
    d.key("pingPong", juce::KeyPress::leftKey, kAlt);
    d.settle();
    d.key(control, juce::KeyPress::downKey, kShift | kAlt);
    d.settle();
    const auto stored = d.card().getCardBody()->explicitLayout();
    const auto json = juce::JSON::toString(stored.toVar());
    const auto parsed = synth::CardLayout::fromVar(juce::JSON::parse(json));
    EXPECT_EQ(parsed.status, synth::CardLayout::ParseStatus::Ok);
    EXPECT_EQ(parsed.layout, stored);
}
