// CardBodyLaneGeometryTests.cpp
//
// The lane grid's one geometry (Source/UI/Graph/CardBody/CardBodyLaneGeometry.cpp): hand-built grids whose cells land
// on known pixels, the clamp of a free offset, and, for every built-in lane card in every theme, that the live
// card puts its controls where the geometry says and that a stored nudge moves a control by exactly its clamped offset.

#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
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

TEST(CardBodyLaneGeometry, ALoneLaneOfBoxesAndPillsIsAsHighAsItsStack) {
    const int box = cb::kLabelHeight + cb::kRowHeight;
    auto lane = choiceLane();
    lane.cells.front().fullInk = true;
    lane.cells.push_back({124, cb::kRowHeight + cb::kLaneCellGap, false, true});
    const auto grid = cb::shapeLaneGrid({lane});
    EXPECT_TRUE(grid.lone);
    EXPECT_EQ(grid.band, box + cb::kLaneCellGap + cb::kRowHeight);
    EXPECT_EQ(cb::placeLaneGrid(grid, 12, 256, 0).cells[0][0].rect.getY(), 0) << "no empty strip over the first box";

    EXPECT_FALSE(cb::shapeLaneGrid({lane, choiceLane()}).lone) << "lanes side by side share a centre line";
    EXPECT_FALSE(cb::shapeLaneGrid({knobLane(2)}).lone);
}

// A lane whose last column is a menu (ink across its whole cell) keeps more room before the Out lane, whose small
// knobs draw past their cells, so a selected control's focus ring never crosses its neighbour's outline; a lane
// ending in knobs, or one before an ordinary lane, keeps the plain clear space.
TEST(CardBodyLaneGeometry, AFullInkColumnBeforeTheOutLaneKeepsMoreRoom) {
    cb::LaneShape out;
    out.out = true;
    out.cells.push_back({cb::kSmallKnobCellWidth, cb::kSmallKnobCellHeight + cb::kLaneCellGap, true, false});
    auto menu = choiceLane();
    menu.cells.front().fullInk = true;

    const auto plain = cb::laneNeeds(cb::shapeLaneGrid({knobLane(1), out}));
    const auto inked = cb::laneNeeds(cb::shapeLaneGrid({menu, out}));
    EXPECT_EQ(plain[0], 60 + cb::kLaneClear);
    EXPECT_GT(inked[0], 124 + cb::kLaneClear);
    EXPECT_EQ(cb::laneNeeds(cb::shapeLaneGrid({menu, knobLane(1)}))[0], 124 + cb::kLaneClear)
        << "only the Out lane draws past its cells";

    const auto place = cb::placeLaneGrid(cb::shapeLaneGrid({menu, out}), 0, 0, 0);
    EXPECT_GT(place.slots[1].getX() + cb::kLaneClear - place.cells[0][0].rect.getRight(), 2 * cb::kLaneClear)
        << "the menu's right edge stands further off the Out lane's knob";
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

TEST(CardBodyLaneGeometry, AFreeOffsetIsCutSoTheCellStaysInsideTheArea) {
    const juce::Rectangle<int> area{0, 80, 280, 190};
    const juce::Rectangle<int> packed{20, 100, 60, 80};
    EXPECT_EQ(cb::clampFreeNudge(packed, area, {50, 40}), juce::Point<int>(50, 40)) << "inside: unchanged";
    EXPECT_EQ(cb::clampFreeNudge(packed, area, {-500, -500}), juce::Point<int>(-20, -20));
    EXPECT_EQ(cb::clampFreeNudge(packed, area, {500, 500}), juce::Point<int>(200, 90));
    EXPECT_EQ(cb::clampFreeNudge(packed, {}, {500, 500}), juce::Point<int>(500, 500)) << "only measuring";
    EXPECT_EQ(cb::clampFreeNudge({0, 70, 60, 80}, area, {}), juce::Point<int>()) << "no offset, no move";
    EXPECT_EQ(cb::clampFreeNudge({20, 100, 400, 80}, area, {7, 0}).x, -20) << "wider than the area: at its left";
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

TEST(CardBodyLaneGeometry, AStoredNudgeMovesALiveControlByExactlyItsOffsetHeldOnTheCard) {
    const auto* entry = synth::DefaultCardLayouts::builtIn().find("Delay");
    ASSERT_NE(entry, nullptr);
    auto module = synth::AIStateMapper::createModule("Delay");
    const auto plan = synth::CardBodyPlan::forModule(*module, entry->layout);
    int hero = -1;
    for (int s = 0; s < (int)plan.sections.size(); ++s)
        if (plan.sections[(size_t)s].id == "hero")
            hero = s;
    ASSERT_GE(hero, 0);
    const auto nudged = synth::ui::nudgeLaneItem(entry->layout, plan, "time", hero, {3, 12});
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
    EXPECT_EQ(cell->rect.getPosition() - cell->packed.getPosition(), juce::Point<int>(3, 12));
    EXPECT_EQ(movedPosition - basePosition, cell->rect.getPosition() - cell->packed.getPosition());
    EXPECT_EQ(cellOf(baseView, "time")->packed, cell->packed) << "a nudge never changes the packing";
    EXPECT_EQ(baseView.cardWidth, movedView.cardWidth);
}

// Regression test for FRO3204: a column re-rounded by a pixel made every control in the swap blink.
TEST(CardBodyGeometry, ANudgeByAPixelOrTwoIsNotAMove) {
    const juce::Rectangle<int> cell{100, 40, 56, 80};
    EXPECT_FALSE(synth::cardbody::movedCell(cell, cell));
    EXPECT_FALSE(synth::cardbody::movedCell(cell, cell.translated(1, -2)));
    EXPECT_FALSE(synth::cardbody::movedCell(cell, cell.withWidth(57)));
    EXPECT_TRUE(synth::cardbody::movedCell(cell, cell.translated(3, 0)));
    EXPECT_TRUE(synth::cardbody::movedCell(cell, cell.translated(0, 86)));
    EXPECT_TRUE(synth::cardbody::movedCell(cell, cell.withHeight(96)));
}
