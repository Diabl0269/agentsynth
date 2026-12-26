// OnCardLaneMoveTests.cpp
//
// Dropping a control on a lane slot (Source/UI/Graph/CardLayoutEditor/OnCard/OnCardLaneMove.cpp) and the pure preview
// of that drop (previewLaneMove): the layout after a move rebuilds into exactly the grid the preview showed, a Sync
// button and a swap group stay whole, the Out lane stays last and takes only knobs, cells a condition hides keep their
// place, and a nudge is stored, cut to a cap and reset by a move.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/DefaultLayouts/AdsrTimeTempo.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLaneMove.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <gtest/gtest.h>

namespace cb = synth::cardbody;
using synth::CardBodyPlan;
using synth::CardLayout;
using synth::CardParamItem;
using synth::CardSection;

namespace {

// A module, its layout and the plan built from both (the plan points into the module).
struct Rig {
    std::unique_ptr<juce::AudioProcessor> module;
    CardLayout layout;
    CardBodyPlan plan;

    explicit Rig(const juce::String& type, std::optional<CardLayout> custom = std::nullopt)
        : module(synth::AIStateMapper::createModule(type))
        , layout(custom ? *custom : synth::DefaultCardLayouts::builtIn().find(type)->layout)
        , plan(CardBodyPlan::forModule(*module, layout)) {}

    int section(const juce::String& id) const {
        for (int s = 0; s < (int)plan.sections.size(); ++s)
            if (plan.sections[(size_t)s].id == id)
                return s;
        return -1;
    }
};

const CardSection& sectionOf(const CardLayout& layout, const juce::String& id) {
    for (const auto& section : layout.sections)
        if (section.id == id)
            return section;
    static const CardSection none;
    return none;
}

// The parameter ids of a layout section's param items, in order.
std::vector<juce::String> idsIn(const CardLayout& layout, const juce::String& sectionId) {
    std::vector<juce::String> ids;
    for (const auto& item : sectionOf(layout, sectionId).items)
        if (const auto* param = std::get_if<CardParamItem>(&item))
            ids.push_back(param->paramId);
    return ids;
}

using Ids = std::vector<juce::String>;

std::vector<juce::String> sectionIds(const CardLayout& layout) {
    std::vector<juce::String> ids;
    for (const auto& section : layout.sections)
        ids.push_back(section.id);
    return ids;
}

const CardParamItem* itemIn(const CardLayout& layout, const juce::String& sectionId, const juce::String& paramId) {
    for (const auto& item : sectionOf(layout, sectionId).items)
        if (const auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->paramId == paramId)
            return param;
    return nullptr;
}

int currentContentWidth(const CardBodyPlan& plan) {
    return synth::cardBodyLaneWidthNeeded(plan) - 2 * cb::kContentMargin;
}

// The preview of a move and the grid of the card rebuilt from the moved layout are the same grid: every cell on the
// same lane, column, row and pixel, the same slots and band, and the card widening to the same width.
void expectPreviewIsTheCommit(Rig& rig, const juce::String& paramId, int target, int slot, int contentWidth = -1) {
    SCOPED_TRACE(paramId.toStdString() + " -> section " + juce::String(target).toStdString() + " slot " +
                 juce::String(slot).toStdString());
    const int before = contentWidth >= 0 ? contentWidth : currentContentWidth(rig.plan);
    const auto preview = cb::previewLaneMove(rig.plan, paramId, target, slot, before);
    ASSERT_TRUE(preview.valid);
    const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, paramId, target, slot);
    ASSERT_TRUE(moved.has_value());

    const auto rebuilt = CardBodyPlan::forModule(*rig.module, *moved);
    const int widthBefore = before + 2 * cb::kContentMargin;
    const int widthAfter = std::max(widthBefore, (int)synth::cardBodyLaneWidthNeeded(rebuilt));
    const auto real = cb::laneGridView(rebuilt, widthAfter - 2 * cb::kContentMargin);

