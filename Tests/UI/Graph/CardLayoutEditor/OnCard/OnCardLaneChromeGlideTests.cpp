// OnCardLaneChromeGlideTests.cpp -- a lane card's titles, dividers, rules and edge move with its controls: every lane
// card, every control into every lane, has an in-between position on hover, drop, undo and redo, and lands at once
// under Reduce Motion and Animations Off. Bug kinds: motion-over-time, motion-out-of-step, preview-vs-commit.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Layout/ReducedMotion.h"

using namespace oncard_test;
namespace cb = synth::cardbody;

namespace {

using Shapes = std::map<juce::String, juce::Rectangle<int>>;

/** The card's bounds and every lane's divider, title and rule, as drawn. */
Shapes shapesOf(ModuleComponent& card) {
    Shapes out{{"card", card.getBounds()}};
    for (const auto& s : card.getCardBody()->getPlan().sections) {
        if (!s.lane)
            continue;
        const std::pair<const char*, juce::Component*> parts[] = {
            {" divider", s.divider}, {" title", s.header}, {" rule", s.titleRule}};
        for (const auto& [name, part] : parts)
            if (part != nullptr && !part->getBounds().isEmpty())
                out[s.id + name] = part->getBounds();
    }
    return out;
}

juce::String describe(const Shapes& shapes) {
    juce::String out;
    for (const auto& [name, rect] : shapes)
        out << name << " " << rect.toString() << "; ";
    return out;
}

bool between(int value, int a, int b) { return value >= std::min(a, b) - 1 && value <= std::max(a, b) + 1; }

/** Half way through a glide, every part that ends somewhere else is neither where it began nor where it ends. */
void expectInBetween(const Shapes& from, const Shapes& mid, const Shapes& to, const juce::String& what) {
    for (const auto& [name, end] : to) {
        const auto start = from.find(name);
        const auto now = mid.find(name);
        if (start == from.end() || now == mid.end())
            continue;
        const auto a = start->second, b = end, m = now->second;
        EXPECT_TRUE(between(m.getX(), a.getX(), b.getX()) && between(m.getWidth(), a.getWidth(), b.getWidth()))
            << what << ": " << name << " left its path: " << m.toString();
        if (std::abs(a.getX() - b.getX()) > 2 || std::abs(a.getWidth() - b.getWidth()) > 2)
            EXPECT_TRUE(m != a && m != b) << what << ": " << name << " pops: " << a.toString() << " -> " << m.toString()
                                          << " -> " << b.toString();
    }
}

struct LaneRig {
    OnCardRig rig;
    NodeID id{};
    CardLayoutOnCardEditor* editor = nullptr;

    explicit LaneRig(const juce::String& type) {
        synth::ui::setReducedMotionForTest(false);
        id = rig.add(synth::AIStateMapper::createModule(type), 200, 200);
        editor = rig.openOnCard(id);
        if (editor != nullptr)
            editor->setForceAnimateForTest(true);
    }
    ModuleComponent& card() { return *rig.card(id); }
    Shapes shapes() { return shapesOf(card()); }
    cb::LaneGridView view() {
        return cb::laneGridView(card().getCardBody()->getPlan(), card().bodyGeometry().contentW);
    }
    /** Steps the glide in flight to `ms`, reads, then lands it. */
    std::pair<Shapes, Shapes> midAndEnd() {
        editor->stepGlideForTest(60.0f);
        const auto mid = shapes();
        editor->finishMotionForTest();
        editor->runQueuedSyncForTest();
        return {mid, shapes()};
    }
};

/** A control and the lane it can be dropped into: the first slot of `lane`. */
struct Move {
    juce::String control;
    int lane = 0;
};

std::vector<Move> movesOf(const juce::String& type) {
    LaneRig r(type);
    std::vector<Move> out;
    if (r.editor == nullptr)
        return out;
    const auto view = r.view();
    for (const auto& cell : view.cells)
        for (int lane = 0; lane < (int)view.slots.size(); ++lane)
            if (lane != cell.lane && !cell.paramIds.empty() &&
                cb::previewLaneMove(r.card().getCardBody()->getPlan(), cell.paramIds[0],
                                    view.laneSections[(size_t)lane], 0, r.card().bodyGeometry().contentW)
                    .valid &&
                r.editor->getOutlineForTest(cell.paramIds[0]) != nullptr)
                out.push_back({cell.paramIds[0], lane});
    return out;
}

/** The pointer offset from `control`'s outline to the middle of `lane`'s first row. */
juce::Point<int> towards(LaneRig& r, const Move& move) {
    const auto view = r.view();
    const auto& s = r.card().getCardBody()->getPlan().sections[(size_t)view.laneSections[(size_t)move.lane]];
    const juce::Point<int> to{view.slots[(size_t)move.lane].getCentreX(), s.cellTop + 4};
    return to - r.editor->getCellRectForTest(move.control).getCentre();
}

std::vector<juce::String> laneCardTypes() {
    std::vector<juce::String> out;
    for (const juce::String type : {"Delay", "Filter", "Compressor", "ADSR", "LFO", "Limiter", "Oscillator", "Reverb",
                                    "Chorus", "Distortion", "Gate", "Wavetable"}) {
        LaneRig r(type);
        if (r.editor != nullptr && !r.view().slots.empty())
            out.push_back(type);
    }
    return out;
}

} // namespace

