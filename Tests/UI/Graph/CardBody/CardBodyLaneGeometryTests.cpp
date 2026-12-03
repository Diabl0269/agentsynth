// CardBodyLaneGeometryTests.cpp
//
// The lane grid's one geometry (Source/UI/Graph/CardBody/CardBodyLaneGeometry.cpp): hand-built grids whose cells land
// on known pixels, the slack and clamp of a nudge, and, for every built-in lane card in every theme, that the live
// card puts its controls where the geometry says and that a stored nudge moves a control by exactly its clamped offset.

#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyLaneGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLaneMove.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include <set>

using namespace cardbody_test;
namespace cb = synth::cardbody;

namespace {

cb::LaneShape knobLane(int knobs) {
    cb::LaneShape lane;
    for (int i = 0; i < knobs; ++i)
        lane.cells.push_back({60, cb::kLabelHeight + cb::kKnobHeight + cb::kLaneCellGap, false, false});
    return lane;
}

cb::LaneShape choiceLane() {
    cb::LaneShape lane;
    lane.cells.push_back({124, cb::kLabelHeight + cb::kRowHeight + cb::kLaneCellGap, false, false});
    return lane;
}

constexpr int kKnobCell = cb::kLabelHeight + cb::kKnobHeight;
constexpr int kKnobInset = 2; // the dial keeps this much of its lane cell either side

} // namespace

TEST(CardBodyLaneGeometry, TwoLanesShareTheSpareWidthAndCentreTheirColumnsInTheBand) {
    const auto grid = cb::shapeLaneGrid({knobLane(2), choiceLane()});
    EXPECT_EQ(grid.band, cb::kLaneStackBand) << "two stacked knobs fill the two-knob band";
    EXPECT_EQ(cb::laneGridWidthNeeded(grid), 60 + cb::kLaneClear + 124 + cb::kLaneClear + cb::kLaneRuleWidth);

    const auto place = cb::placeLaneGrid(grid, 12, 300, 0);
    ASSERT_EQ(place.slots.size(), 2u);
    EXPECT_EQ(place.slots[0], juce::Rectangle<int>(12, 0, 118, cb::kLaneStackBand));
    EXPECT_EQ(place.slots[1], juce::Rectangle<int>(131, 0, 181, cb::kLaneStackBand));
    EXPECT_EQ(place.slots[0].getRight() + cb::kLaneRuleWidth, place.slots[1].getX());
    EXPECT_EQ(place.cells[0][0].rect, juce::Rectangle<int>(38, 0, 60, kKnobCell));
    EXPECT_EQ(place.cells[0][1].rect, juce::Rectangle<int>(38, kKnobCell + cb::kLaneCellGap, 60, kKnobCell));
    EXPECT_EQ(place.cells[0][1].row, 1);
    const int choiceHeight = cb::kLabelHeight + cb::kRowHeight;
    EXPECT_EQ(place.cells[1][0].rect,
              juce::Rectangle<int>(162, (cb::kLaneStackBand - choiceHeight) / 2, 124, choiceHeight))
        << "a short column is centred in the band";
}

TEST(CardBodyLaneGeometry, ALoneKnobShrinksTheBandAndTheOutLaneGrowsIt) {
    EXPECT_EQ(cb::shapeLaneGrid({knobLane(1)}).band, kKnobCell);

    cb::LaneShape out;
    out.out = true;
    for (int i = 0; i < 3; ++i)
        out.cells.push_back({cb::kSmallKnobCellWidth, cb::kSmallKnobCellHeight + cb::kLaneCellGap, true, false});
    const auto grid = cb::shapeLaneGrid({knobLane(2), out});
    EXPECT_EQ(grid.band, cb::kLaneBandHeight) << "three small knobs stacked set the band";
    EXPECT_EQ(grid.lanes[1].columns.size(), 1u);
}