    EXPECT_EQ(preview.widens, widthAfter > widthBefore);
    EXPECT_EQ(preview.view.cardWidth, real.cardWidth);
    EXPECT_EQ(preview.view.band, real.band);
    EXPECT_EQ(preview.view.titleBand, real.titleBand);
    EXPECT_EQ(preview.view.slots, real.slots);
    ASSERT_EQ(preview.view.cells.size(), real.cells.size());
    for (const auto& cell : real.cells) {
        const auto found = std::find_if(preview.view.cells.begin(), preview.view.cells.end(),
                                        [&](const auto& other) { return other.paramIds == cell.paramIds; });
        ASSERT_NE(found, preview.view.cells.end()) << cell.paramIds[0];
        EXPECT_EQ(found->rect, cell.rect) << cell.paramIds[0];
        EXPECT_EQ(found->lane, cell.lane) << cell.paramIds[0];
        EXPECT_EQ(found->column, cell.column) << cell.paramIds[0];
        EXPECT_EQ(found->row, cell.row) << cell.paramIds[0];
        EXPECT_EQ(found->section, cell.section) << cell.paramIds[0];
    }
    const auto movedCell = std::find_if(real.cells.begin(), real.cells.end(), [&](const auto& cell) {
        return std::find(cell.paramIds.begin(), cell.paramIds.end(), paramId) != cell.paramIds.end();
    });
    ASSERT_NE(movedCell, real.cells.end());
    EXPECT_EQ(preview.moved, movedCell->rect);
}

} // namespace

class LaneMoveTest : public ::testing::Test {
protected:
    synth::theme::AppLookAndFeel lookAndFeel;
};

TEST_F(LaneMoveTest, DelayControlMovesWithinItsLaneAndThePreviewIsTheCommit) {
    Rig rig("Delay");
    const int motion = rig.section("motion");
    ASSERT_GE(motion, 0);
    ASSERT_EQ(idsIn(rig.layout, "motion"), (Ids{"feedback", "pingPong"}));
    const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", motion, 0);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(idsIn(*moved, "motion"), (Ids{"pingPong", "feedback"}));
    EXPECT_EQ(sectionIds(*moved), sectionIds(rig.layout));
    expectPreviewIsTheCommit(rig, "pingPong", motion, 0);
    expectPreviewIsTheCommit(rig, "feedback", motion, 1);
}

TEST_F(LaneMoveTest, ACellMovesToAnotherLaneAndSlotsAreCountedWithoutTheMovedCell) {
    Rig rig("Delay");
    const int hero = rig.section("hero");
    const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, "feedback", hero, 1);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(idsIn(*moved, "hero"), (Ids{"tempoSync", "time", "timeDiv", "feedback"})) << "after the Time cell";
    EXPECT_EQ(idsIn(*moved, "motion"), (Ids{"pingPong"}));
    expectPreviewIsTheCommit(rig, "feedback", hero, 1);
    expectPreviewIsTheCommit(rig, "feedback", hero, 0);

    const auto beyond = synth::ui::moveLaneItem(rig.layout, rig.plan, "feedback", hero, 99);
    ASSERT_TRUE(beyond.has_value());
    EXPECT_EQ(idsIn(*beyond, "hero"), idsIn(*moved, "hero")) << "a slot past the end is the end";
}

