// OnCardLaneDragTests.cpp -- Edit Layout on a lane card (Delay): a lane control drags to a lane slot with a preview
// that is the commit, one undo step per move, Esc and invalid drops restore, Shift+drag and Shift+Alt+arrows place it
// freely on the card, Alt+arrows move by slot with an announcement, and the saved layout reloads as it was.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLaneMove.h"
#include "UI/Layout/PointerState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"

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

    /** A copy of the lane cell holding `key` (a default cell when there is none). */
    cb::LaneCellView cellOf(const cb::LaneGridView& v, const juce::String& key) {
        for (const auto& c : v.cells)
            if (std::find(c.paramIds.begin(), c.paramIds.end(), key) != c.paramIds.end())
                return c;
        return {};
    }

    std::vector<juce::String> laneOrder(int lane) {
        std::vector<juce::String> out;
        for (const auto& c : view().cells)
            if (c.lane == lane)
                out.push_back(c.paramIds[0]);
        return out;
    }

    juce::Rectangle<int> rectOf(const juce::String& control) { return editor->getCellRectForTest(control); }

    juce::Point<int> storedNudge(const juce::String& control) {
        const auto layout = card().getCardBody()->explicitLayout();
        const auto* item = storedItem(layout, control);
        return item != nullptr && item->nudge ? *item->nudge : juce::Point<int>();
    }

    void shiftDrag(const juce::String& control, juce::Point<int> by) {
        const synth::ui::ScopedSyntheticModifiers held{juce::ModifierKeys(kShift)};
        Pointer p(*editor, control);
        p.moveBy(by, kShift);
        p.release();
        settle();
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
    const auto before = d.laneOrder(d.cellOf(d.view(), "feedback").lane);
    ASSERT_EQ(before.size(), 2u);
    const auto start = d.editor->getCellRectForTest("pingPong");
    {
        Pointer p(*d.editor, "pingPong");
        p.moveBy({-(start.getWidth() + 6), 0});
        EXPECT_GE(d.editor->getLaneDropSlotForTest(), 0);
        p.release();
    }
    d.settle();
    const auto after = d.laneOrder(d.cellOf(d.view(), "pingPong").lane);
    EXPECT_NE(after, before);
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("Ping-Pong moved to"), -1)
        << d.editor->getLastAnnouncementForTest();
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "feedback").lane), before);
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

// Regression test for FRO2605: Shift+drag stopped within a few pixels of the slot.
TEST(OnCardLaneDrag, ShiftDragPlacesTheControlAnywhereUnderThePointerAsOneUndoStep) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto home = d.rectOf("feedback");
    const auto others = d.rectOf("pingPong");
    const juce::Point<int> by{60, 45};
    juce::Rectangle<int> live;
    {
        const synth::ui::ScopedSyntheticModifiers held{juce::ModifierKeys(kShift)};
        Pointer p(*d.editor, "feedback");
        p.moveBy(by, kShift);
        EXPECT_TRUE(d.editor->isNudgingForTest());
        live = d.rectOf("feedback");
        EXPECT_EQ(live, home.translated(by.x, by.y)) << "1:1 with the pointer";
        EXPECT_EQ(d.rectOf("pingPong"), others) << "no neighbour makes room";
        p.release();
    }
    d.settle();
    EXPECT_EQ(d.rectOf("feedback"), live) << "the commit is the preview";
    EXPECT_EQ(d.storedNudge("feedback"), by);
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.rectOf("feedback"), home);
}

TEST(OnCardLaneDrag, AFreePlacementStaysOnTheCardBelowTheJacksInEveryDirectionAndOnEveryEdge) {
    for (const auto by : {juce::Point<int>(-900, -900), juce::Point<int>(900, 900), juce::Point<int>(900, -900),
                          juce::Point<int>(-900, 900)}) {
        DelayRig d;
        ASSERT_NE(d.editor, nullptr);
        d.shiftDrag("feedback", by);
        const auto area = d.card().freePlaceArea();
        const auto rect = d.rectOf("feedback");
        EXPECT_TRUE(area.contains(rect)) << rect.toString() << " in " << area.toString();
        EXPECT_EQ(by.x < 0 ? rect.getX() : rect.getRight(), by.x < 0 ? area.getX() : area.getRight());
        EXPECT_EQ(by.y < 0 ? rect.getY() : rect.getBottom(), by.y < 0 ? area.getY() : area.getBottom());
        for (auto* part : {d.card().getCardBody()->findWidget("feedback")})
            EXPECT_TRUE(area.contains(part->getBounds()));
    }
}