TEST(CardBodyLaneGeometry, ASlackIsWhatIsLeftBeyondTheClearanceToTheNearestThing) {
    const auto grid = cb::shapeLaneGrid({knobLane(2), choiceLane()});
    const auto place = cb::placeLaneGrid(grid, 12, 300, 0);

    // The first lane's cells: the card edge (12 px of margin and the lane's room) on the left, the hairline on the
    // right.
    const auto& top = place.cells[0][0].slack;
    EXPECT_EQ(top.left, 38 - 0 - cb::kLaneNudgeClear);
    EXPECT_EQ(top.right, 130 - 98 - cb::kLaneNudgeClear);
    EXPECT_EQ(top.up, 0) << "it sits on the top of the grid";
    EXPECT_EQ(top.down, 0) << "the cell below is only kLaneCellGap (13 px) off: less than the clearance";
    const auto& bottom = place.cells[0][1].slack;
    EXPECT_EQ(bottom.up, 0);
    EXPECT_EQ(bottom.down, 0) << "it sits on the bottom of the band";

    // The lone choice floats in its lane: room on every side but for the hairline (131 - 162) and the card edge.
    const auto& choice = place.cells[1][0].slack;
    EXPECT_EQ(choice.left, 162 - 131 - cb::kLaneNudgeClear);
    EXPECT_EQ(choice.right, 324 - 286 - cb::kLaneNudgeClear);
    EXPECT_EQ(choice.up, 63 - cb::kLaneNudgeClear);
    EXPECT_EQ(choice.down, 171 - 108 - cb::kLaneNudgeClear);
}

TEST(CardBodyLaneGeometry, ANeighbouringCellGivesHalfItsSpareRoomSoTwoNudgedCellsNeverCloseTheGap) {
    // Three knob cells cannot stack in one two-knob column, so the lane has two columns; the first cell is narrower
    // than its column, so it stands further than the column gap from the lone cell of the second column.
    auto lane = knobLane(3);
    lane.cells[0].width = 40;
    const auto grid = cb::shapeLaneGrid({lane});
    ASSERT_EQ(grid.lanes[0].columns.size(), 2u);
    const auto place = cb::placeLaneGrid(grid, 12, 400, 0);
    const auto& alone = place.cells[0][2];
    const auto& first = place.cells[0][0];
    const int gap = alone.rect.getX() - first.rect.getRight();
    ASSERT_GT(gap, cb::kLaneNudgeClear);
    EXPECT_EQ(alone.slack.left, 0) << "the cell under the first one is exactly the column gap away";
    EXPECT_EQ(first.slack.right, (gap - cb::kLaneNudgeClear) / 2);
}

namespace {

cb::LaneShape smallLane(int knobs, bool out) {
    cb::LaneShape lane;
    lane.out = out;
    lane.fullBand = !out;
    for (int i = 0; i < knobs; ++i)
        lane.cells.push_back({cb::kSmallKnobCellWidth, cb::kSmallKnobCellHeight + cb::kLaneCellGap, true, false});
    return lane;
}

// Two columns of two knobs, then a choice cell marked to sit under them (the Custom Filter's Shape lane).
cb::LaneShape knobsOverChoice() {
    auto lane = knobLane(4);
    lane.cells.push_back({96, cb::kLabelHeight + cb::kRowHeight + cb::kLaneCellGap, false, false, true});
    return lane;
}

} // namespace

TEST(CardBodyLaneGeometry, ACellMarkedUnderSitsCentredUnderTheColumnsAndTheBlockIsCentredInTheBand) {
    const auto grid = cb::shapeLaneGrid({knobsOverChoice(), smallLane(3, true)});
    ASSERT_EQ(grid.band, cb::kLaneBandHeight) << "the block fits the Out lane's band, so it does not grow it";
    const auto& lane = grid.lanes[0];
    ASSERT_EQ(lane.columns.size(), 2u) << "the under cell is not a column cell";
    EXPECT_EQ(lane.underCells, std::vector<int>{4});
    EXPECT_EQ(lane.content, 60 + cb::kLaneColumnGap + 60) << "as wide as the columns, not a third column";

    const auto place = cb::placeLaneGrid(grid, 12, 400, 0);
    const auto& cells = place.cells[0];
    const auto& under = cells[4].rect;
    const int columnsLeft = cells[0].rect.getX();
    const int columnsRight = cells[2].rect.getRight();
    EXPECT_EQ(under.getCentreX(), (columnsLeft + columnsRight) / 2) << "centred under both columns";
    EXPECT_GT(under.getX(), columnsLeft);
    EXPECT_LT(under.getRight(), columnsRight);
    EXPECT_EQ(under.getY(), cells[1].rect.getBottom() + cb::kLaneCellGap) << "a cell gap under the columns";
    EXPECT_EQ(cells[4].column, 2) << "it reads after the columns";
    EXPECT_EQ(cells[4].row, 0);
    const int block = under.getBottom() - cells[0].rect.getY();
    EXPECT_EQ(cells[0].rect.getY(), (grid.band - block) / 2) << "the columns and the cell under them are centred";
}