TEST(OnCardLaneChromeGlide, EveryControlIntoEveryLaneGlidesItsChromeAndEdgeOnHoverDropUndoAndRedo) {
    const auto types = laneCardTypes();
    ASSERT_GE(types.size(), 8u);
    int moved = 0, widened = 0;
    for (const auto& type : types) {
        for (const auto& move : movesOf(type)) {
            LaneRig r(type);
            const auto what = type + " " + move.control + " into lane " + juce::String(move.lane);
            const auto rest = r.shapes();
            const auto by = towards(r, move);
            Shapes hovered;
            {
                Pointer p(*r.editor, move.control);
                p.moveBy(by);
                if (r.editor->getLaneDropSlotForTest() < 0) {
                    p.release();
                    continue;
                }
                const auto [mid, end] = r.midAndEnd();
                hovered = end;
                expectInBetween(rest, mid, hovered, what + " hover");
                p.release();
            }
            // The drop eases from the hover (drawn with room for the control) to the layout it writes.
            const auto [dropMid, dropped] = r.midAndEnd();
            expectInBetween(hovered, dropMid, dropped, what + " drop");
            if (dropped == rest)
                continue;
            ++moved;
            widened += dropped.at("card").getWidth() != rest.at("card").getWidth() ? 1 : 0;

            ASSERT_TRUE(r.rig.canvas.undo.undo()) << what;
            auto [undoMid, undone] = r.midAndEnd();
            expectInBetween(dropped, undoMid, undone, what + " undo");
            EXPECT_EQ(describe(undone), describe(rest)) << what;

            ASSERT_TRUE(r.rig.canvas.undo.redo()) << what;
            auto [redoMid, redone] = r.midAndEnd();
            expectInBetween(undone, redoMid, redone, what + " redo");
            EXPECT_EQ(describe(redone), describe(dropped)) << what;
        }
    }
    EXPECT_GT(moved, 20);
    EXPECT_GT(widened, 0) << "no move widened a card, so the edge was never exercised";
}

TEST(OnCardLaneChromeGlide, TheDropGlidesFromTheHoverAndTheCardIsNeverAStretchedPicture) {
    LaneRig r("Delay");
    const Move move{"feedback", 0};
    const auto rest = r.shapes();
    Pointer p(*r.editor, move.control);
    p.moveBy(towards(r, move));
    r.editor->finishMotionForTest();
    const auto hovered = r.shapes();
    ASSERT_GT(hovered.at("card").getWidth(), rest.at("card").getWidth()) << "the preview widens the card";
    const int litSection = r.editor->getLaneDropSectionForTest();
    ASSERT_GE(litSection, 0);
    // Mid-hover nothing is cut: every shown part of the card is inside it, and every caption has room for its words.
    for (auto* child : r.card().getChildren()) {
        if (child->isVisible() && !child->getBounds().isEmpty())
            EXPECT_LE(child->getRight(), r.card().getWidth()) << child->getName();
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->isVisible())
            EXPECT_GE(label->getWidth(),
                      juce::roundToInt(juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText())))
                << label->getText();
    }
    p.release();
    EXPECT_EQ(r.card().getAlpha(), 1.0f);
    EXPECT_TRUE(r.rig.canvas.editor.getCardGlideForTest().currentRectFor(&r.card()).isEmpty());
    // The hover drew the lane wider than the layout the drop writes, so the release eases from the hover to the
    // written layout at rest.
    const auto [mid, end] = r.midAndEnd();
    expectInBetween(hovered, mid, end, "drop");
    EXPECT_NE(describe(end), describe(hovered)) << "the written layout has no hover room";
    r.editor->finishMotionForTest();
    r.editor->runQueuedSyncForTest();
    EXPECT_EQ(describe(r.shapes()), describe(end));
    const auto view = r.view();
    for (const auto& cell : view.cells)
        if (std::find(cell.paramIds.begin(), cell.paramIds.end(), move.control) != cell.paramIds.end())
            EXPECT_EQ(cell.section, litSection) << "the control is in the lane the hover lit";
}