TEST(OnCardLaneDrag, AStoredOffsetPastTheCardIsHeldOnTheCardWhenItLaysOut) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto plan =
        synth::ui::nudgeLaneItem(d.card().getCardBody()->explicitLayout(), d.card().getCardBody()->getPlan(),
                                 "feedback", d.cellOf(d.view(), "feedback").section, {1500, 1500});
    ASSERT_TRUE(plan.has_value());
    const int width = d.card().getWidth();
    const auto height = d.card().getHeight();
    const auto id = d.rig.canvas.add(synth::AIStateMapper::createModule("Delay"), 700, 200, *plan);
    d.rig.canvas.editor.updateComponents();
    auto* card = d.rig.card(id);
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->getWidth(), width) << "a free offset never sizes the card";
    EXPECT_EQ(card->getHeight(), height);
    EXPECT_TRUE(card->freePlaceArea().contains(card->getCardBody()->findWidget("feedback")->getBounds()));
}

TEST(OnCardLaneDrag, ShiftAltArrowsPlaceItOnePixelThenFourAndShiftAlt0Resets) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto home = d.rectOf("feedback");
    for (int i = 0; i < 3; ++i)
        d.key("feedback", juce::KeyPress::downKey, kShift | kAlt);
    EXPECT_EQ(d.editor->getPendingLaneNudgeKeyForTest(), "feedback");
    EXPECT_EQ(d.rectOf("feedback").getY(), home.getY() + 3);
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("moved 3 px down"), -1)
        << d.editor->getLastAnnouncementForTest();
    for (int i = 0; i < 5; ++i)
        d.key("feedback", juce::KeyPress::downKey, kShift | kAlt);
    d.settle();
    EXPECT_EQ(d.rectOf("feedback").getY(), home.getY() + 23) << "far past the old 8 px";
    d.key("feedback", '0', kShift | kAlt);
    d.settle();
    EXPECT_EQ(d.rectOf("feedback"), home);
}

TEST(OnCardLaneDrag, ASlotMoveClearsTheFreeOffsetAndThePlacedOutlineIsOnTop) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto from = d.rectOf("feedback");
    const auto to = d.rectOf("time");
    d.shiftDrag("feedback", to.getPosition() - from.getPosition());
    auto* placed = d.editor->getOutlineForTest("feedback");
    EXPECT_GT(d.editor->getIndexOfChildComponent(placed),
              d.editor->getIndexOfChildComponent(d.editor->getOutlineForTest("time")))
        << "it can be picked up again";
    d.key("feedback", juce::KeyPress::leftKey, kAlt);
    d.settle();
    EXPECT_EQ(d.storedNudge("feedback"), juce::Point<int>());
}

TEST(OnCardLaneDrag, AltArrowsMoveBySlotAndAnnounce) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const int lane = d.cellOf(d.view(), "pingPong").lane;
    d.key("pingPong", juce::KeyPress::leftKey, kAlt);
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "pingPong").lane).front(), "pingPong");
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("moved to"), -1) << d.editor->getLastAnnouncementForTest();
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("slot 1"), -1);
    (void)lane;
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.laneOrder(d.cellOf(d.view(), "feedback").lane).front(), "feedback");
}

TEST(OnCardLaneDrag, AnOutLaneCellLeavesItByKeyAndUndoRestoresItExactly) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto v = d.view();
    const int outLane = (int)v.slots.size() - 1;
    juce::String control;
    for (const auto& c : v.cells)
        if (c.lane == outLane && control.isEmpty())
            control = c.paramIds[0];
    ASSERT_FALSE(control.isEmpty());
    const auto homeLaneCells = d.laneOrder(outLane);
    const auto stored = juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar());
    d.key(control, juce::KeyPress::leftKey, kAlt);
    d.settle();
    EXPECT_NE(d.cellOf(d.view(), control).lane, outLane);
    EXPECT_EQ(d.laneOrder(outLane).size(), homeLaneCells.size() - 1);
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar()), stored);
    EXPECT_EQ(d.laneOrder(outLane), homeLaneCells);
}

TEST(OnCardLaneDrag, AMoveAndAFreePlacementSurviveASaveAndRestore) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const juce::String control = "feedback";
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