TEST(CardBodyLaneGeometry, ABlockThatDoesNotFitTheBandGrowsIt) {
    const auto grid = cb::shapeLaneGrid({knobsOverChoice()});
    const int block = cb::kLaneStackBand + cb::kLaneCellGap + cb::kLabelHeight + cb::kRowHeight;
    EXPECT_EQ(grid.band, block);
    EXPECT_EQ(grid.lanes[0].columns.size(), 2u) << "the columns still pack two knobs high";
}

TEST(CardBodyLaneGeometry, AFullBandSmallLaneStacksThreeKnobsInOneColumnFromTheTop) {
    const auto grid = cb::shapeLaneGrid({knobLane(2), smallLane(3, false), smallLane(3, true)});
    EXPECT_EQ(grid.band, cb::kLaneBandHeight);
    EXPECT_EQ(grid.lanes[1].columns.size(), 1u) << "packed against the whole band, like the Out lane";
    const auto place = cb::placeLaneGrid(grid, 12, 600, 0);
    EXPECT_EQ(place.cells[1][0].rect.getY(), 0);
    EXPECT_EQ(place.cells[1][2].rect.getBottom(), grid.band) << "three small knobs fill the band";
    EXPECT_LE(place.cells[1][2].rect.getBottom(), place.cells[2][2].rect.getBottom())
        << "never lower than the Out lane";

    // One knob alone stays where the first of three sits, so a mode that adds the others never moves it.
    const auto alone = cb::shapeLaneGrid({knobLane(2), smallLane(1, false), smallLane(3, true)});
    EXPECT_EQ(cb::placeLaneGrid(alone, 12, 600, 0).cells[1][0].rect.getY(), 0);
}

TEST(CardBodyLaneGeometry, AFullBandLaneNeverGrowsTheBand) {
    const auto grid = cb::shapeLaneGrid({knobLane(2), smallLane(3, false)});
    EXPECT_EQ(grid.band, cb::kLaneStackBand) << "only the Out lane and the tallest cell grow the band";
    EXPECT_EQ(grid.lanes[1].columns.size(), 2u) << "so three small knobs wrap in a two-knob band";
}

TEST(CardBodyLaneGeometry, ANudgeIsClampedPerAxisToItsSlackAndToTheHardCap) {
    const cb::LaneNudgeSlack slack{3, 40, 0, 12};
    EXPECT_EQ(cb::clampLaneNudge(slack, {-20, 20}), juce::Point<int>(-3, 8)) << "left by slack, down by the cap";
    EXPECT_EQ(cb::clampLaneNudge(slack, {20, -20}), juce::Point<int>(8, 0)) << "right by the cap, no room above";
    EXPECT_EQ(cb::clampLaneNudge(slack, {2, 5}), juce::Point<int>(2, 5)) << "inside both: unchanged";
    EXPECT_EQ(cb::clampLaneNudge(slack, {30, 30}, 20), juce::Point<int>(20, 12)) << "a wider cap lets the slack rule";
    EXPECT_EQ(cb::clampLaneNudge({}, {5, -5}), juce::Point<int>(0, 0)) << "a tight cell takes no nudge";
}

namespace {

// The cell of `view` that holds `paramId`, or null.
const cb::LaneCellView* cellOf(const cb::LaneGridView& view, const juce::String& paramId) {
    for (const auto& cell : view.cells)
        if (std::find(cell.paramIds.begin(), cell.paramIds.end(), paramId) != cell.paramIds.end())
            return &cell;
    return nullptr;
}

// Every lane card of every theme: each shown control stands inside the cell the geometry gives it, and a single knob
// starts exactly at the cell's corner (caption box) with its dial inset as a lane knob's is.
int checkLiveCardAgainstGeometry(const juce::String& type) {
    CardCanvas canvas;
    auto module = synth::AIStateMapper::createModule(type);
    if (module == nullptr)
        return 0;
    const auto id = canvas.add(std::move(module), 100, 100);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    if (card == nullptr || card->getCardBody() == nullptr)
        return 0;
    const auto& plan = card->getCardBody()->getPlan();
    const auto g = card->bodyGeometry();
    const auto view = cb::laneGridView(plan, g.contentW);
    int checked = 0;
    for (const auto& cell : view.cells) {
        const int gridTop = plan.sections[(size_t)cell.section].cellTop - view.titleBand;
        const auto box =
            cell.rect.translated(0, gridTop).expanded(4, 0).withHeight(cell.rect.getHeight() + cb::kLaneCellGap);
        for (const auto& paramId : cell.paramIds) {
            const int index = plan.findParam(paramId);
            const auto& item = plan.items[(size_t)index];
            if (!item.shown || item.widget == nullptr || !item.widget->isVisible() ||
                item.widget->getBounds().isEmpty())
                continue;
            EXPECT_TRUE(box.contains(item.widget->getBounds()))
                << type << " " << paramId << " " << item.widget->getBounds().toString() << " not in " << box.toString();
            ++checked;
            const bool plainKnob = item.kind == synth::CardBodyItem::Kind::Knob && !item.small && !item.pill &&
                                   item.swapGroup < 0 && item.label != nullptr && item.label->isVisible();
            if (plainKnob) {
                EXPECT_EQ(item.label->getBounds().getPosition(), cell.rect.getPosition().translated(0, gridTop))
                    << type << " " << paramId;
                EXPECT_EQ(item.widget->getBounds().getPosition(),
                          cell.rect.getPosition().translated(kKnobInset, gridTop + cb::kLabelHeight))
                    << type << " " << paramId;
            }
        }
    }
    return checked;
}

} // namespace