TEST_F(LaneMoveTest, TheSyncButtonAndBothMembersOfASwapGroupMoveTogetherAndKeepTheirHost) {
    Rig rig("Delay");
    const int motion = rig.section("motion");
    for (const char* grabbed : {"time", "timeDiv"}) {
        const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, grabbed, motion, 1);
        ASSERT_TRUE(moved.has_value()) << grabbed;
        EXPECT_EQ(idsIn(*moved, "motion"), (Ids{"feedback", "tempoSync", "time", "timeDiv", "pingPong"})) << grabbed;
        EXPECT_TRUE(idsIn(*moved, "hero").empty()) << "the Time lane is emptied, not removed";
        EXPECT_EQ(sectionIds(*moved), sectionIds(rig.layout));

        const auto rebuilt = CardBodyPlan::forModule(*rig.module, *moved);
        const int sync = rebuilt.findParam("tempoSync");
        ASSERT_GE(sync, 0);
        EXPECT_TRUE(rebuilt.items[(size_t)sync].isLaneSync(rebuilt)) << "the button still has a host";
        EXPECT_EQ(rebuilt.items[(size_t)sync].syncHosts.size(), 1u);
        EXPECT_EQ(rebuilt.items[(size_t)rebuilt.items[(size_t)sync].syncHosts[0]].param->paramID, "time");
    }
    expectPreviewIsTheCommit(rig, "time", motion, 1);
    expectPreviewIsTheCommit(rig, "time", motion, 0);
    expectPreviewIsTheCommit(rig, "time", motion, 2);

    const auto pillFirst = synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", rig.section("hero"), 0);
    ASSERT_TRUE(pillFirst.has_value());
    EXPECT_EQ(idsIn(*pillFirst, "hero"), (Ids{"pingPong", "tempoSync", "time", "timeDiv"}));
    const auto pillLast = synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", rig.section("hero"), 1);
    ASSERT_TRUE(pillLast.has_value());
    EXPECT_EQ(idsIn(*pillLast, "hero"), (Ids{"tempoSync", "time", "timeDiv", "pingPong"}))
        << "a drop never lands between a group's members or between a button and its host";
}

TEST_F(LaneMoveTest, AnEmptiedLaneStaysADropTarget) {
    Rig rig("Delay");
    const auto emptied = synth::ui::moveLaneItem(rig.layout, rig.plan, "time", rig.section("motion"), 0);
    ASSERT_TRUE(emptied.has_value());
    Rig after("Delay", *emptied);
    const int hero = after.section("hero");
    ASSERT_GE(hero, 0) << "the emptied lane is still a lane of the plan";
    EXPECT_TRUE(cb::packedLaneCells(after.plan, hero).empty());
    const auto back = synth::ui::moveLaneItem(after.layout, after.plan, "pingPong", hero, 0);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(idsIn(*back, "hero"), (Ids{"pingPong"}));
    expectPreviewIsTheCommit(after, "pingPong", hero, 0);
    expectPreviewIsTheCommit(after, "feedback", hero, 0);
}

TEST_F(LaneMoveTest, TheOutLaneStaysLastTakesOnlyKnobsAndItsCellsMayLeave) {
    Rig rig("Delay");
    const int out = rig.section(CardSection::kOutLaneId);
    ASSERT_GE(out, 0);
    const auto outIds = idsIn(rig.layout, CardSection::kOutLaneId);
    ASSERT_FALSE(outIds.empty());
    EXPECT_EQ(sectionIds(rig.layout).back(), CardSection::kOutLaneId);
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, outIds[0], out, 0).has_value())
        << "the first slot of the Out lane is where it already is";

    const auto knob = synth::ui::moveLaneItem(rig.layout, rig.plan, "feedback", out, 99);
    ASSERT_TRUE(knob.has_value());
    EXPECT_EQ(sectionIds(*knob).back(), CardSection::kOutLaneId);
    EXPECT_EQ(idsIn(*knob, CardSection::kOutLaneId).back(), "feedback");
    expectPreviewIsTheCommit(rig, "feedback", out, 1);

    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", out, 0).has_value()) << "a pill";
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "time", out, 0).has_value()) << "a Sync swap group";
    EXPECT_FALSE(cb::previewLaneMove(rig.plan, "time", out, 0, currentContentWidth(rig.plan)).valid);

    auto fader = rig.layout;
    for (auto& item : fader.sections[(size_t)rig.section("motion")].items)
        if (auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->paramId == "feedback")
            param->widget = synth::CardWidget::FaderV;
    Rig withFader("Delay", fader);
    EXPECT_FALSE(synth::ui::moveLaneItem(withFader.layout, withFader.plan, "feedback", withFader.section("out"), 0))
        << "a fader is not a small knob";
    EXPECT_FALSE(cb::previewLaneMove(withFader.plan, "feedback", withFader.section("out"), 0,
                                     currentContentWidth(withFader.plan))
                     .valid);
}