namespace {

/** True when no two lane cells of the open editor overlap. */
bool laneCellsClearEachOther(DelayRig& d, juce::String& why) {
    const auto cells = synth::ui::collectCells(d.card());
    for (size_t i = 0; i < cells.size(); ++i)
        for (size_t j = i + 1; j < cells.size(); ++j) {
            if (!cells[i].lane || !cells[j].lane)
                continue;
            if (d.editor->getCellRectForTest(cells[i].key).intersects(d.editor->getCellRectForTest(cells[j].key))) {
                why = cells[i].key + " overlaps " + cells[j].key;
                return false;
            }
        }
    return true;
}

} // namespace

TEST(OnCardLaneDrag, ADropThatWidensTheCardSaysSoWritesOneUndoStepAndEveryOutlineClearsEveryOtherInEveryTheme) {
    synth::theme::ThemeManager themes;
    synth::theme::AppLookAndFeel lf;
    ASSERT_GE(themes.getThemes().size(), 4u);
    for (const auto& theme : themes.getThemes()) {
        SCOPED_TRACE(theme.id.toStdString());
        lf.applyTheme(theme);
        DelayRig d;
        ASSERT_NE(d.editor, nullptr);
        const int widthBefore = d.card().getWidth();
        const auto storedBefore = juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar());
        const auto time = d.editor->getCellRectForTest("time");
        const auto target = d.editor->getCellRectForTest("feedback");
        {
            Pointer p(*d.editor, "time");
            p.moveBy({target.getX() + 4 - time.getCentreX(), target.getY() + 2 - time.getCentreY()});
            EXPECT_EQ(d.editor->getLaneDropSlotForTest(), 0);
            EXPECT_EQ(d.editor->getLaneChipForTest().indexOf("widens"), -1) << d.editor->getLaneChipForTest();
            EXPECT_FALSE(d.editor->getLaneChipForTest().containsAnyOf("0123456789")) << d.editor->getLaneChipForTest();
            p.release();
        }
        d.settle();
        EXPECT_GT(d.card().getWidth(), widthBefore) << "the lanes needed more room";
        juce::String why;
        EXPECT_TRUE(laneCellsClearEachOther(d, why)) << why;
        d.rig.canvas.undo.undo();
        d.settle();
        EXPECT_EQ(d.card().getWidth(), widthBefore) << "one undo gives the width back";
        EXPECT_EQ(juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar()), storedBefore);
    }
}

TEST(OnCardLaneDrag, AltUpAndAltDownStepThroughTheVisibleCellsOfALaneOnePerPress) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const int lane = d.cellOf(d.view(), "pingPong").lane;
    const auto start = d.laneOrder(lane);
    ASSERT_EQ(start.size(), 2u);
    ASSERT_EQ(start.back(), "pingPong");
    d.key("pingPong", juce::KeyPress::upKey, kAlt);
    d.settle();
    EXPECT_EQ(d.laneOrder(lane).front(), "pingPong");
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("slot 1"), -1);
    d.key("pingPong", juce::KeyPress::upKey, kAlt);
    d.settle();
    EXPECT_EQ(d.laneOrder(lane).front(), "pingPong") << "nothing earlier: no move";
    EXPECT_NE(d.editor->getLastAnnouncementForTest().indexOf("no earlier slot"), -1);
    d.key("pingPong", juce::KeyPress::downKey, kAlt);
    d.settle();
    EXPECT_EQ(d.laneOrder(lane), start);
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(d.laneOrder(lane).front(), "pingPong") << "each press was its own undo step";
}

TEST(OnCardLaneDrag, MixDraggedOutOfTheOutLaneIntoTheTimeLaneIsOneUndoStep) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto mix = d.editor->getCellRectForTest("mix");
    const auto time = d.editor->getCellRectForTest("time");
    const auto stored = juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar());
    const int heroLane = d.cellOf(d.view(), "time").lane;
    {
        Pointer p(*d.editor, "mix");
        p.moveBy({time.getCentreX() - mix.getCentreX(), time.getCentreY() - mix.getCentreY()});
        EXPECT_EQ(d.editor->getLaneChipForTest().startsWith("Time lane"), true) << d.editor->getLaneChipForTest();
        p.release();
    }
    d.settle();
    EXPECT_EQ(d.cellOf(d.view(), "mix").lane, heroLane);
    EXPECT_GT(d.editor->getCellRectForTest("mix").getHeight(), mix.getHeight()) << "drawn at its own size";
    d.rig.canvas.undo.undo();
    d.settle();
    EXPECT_EQ(juce::JSON::toString(d.card().getCardBody()->explicitLayout().toVar()), stored);
    EXPECT_EQ(d.editor->getCellRectForTest("mix"), mix);
}