TEST(OnCardLaneChromeGlide, EscSendsTheChromeAndTheEdgeHomeOnTheSameFrames) {
    LaneRig r("Delay");
    const auto rest = r.shapes();
    Pointer p(*r.editor, "feedback");
    p.moveBy(towards(r, {"feedback", 0}));
    r.editor->finishMotionForTest();
    const auto hovered = r.shapes();
    r.editor->getOutlineForTest("feedback")->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    const auto [mid, end] = r.midAndEnd();
    expectInBetween(hovered, mid, end, "Esc");
    EXPECT_EQ(describe(end), describe(rest));
}

TEST(OnCardLaneChromeGlide, AltArrowsGlideTheChromeAndTheEdge) {
    LaneRig r("Delay");
    int widthChanges = 0;
    for (const int key : {juce::KeyPress::leftKey, juce::KeyPress::rightKey}) {
        const auto before = r.shapes();
        r.editor->getOutlineForTest("feedback")
            ->keyPressed(juce::KeyPress(key, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0));
        const auto [mid, end] = r.midAndEnd();
        expectInBetween(before, mid, end, key == juce::KeyPress::leftKey ? "Alt+Left" : "Alt+Right");
        widthChanges += before.at("card").getWidth() != end.at("card").getWidth() ? 1 : 0;
    }
    EXPECT_GT(widthChanges, 0);
}

TEST(OnCardLaneChromeGlide, ReduceMotionAndAnimationsOffLandAtOnce) {
    for (const bool off : {false, true}) {
        LaneRig r("Delay");
        if (off) // nothing on screen to animate, as with Animations Off
            r.editor->setForceAnimateForTest(false);
        else
            synth::ui::setReducedMotionForTest(true);
        const auto rest = r.shapes();
        Pointer p(*r.editor, "feedback");
        p.moveBy(towards(r, {"feedback", 0}));
        const auto hovered = r.shapes();
        EXPECT_NE(describe(hovered), describe(rest)) << off;
        EXPECT_FALSE(r.editor->isGlidingForTest()) << off;
        p.release();
        r.editor->runQueuedSyncForTest();
        EXPECT_FALSE(r.editor->isGlidingForTest()) << off;
        EXPECT_NE(describe(r.shapes()), describe(hovered)) << off << ": the written layout has no hover room";
        EXPECT_NE(describe(r.shapes()), describe(rest)) << off << ": the control moved";
        const auto written = r.shapes();
        r.editor->finishMotionForTest();
        r.editor->runQueuedSyncForTest();
        EXPECT_EQ(describe(r.shapes()), describe(written)) << off << ": it landed at once";
        ASSERT_TRUE(r.rig.canvas.undo.undo());
        r.editor->runQueuedSyncForTest();
        EXPECT_FALSE(r.editor->isGlidingForTest()) << off;
        EXPECT_EQ(describe(r.shapes()), describe(rest)) << off;
        synth::ui::setReducedMotionForTest(false);
    }
}

namespace {

/** Half the room a hovered lane is promised, written out so a room of 0 cannot pass. */
constexpr int kRoomFloor = 16;

/** Where `control` stands after a drop: its lane's plan section id and its order among that lane's cells. */
std::pair<juce::String, int> placeOf(const synth::CardBodyPlan& plan, const cb::LaneGridView& view,
                                     const juce::String& control) {
    for (const auto& cell : view.cells) {
        if (std::find(cell.paramIds.begin(), cell.paramIds.end(), control) == cell.paramIds.end())
            continue;
        int order = 0;
        for (const auto& other : view.cells)
            if (other.lane == cell.lane && &other != &cell &&
                (other.column < cell.column ||
                 (other.column == cell.column && other.packed.getCentreY() < cell.packed.getCentreY())))
                ++order;
        return {plan.sections[(size_t)cell.section].id, order};
    }
    return {{}, -1};
}

} // namespace