TEST_F(LaneMoveTest, ACellLeavesTheOutLaneForANormalLaneDrawnAtItsOwnSizeAndComesBack) {
    Rig rig("Delay");
    const int out = rig.section(CardSection::kOutLaneId);
    const int hero = rig.section("hero");
    const auto outIds = idsIn(rig.layout, CardSection::kOutLaneId);
    ASSERT_GE(outIds.size(), 2u);
    const juce::String mix = "mix";
    ASSERT_NE(std::find(outIds.begin(), outIds.end(), mix), outIds.end());
    const auto before = cb::laneGridView(rig.plan, currentContentWidth(rig.plan));
    const auto* smallCell = &before.cells[0];
    for (const auto& cell : before.cells)
        if (cell.paramIds[0] == mix)
            smallCell = &cell;
    expectPreviewIsTheCommit(rig, mix, hero, 1);
    const auto out1 = synth::ui::moveLaneItem(rig.layout, rig.plan, mix, hero, 1);
    ASSERT_TRUE(out1.has_value());
    {
        const auto heroIds = idsIn(*out1, "hero");
        EXPECT_NE(std::find(heroIds.begin(), heroIds.end(), mix), heroIds.end());
    }
    EXPECT_EQ(idsIn(*out1, CardSection::kOutLaneId).size(), outIds.size() - 1);
    EXPECT_EQ(sectionIds(*out1).back(), CardSection::kOutLaneId);
    Rig after("Delay", *out1);
    const auto view = cb::laneGridView(after.plan, currentContentWidth(after.plan));
    for (const auto& cell : view.cells)
        if (cell.paramIds[0] == mix)
            EXPECT_GT(cell.rect.getHeight(), smallCell->rect.getHeight()) << "drawn at its kind's size again";
    const int outAfter = after.section(CardSection::kOutLaneId);
    expectPreviewIsTheCommit(after, mix, outAfter, 0);
    const auto back = synth::ui::moveLaneItem(after.layout, after.plan, mix, outAfter, 0);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(idsIn(*back, CardSection::kOutLaneId).front(), mix);
    (void)out;
}

TEST_F(LaneMoveTest, TheOutLaneMayEndUpEmptyAndStaysADropTargetAndLast) {
    CardLayout layout = Rig("Delay").layout;
    const int hero = Rig("Delay").section("hero");
    auto current = std::make_unique<Rig>("Delay", layout);
    for (int step = 0; step < 8; ++step) {
        const auto ids = idsIn(layout, CardSection::kOutLaneId);
        if (ids.empty())
            break;
        const auto moved = synth::ui::moveLaneItem(layout, current->plan, ids[0], hero, 0);
        ASSERT_TRUE(moved.has_value()) << ids[0];
        layout = *moved;
        current = std::make_unique<Rig>("Delay", layout);
    }
    EXPECT_TRUE(idsIn(layout, CardSection::kOutLaneId).empty());
    EXPECT_EQ(sectionIds(layout).back(), CardSection::kOutLaneId);
    const int out = current->section(CardSection::kOutLaneId);
    ASSERT_GE(out, 0) << "the emptied Out lane is still a lane of the plan";
    expectPreviewIsTheCommit(*current, "feedback", out, 0);
    const auto refill = synth::ui::moveLaneItem(layout, current->plan, "feedback", out, 0);
    ASSERT_TRUE(refill.has_value());
    EXPECT_EQ(idsIn(*refill, CardSection::kOutLaneId), (Ids{"feedback"}));
}

TEST_F(LaneMoveTest, TheModeRowAndTheFooterAreNeitherSourceNorTarget) {
    Rig rig("Filter");
    const int mode = rig.section(CardSection::kModeRowId);
    ASSERT_GE(mode, 0);
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "filterType", rig.section("hero"), 0).has_value());
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "cutoff", mode, 0).has_value());
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "cutoff", 99, 0).has_value());
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "notAParameter", rig.section("hero"), 0).has_value());
    EXPECT_FALSE(cb::previewLaneMove(rig.plan, "cutoff", mode, 0, currentContentWidth(rig.plan)).valid);
}