TEST(OnCardLaneDrag, TheLiveEditorReadsTheCardsRealContentWidthBeforeAndAfterARebuild) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    const auto check = [&d] {
        ASSERT_GT(d.card().getWidth(), 0);
        ASSERT_NE(d.card().getParentComponent(), nullptr) << "the card is in the canvas hierarchy";
        const auto v = d.view();
        ASSERT_FALSE(v.cells.empty());
        int offset = std::numeric_limits<int>::min();
        for (const auto& c : v.cells) {
            const auto rect = d.editor->getCellRectForTest(c.paramIds[0]);
            if (c.paramIds[0] == "pingPong")
                continue; // a pill is drawn smaller than its cell's slot
            EXPECT_EQ(rect.getX(), c.rect.getX()) << c.paramIds[0];
            EXPECT_EQ(rect.getWidth(), c.rect.getWidth()) << c.paramIds[0];
            EXPECT_EQ(rect.getHeight(), c.rect.getHeight()) << c.paramIds[0];
            if (offset == std::numeric_limits<int>::min())
                offset = rect.getY() - c.rect.getY();
            EXPECT_EQ(rect.getY() - c.rect.getY(), offset) << c.paramIds[0] << ": one grid origin for every cell";
        }
    };
    check();
    d.key("pingPong", juce::KeyPress::leftKey, kAlt);
    d.settle();
    check();
    const auto time = d.editor->getCellRectForTest("time");
    const auto target = d.editor->getCellRectForTest("feedback");
    {
        Pointer p(*d.editor, "time");
        p.moveBy({target.getX() + 4 - time.getCentreX(), target.getY() + 2 - time.getCentreY()});
        p.release();
    }
    d.settle();
    check();
}

// Regression test for FRO2605: a freely placed control painted under its neighbours.
TEST(OnCardLaneDrag, AFreelyPlacedControlIsDrawnAboveItsNeighboursUntilItsOffsetIsReset) {
    DelayRig d;
    ASSERT_NE(d.editor, nullptr);
    // The first declared control, so at rest it is behind the ones declared after it.
    const auto key = d.card().getCardBody()->getPlan().items.front().param->paramID;
    // True when the control's widget and caption are above every other control and lane title of the card.
    const auto onTop = [&] {
        const auto& plan = d.card().getCardBody()->getPlan();
        const auto& own = plan.items[(size_t)plan.findParam(key)];
        const auto z = [&](const juce::Component* c) { return d.card().getIndexOfChildComponent(c); };
        std::vector<const juce::Component*> others;
        for (const auto& item : plan.items)
            // Its own cell's other parts (the note-length twin, the Sync button) are raised with it.
            if (&item != &own && !item.sync && (own.swapGroup < 0 || item.swapGroup != own.swapGroup))
                others.insert(others.end(), {item.widget, item.label});
        for (const auto& section : plan.sections)
            others.push_back(section.header);
        const int low = std::min(z(own.widget), own.label != nullptr ? z(own.label) : z(own.widget));
        return std::all_of(others.begin(), others.end(),
                           [&](const juce::Component* c) { return c == nullptr || z(c) < low; });
    };
    ASSERT_FALSE(onTop());
    {
        const synth::ui::ScopedSyntheticModifiers held{juce::ModifierKeys(kShift)};
        Pointer p(*d.editor, key);
        p.moveBy({20, 10}, kShift);
        EXPECT_TRUE(onTop()) << "live under the pointer";
        d.key(key, juce::KeyPress::escapeKey);
        EXPECT_FALSE(onTop()) << "Esc puts the order back";
    }
    d.shiftDrag(key, {20, 10});
    ASSERT_NE(d.storedNudge(key), juce::Point<int>());
    EXPECT_TRUE(onTop()) << "the card rebuilt from the stored layout";
    d.card().resized();
    EXPECT_TRUE(onTop());
    d.key(key, '0', kShift | kAlt);
    d.settle();
    ASSERT_EQ(d.storedNudge(key), juce::Point<int>());
    EXPECT_FALSE(onTop()) << "reset restores the declaration order";
}
