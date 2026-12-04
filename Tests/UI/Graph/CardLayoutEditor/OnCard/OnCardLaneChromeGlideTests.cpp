// OnCardLaneChromeGlideTests.cpp -- a lane card's titles, dividers, rules and edge move with its controls: every lane
// card, every control into every lane, has an in-between position on hover, drop, undo and redo, and lands at once
// under Reduce Motion and Animations Off. Bug kinds: motion-over-time, motion-out-of-step, preview-vs-commit.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardTestHelpers.h"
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
            // The drop lands where the preview drew it, unless the write also closed up the lane it left.
            r.editor->finishMotionForTest();
            r.editor->runQueuedSyncForTest();
            const auto dropped = r.shapes();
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
    r.editor->finishMotionForTest();
    r.editor->runQueuedSyncForTest();
    EXPECT_EQ(describe(r.shapes()), describe(hovered)) << "the release lands where the preview drew everything";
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
        EXPECT_EQ(describe(r.shapes()), describe(hovered)) << off;
        ASSERT_TRUE(r.rig.canvas.undo.undo());
        r.editor->runQueuedSyncForTest();
        EXPECT_FALSE(r.editor->isGlidingForTest()) << off;
        EXPECT_EQ(describe(r.shapes()), describe(rest)) << off;
        synth::ui::setReducedMotionForTest(false);
    }
}