TEST_F(LaneMoveTest, TheSameSlotIsNoMoveAndAMoveToAnotherSlotResetsTheNudge) {
    Rig rig("Delay");
    const int motion = rig.section("motion");
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "feedback", motion, 0).has_value());
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", motion, 1).has_value());
    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, "pingPong", motion, 7).has_value())
        << "a slot past the end is the last one, which pingPong holds";

    const auto nudged = synth::ui::nudgeLaneItem(rig.layout, rig.plan, "feedback", motion, {4, -3});
    ASSERT_TRUE(nudged.has_value());
    const auto both = synth::ui::nudgeLaneItem(*nudged, rig.plan, "pingPong", motion, {-2, 0});
    ASSERT_TRUE(both.has_value());
    Rig nudgedRig("Delay", *both);
    EXPECT_FALSE(synth::ui::moveLaneItem(nudgedRig.layout, nudgedRig.plan, "feedback", motion, 0).has_value())
        << "the nudge stays when nothing moved";

    const auto moved = synth::ui::moveLaneItem(nudgedRig.layout, nudgedRig.plan, "feedback", motion, 1);
    ASSERT_TRUE(moved.has_value());
    ASSERT_NE(itemIn(*moved, "motion", "feedback"), nullptr);
    EXPECT_FALSE(itemIn(*moved, "motion", "feedback")->nudge.has_value());
    EXPECT_EQ(itemIn(*moved, "motion", "pingPong")->nudge, juce::Point<int>(-2, 0)) << "the others keep theirs";
    expectPreviewIsTheCommit(nudgedRig, "feedback", motion, 1);

    const auto across = synth::ui::moveLaneItem(nudgedRig.layout, nudgedRig.plan, "pingPong", rig.section("hero"), 0);
    ASSERT_TRUE(across.has_value());
    EXPECT_FALSE(itemIn(*across, "hero", "pingPong")->nudge.has_value());
}

TEST_F(LaneMoveTest, AControlAConditionHidesKeepsItsPlaceAndSlotsCountOnlyWhatIsPacked) {
    Rig rig("Filter");
    const int shape = rig.section("shape");
    ASSERT_GE(shape, 0);
    ASSERT_EQ(idsIn(rig.layout, "shape"), (Ids{"resonance", "drive", "shift", "depth", "resonanceMode"}));
    ASSERT_EQ(cb::packedLaneCells(rig.plan, shape).size(), 2u) << "Shift, Depth and Mode show only for Custom";

    const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, "resonance", shape, 1);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(idsIn(*moved, "shape"), (Ids{"drive", "resonance", "shift", "depth", "resonanceMode"}))
        << "the hidden three keep their raw indices";
    expectPreviewIsTheCommit(rig, "resonance", shape, 1);

    const auto in = synth::ui::moveLaneItem(rig.layout, rig.plan, "keyTrack", shape, 1);
    ASSERT_TRUE(in.has_value());
    EXPECT_EQ(idsIn(*in, "shape"), (Ids{"resonance", "keyTrack", "drive", "shift", "depth", "resonanceMode"}));
    expectPreviewIsTheCommit(rig, "keyTrack", shape, 1);
    expectPreviewIsTheCommit(rig, "keyTrack", shape, 2);
    expectPreviewIsTheCommit(rig, "drive", rig.section("motion"), 0);
    expectPreviewIsTheCommit(rig, "cutoff", shape, 0);
    EXPECT_TRUE(idsIn(*synth::ui::moveLaneItem(rig.layout, rig.plan, "cutoff", shape, 0), "hero").empty());
}