TEST(OnCardLaneHoverRoom, EveryForeignLaneHoveredIsDrawnWiderAndTheCommitKeepsItsArrangement) {
    int checked = 0;
    for (const auto& type : laneCardTypes()) {
        for (const auto& move : movesOf(type)) {
            LaneRig r(type);
            const auto what = type + " " + move.control + " into lane " + juce::String(move.lane);
            const auto otherId = r.rig.add(synth::AIStateMapper::createModule("Reverb"), 1500, 200);
            const auto otherBounds = r.rig.card(otherId)->getBounds();
            const auto restView = r.view();
            const auto restShapes = r.shapes();
            int ownLane = -1;
            for (const auto& cell : restView.cells)
                if (std::find(cell.paramIds.begin(), cell.paramIds.end(), move.control) != cell.paramIds.end())
                    ownLane = cell.lane;
            const auto& plan = r.card().getCardBody()->getPlan();
            std::pair<juce::String, int> previewPlace;
            {
                Pointer p(*r.editor, move.control);
                p.moveBy(towards(r, move));
                const int section = r.editor->getLaneDropSectionForTest();
                if (section < 0) {
                    p.release();
                    continue;
                }
                r.editor->finishMotionForTest();
                const int lit = r.editor->getLaneDrawnLaneForTest();
                ASSERT_GE(lit, 0) << what;
                ASSERT_LT(lit, (int)restView.slots.size()) << what;
                ASSERT_NE(lit, ownLane) << what << ": a foreign lane is lit";
                EXPECT_GE(r.editor->getLaneDrawnSlotForTest().getWidth(),
                          restView.slots[(size_t)lit].getWidth() + kRoomFloor)
                    << what << ": the lit lane is drawn wider than at rest";
                const auto hovered = r.shapes();
                const auto ownId = plan.sections[(size_t)restView.laneSections[(size_t)ownLane]].id + " title";
                if (restShapes.count(ownId) != 0 && hovered.count(ownId) != 0)
                    EXPECT_LE(hovered.at(ownId).getWidth(), restShapes.at(ownId).getWidth() + 1)
                        << what << ": the lane the control came from gets no room";
                EXPECT_FALSE(r.editor->getLaneChipForTest().containsAnyOf("0123456789"))
                    << what << ": chip \"" << r.editor->getLaneChipForTest() << "\"";
                EXPECT_EQ(r.rig.card(otherId)->getBounds(), otherBounds) << what << ": another card moved on hover";
                const auto preview = cb::previewLaneMove(
                    plan, move.control, section, r.editor->getLaneDropSlotForTest(), r.card().bodyGeometry().contentW);
                previewPlace = placeOf(plan, preview.view, move.control);
                p.release();
            }
            r.editor->finishMotionForTest();
            r.editor->runQueuedSyncForTest();
            EXPECT_EQ(r.rig.card(otherId)->getBounds(), otherBounds) << what << ": another card moved on drop";
            const auto written = placeOf(r.card().getCardBody()->getPlan(), r.view(), move.control);
            EXPECT_EQ(written.first, previewPlace.first) << what << ": same lane as the hover";
            EXPECT_EQ(written.second, previewPlace.second) << what << ": same place in it";
            ++checked;
        }
    }
    EXPECT_GT(checked, 20);
}

TEST(OnCardLaneHoverRoom, ABorderCrossedOnePixelAtATimeFlipsTheTargetOnce) {
    LaneRig r("Delay");
    const auto view = r.view();
    ASSERT_GE(view.slots.size(), 2u);
    for (int i = 0; i + 1 < (int)view.slots.size(); ++i) {
        const int border = view.slots[(size_t)i].getRight();
        // Past the few px the lit lane holds the drag beyond its rest edge, short of the next border.
        const int reach = 24;
        const int from = std::max(view.slots[(size_t)i].getX() + 1, border - reach);
        const int to = std::min(view.slots[(size_t)i + 1].getRight() - 1, border + reach);
        const auto& s = r.card().getCardBody()->getPlan().sections[(size_t)view.laneSections[(size_t)i]];
        const int y = s.cellTop + 4;
        for (const bool rightwards : {true, false}) {
            const auto what = "border " + juce::String(i) + (rightwards ? " rightwards" : " leftwards");
            Pointer p(*r.editor, "feedback");
            p.moveTo({rightwards ? from : to, y});
            int flips = 0;
            int last = r.editor->getLaneDropSectionForTest();
            for (int x = rightwards ? from : to; x >= from && x <= to; x += rightwards ? 1 : -1) {
                p.moveTo({x, y});
                r.editor->finishMotionForTest();
                const int section = r.editor->getLaneDropSectionForTest();
                if (section >= 0 && last >= 0 && section != last)
                    ++flips;
                if (section >= 0)
                    last = section;
                if (r.editor->getLaneDrawnLaneForTest() >= 0 && !r.editor->getLaneDrawnSlotForTest().isEmpty()) {
                    const auto slot = r.editor->getLaneDrawnSlotForTest();
                    // The one-pixel rule between two lanes belongs to the lane on either side of it.
                    EXPECT_TRUE(x >= slot.getX() - 1 && x <= slot.getRight())
                        << what << ": pointer " << x << " outside the lit lane " << slot.toString();
                }
            }
            EXPECT_EQ(flips, 1) << what << ": the target changes once, at the border";
            p.release();
            r.editor->finishMotionForTest();
            r.editor->runQueuedSyncForTest();
            while (r.rig.canvas.undo.undo()) {
            }
            r.editor->runQueuedSyncForTest();
        }
    }
}