TEST(CardBodyLaneGeometry, EveryBuiltInLaneCardStandsWhereTheGeometrySaysInEveryTheme) {
    synth::theme::ThemeManager themes;
    synth::theme::AppLookAndFeel lf;
    ASSERT_GE(themes.getThemes().size(), 4u);
    int checked = 0;
    for (const auto& theme : themes.getThemes()) {
        SCOPED_TRACE(theme.id.toStdString());
        lf.applyTheme(theme);
        for (const auto& type : libraryTypes())
            checked += checkLiveCardAgainstGeometry(type);
    }
    EXPECT_GT(checked, 400);
}

TEST(CardBodyLaneGeometry, ADefaultCardHasNoNudgeSoItsRectIsItsPackedPlace) {
    for (const auto& type : libraryTypes()) {
        auto module = synth::AIStateMapper::createModule(type);
        if (module == nullptr)
            continue;
        const auto* entry = synth::DefaultCardLayouts::builtIn().find(type);
        if (entry == nullptr)
            continue;
        const auto plan = synth::CardBodyPlan::forModule(*module, entry->layout);
        for (const auto& cell : cb::laneGridView(plan, 260).cells)
            EXPECT_EQ(cell.rect, cell.packed) << type;
    }
}

TEST(CardBodyLaneGeometry, AStoredNudgeMovesALiveControlByExactlyItsClampedOffset) {
    const auto* entry = synth::DefaultCardLayouts::builtIn().find("Delay");
    ASSERT_NE(entry, nullptr);
    auto module = synth::AIStateMapper::createModule("Delay");
    const auto plan = synth::CardBodyPlan::forModule(*module, entry->layout);
    int hero = -1;
    for (int s = 0; s < (int)plan.sections.size(); ++s)
        if (plan.sections[(size_t)s].id == "hero")
            hero = s;
    ASSERT_GE(hero, 0);
    const auto nudged = synth::ui::nudgeLaneItem(entry->layout, plan, "time", hero, {3, -50});
    ASSERT_TRUE(nudged.has_value());

    const auto place = [&](const synth::CardLayout& layout) {
        CardCanvas canvas;
        const auto id = canvas.add(synth::AIStateMapper::createModule("Delay"), 100, 100, layout);
        canvas.editor.updateComponents();
        auto* body = canvas.card(id)->getCardBody();
        const auto& livePlan = body->getPlan();
        return std::make_pair(body->findWidget("time")->getBounds().getPosition(),
                              cb::laneGridView(livePlan, canvas.card(id)->bodyGeometry().contentW));
    };
    const auto [basePosition, baseView] = place(entry->layout);
    const auto [movedPosition, movedView] = place(*nudged);
    const auto* cell = cellOf(movedView, "time");
    ASSERT_NE(cell, nullptr);
    EXPECT_EQ(cell->rect.getPosition() - cell->packed.getPosition(), cb::clampLaneNudge(cell->slack, {3, -50}));
    EXPECT_NE(cell->rect, cell->packed) << "the Time cell has room to move";
    EXPECT_EQ(movedPosition - basePosition, cell->rect.getPosition() - cell->packed.getPosition());
    EXPECT_EQ(cellOf(baseView, "time")->packed, cell->packed) << "a nudge never changes the packing";
    EXPECT_EQ(baseView.cardWidth, movedView.cardWidth);
}