TEST_F(LaneMoveTest, ACardThatWidensInADragPreviewsTheSameWidthItWillTake) {
    Rig rig("Delay");
    // Narrower than the lanes need: the preview names the width the card grows to.
    const auto preview = cb::previewLaneMove(rig.plan, "feedback", rig.section("hero"), 1, 100);
    ASSERT_TRUE(preview.valid);
    EXPECT_TRUE(preview.widens);
    EXPECT_GT(preview.view.cardWidth, 100 + 2 * cb::kContentMargin);
    expectPreviewIsTheCommit(rig, "feedback", rig.section("hero"), 1, 100);

    const auto wide = cb::previewLaneMove(rig.plan, "feedback", rig.section("hero"), 1, 700);
    ASSERT_TRUE(wide.valid);
    EXPECT_FALSE(wide.widens);
    EXPECT_EQ(wide.view.cardWidth, 700 + 2 * cb::kContentMargin) << "a card never shrinks while a cell is carried";
}

TEST_F(LaneMoveTest, AnAdsrLookIsReorderedAloneAndNeverMovedToTheOtherLook) {
    const auto layout = synth::withAdsrTimeTempo(synth::DefaultCardLayouts::builtIn().find("ADSR")->layout,
                                                 synth::AdsrTimeTempo::Separate);
    Rig rig("ADSR", layout);
    const int time = rig.section("stages-time");
    const int tempo = rig.section("stages-tempo");
    ASSERT_GE(time, 0);
    ASSERT_GE(tempo, 0);
    const auto cells = cb::packedLaneCells(rig.plan, time);
    ASSERT_GE(cells.size(), 3u);
    const auto grabbed = rig.plan.items[(size_t)cells.back().members.front()].param->paramID;

    const auto moved = synth::ui::moveLaneItem(rig.layout, rig.plan, grabbed, time, 0);
    ASSERT_TRUE(moved.has_value());
    EXPECT_NE(idsIn(*moved, "stages-time"), idsIn(rig.layout, "stages-time"));
    EXPECT_EQ(idsIn(*moved, "stages-tempo"), idsIn(rig.layout, "stages-tempo")) << "only the look it stands in";
    const auto order = idsIn(*moved, "stages-time");
    ASSERT_GE(order.size(), 2u);
    EXPECT_EQ(order[0], "tempoSync") << "the lane's button is on its title, not a cell to land before";
    EXPECT_EQ(order[1], grabbed);

    EXPECT_FALSE(synth::ui::moveLaneItem(rig.layout, rig.plan, grabbed, tempo, 0).has_value())
        << "the Tempo look is not on the card";
}

TEST_F(LaneMoveTest, ANudgeIsStoredCutToTheSanityBoundOnEveryMemberAndResetByTheHelper) {
    Rig rig("Delay");
    const int hero = rig.section("hero");
    const auto nudged = synth::ui::nudgeLaneItem(rig.layout, rig.plan, "time", hero, {2500, -3});
    ASSERT_TRUE(nudged.has_value());
    EXPECT_EQ(itemIn(*nudged, "hero", "time")->nudge, juce::Point<int>(synth::CardParamItem::kMaxNudge, -3));
    EXPECT_EQ(itemIn(*nudged, "hero", "timeDiv")->nudge, juce::Point<int>(synth::CardParamItem::kMaxNudge, -3))
        << "a swap group's members share one nudge";
    EXPECT_FALSE(itemIn(*nudged, "hero", "tempoSync")->nudge.has_value());
    EXPECT_EQ(synth::ui::nudgeLaneItem(*nudged, rig.plan, "time", hero, {2500, -3}), std::nullopt) << "unchanged";
    const auto cleared = synth::ui::nudgeLaneItem(*nudged, rig.plan, "time", hero, {0, 0});
    ASSERT_TRUE(cleared.has_value());
    EXPECT_EQ(*cleared, rig.layout);
    EXPECT_EQ(*synth::ui::resetLaneNudge(*nudged, rig.plan, "time", hero), rig.layout);
    EXPECT_FALSE(synth::ui::resetLaneNudge(rig.layout, rig.plan, "time", hero).has_value()) << "nothing to reset";

    EXPECT_FALSE(synth::ui::nudgeLaneItem(rig.layout, rig.plan, "time", rig.section("motion"), {1, 1}).has_value())
        << "not a cell of that lane";
    EXPECT_FALSE(synth::ui::nudgeLaneItem(rig.layout, rig.plan, "nope", hero, {1, 1}).has_value());
}
