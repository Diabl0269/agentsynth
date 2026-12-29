// OnCardLiveWidthTests.cpp -- a drag of the card's right edge shows the card, its parts, its jacks and cables and the
// cards around it at each width while the button is held, and the release moves nothing
// (docs/layout/card-width-steps.md). The last test is the one guard over every gesture that changes a card's width: an
// edge drag, an arrow, a control dragged to another lane, a control added or removed, a preset. A new gesture gets its
// line there. Bug kinds: motion-out-of-step, preview-vs-commit, motion-over-time.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/CardWidthSteps.h"
#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"

using namespace oncard_test;
namespace cw = synth::cardwidth;

namespace {

bool strictlyBetween(int value, int a, int b) { return value > std::min(a, b) && value < std::max(a, b); }

/** A card in Edit Layout with a card right beside it and one below, a cable from it to the first, motion on. */
struct LiveRig {
    OnCardRig rig;
    NodeID id{}, right{}, below{};
    CardLayoutOnCardEditor* editor = nullptr;

    explicit LiveRig(const juce::String& type, bool motion = true) {
        id = rig.canvas.add(synth::AIStateMapper::createModule(type), 200, 200);
        rig.canvas.editor.updateComponents();
        const auto at = rig.card(id)->getBounds();
        right = rig.canvas.add(synth::AIStateMapper::createModule("Reverb"), at.getRight() + 20, 200);
        below = rig.canvas.add(synth::AIStateMapper::createModule("Delay"), 200, at.getBottom() + 20);
        rig.canvas.engine.getGraph().addConnection({{id, 0}, {right, 0}});
        rig.canvas.editor.updateComponents();
        synth::ui::setReducedMotionForTest(!motion);
        editor = rig.openOnCard(id);
        if (editor != nullptr)
            editor->setForceAnimateForTest(motion);
        glide().setForceAnimateForTest(motion);
    }

    ModuleComponent& card() { return *rig.card(id); }
    CardGlideAnimator& glide() { return rig.canvas.editor.getCardGlide(); }
    synth::ui::EdgeResizeHandle& handle() { return *editor->getWidthHandleForTest(); }

    void frame(float ms) {
        editor->stepGlideForTest(ms);
        if (glide().isLive())
            glide().applyTweenAt(ms / 160.0f);
    }
    void land() {
        editor->finishMotionForTest();
        glide().finish();
        editor->runQueuedSyncForTest();
    }

    /** Where the card is drawn: a gliding neighbour is drawn as a picture on its way. */
    juce::Rectangle<int> drawn(NodeID node) {
        const auto* c = rig.card(node);
        const auto moving = glide().currentRectFor(c);
        return moving.isEmpty() ? c->getBounds() : moving;
    }

    /** Every visible part of the card by a name that survives a rebuild, in canvas pixels. */
    std::map<juce::String, juce::Rectangle<int>> parts() {
        std::map<juce::String, juce::Rectangle<int>> out;
        std::map<juce::String, int> seen;
        for (auto* child : card().getChildren()) {
            const juce::String type = typeid(*child).name();
            const auto name = type + " #" + juce::String(seen[type]++);
            if (child->isVisible() && !child->getBounds().isEmpty())
                out[name] = child->getBounds() + card().getPosition();
        }
        return out;
    }

    juce::Point<float> cableStart() {
        for (const auto& cable : rig.canvas.editor.buildVisibleCables())
            if (cable.kind == graph_editor_types::VisibleCable::Kind::Direct)
                return cable.p1;
        return {};
    }

    /** Everything saved with the project that a preview could have touched. */
    juce::String model() {
        juce::String out = juce::JSON::toString(synth::AIStateMapper::graphToJSON(rig.canvas.engine.getGraph()));
        for (auto* node : rig.canvas.engine.getGraph().getNodes())
            for (const auto& property : node->properties)
                out << (int)node->nodeID.uid << property.name.toString() << "=" << property.value.toString() << "\n";
        return out;
    }

    juce::Point<float> pressAt;
    void press() {
        pressAt = handle().localPointToGlobal(handle().getLocalBounds().getCentre().toFloat());
        handle().mouseDown(mouse(0, juce::ModifierKeys::leftButtonModifier));
    }
    void pullTo(int screenDelta) { handle().mouseDrag(mouse(screenDelta, juce::ModifierKeys::leftButtonModifier)); }
    void release(int screenDelta) { handle().mouseUp(mouse(screenDelta, 0)); }

private:
    juce::MouseEvent mouse(int screenDelta, int mods) {
        const auto at = handle().getLocalPoint(nullptr, pressAt.translated((float)screenDelta, 0.0f));
        return cardbody_test::mouseAt(handle(), at, juce::ModifierKeys(mods));
    }
};

/** Fades run off screen and are stepped by hand while this lives. */
struct FadeGuard {
    FadeGuard() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~FadeGuard() {
        step(1.0f);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
    void step(float t) const {
        synth::ui::FadeVisibility::stepAllForTest(t);
        synth::ui::FadeAmount::stepAllForTest(t);
    }
};

const juce::StringArray kCards{"Delay", "Oscillator", "Filter", "LFO", "ADSR", "Chorus", "VCA"};

} // namespace

TEST(OnCardLiveWidth, EachStepOfAnEdgeDragGlidesEverythingWhileTheButtonIsHeldAndTheReleaseMovesNothing) {
    for (const auto& type : kCards) {
        SCOPED_TRACE(type);
        LiveRig w(type);
        ASSERT_NE(w.editor, nullptr);
        const auto modelBefore = w.model();
        const bool undoBefore = w.rig.canvas.undo.canUndo();
        const auto pressed = w.card().getBounds();
        w.press();
        int delta = 0;
        for (const double step : {1.5, 2.0, 2.5}) {
            if (cw::stepWidthPx(step) <= pressed.getWidth())
                continue;
            SCOPED_TRACE(step);
            const auto from = w.parts();
            const auto cardFrom = w.card().getBounds();
            const auto rightFrom = w.drawn(w.right), belowFrom = w.drawn(w.below);
            const auto cableFrom = w.cableStart();
            const int jackFrom = w.card().getPortCenter(0, false).x;
            delta = cw::stepWidthPx(step) - pressed.getWidth();
            w.pullTo(delta);
            ASSERT_TRUE(w.editor->isGlidingForTest()) << "the step is shown while the button is held";
            EXPECT_EQ(w.card().getWidth(), cardFrom.getWidth()) << "it starts from where it is drawn";
            w.frame(60.0f);
            const auto mid = w.parts();
            const auto cardMid = w.card().getBounds();
            const auto rightMid = w.drawn(w.right), belowMid = w.drawn(w.below);
            const auto cableMid = w.cableStart();
            const int jackMid = w.card().getPortCenter(0, false).x;
            w.land();
            const auto to = w.parts();
            EXPECT_EQ(w.card().getWidth(), cw::stepWidthPx(step)) << "at the new width before the release";
            EXPECT_TRUE(strictlyBetween(cardMid.getWidth(), cardFrom.getWidth(), w.card().getWidth()));
            for (const auto& [name, end] : to) {
                const auto a = from.find(name), m = mid.find(name);
                if (a == from.end() || m == mid.end())
                    continue;
                if (std::abs(a->second.getX() - end.getX()) > 8)
                    EXPECT_TRUE(strictlyBetween(m->second.getX(), a->second.getX(), end.getX())) << name;
                if (std::abs(a->second.getY() - end.getY()) > 8)
                    EXPECT_TRUE(strictlyBetween(m->second.getY(), a->second.getY(), end.getY())) << name;
                if (std::abs(a->second.getWidth() - end.getWidth()) > 8)
                    EXPECT_TRUE(strictlyBetween(m->second.getWidth(), a->second.getWidth(), end.getWidth())) << name;
            }
            EXPECT_TRUE(strictlyBetween(jackMid, jackFrom, w.card().getPortCenter(0, false).x)) << "the output jack";
            EXPECT_TRUE(strictlyBetween((int)cableMid.x, (int)cableFrom.x, (int)w.cableStart().x)) << "its cable";
            EXPECT_FALSE(w.card().getBounds().intersects(w.drawn(w.right)))
                << "the next card is clear of it before the release";
            if (rightFrom != w.drawn(w.right))
                EXPECT_TRUE(rightMid != rightFrom && rightMid != w.drawn(w.right)) << "the next card glides";
            if (belowFrom != w.drawn(w.below))
                EXPECT_TRUE(belowMid != belowFrom && belowMid != w.drawn(w.below)) << "the card below glides";
            EXPECT_EQ(w.model(), modelBefore) << "a preview writes nothing";
            EXPECT_EQ(w.rig.canvas.undo.canUndo(), undoBefore);
        }
        ASSERT_GT(delta, 0) << "the card has no wider step";
        const auto shown = w.parts();
        const auto cardShown = w.card().getBounds();
        const auto rightShown = w.drawn(w.right), belowShown = w.drawn(w.below);
        w.release(delta);
        EXPECT_FALSE(w.editor->isGlidingForTest()) << "nothing is left to move";
        EXPECT_FALSE(w.glide().isLive());
        w.editor->runQueuedSyncForTest();
        EXPECT_EQ(w.card().getBounds(), cardShown);
        EXPECT_EQ(w.drawn(w.right), rightShown);
        EXPECT_EQ(w.drawn(w.below), belowShown);
        EXPECT_EQ(w.parts(), shown) << "the release draws what was shown";
        w.land();
        EXPECT_EQ(w.drawn(w.right), rightShown) << "and it is where they stay";
        EXPECT_EQ(w.drawn(w.below), belowShown);

        w.rig.canvas.undo.undo();
        w.land();
        EXPECT_EQ(w.card().getBounds(), pressed) << "one undo step";
        EXPECT_EQ(w.model(), modelBefore);
    }
}

// A card that shows a picture (the Filter's response, the LFO's wave) noted its new size while it was being rebuilt, so
// the write took the neighbour under it for one that had been there all along and left it covered.
TEST(OnCardLiveWidth, TheWriteMovesTheNeighbourEveryTimeAlsoAfterAnUndo) {
    for (const auto& type : kCards) {
        SCOPED_TRACE(type);
        LiveRig w(type);
        ASSERT_NE(w.editor, nullptr);
        for (int round = 0; round < 2; ++round) {
            SCOPED_TRACE(round);
            const auto narrow = w.card().getWidth();
            for (int i = 0; i < 3; ++i)
                w.handle().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
            w.land();
            ASSERT_GT(w.card().getWidth(), narrow);
            EXPECT_FALSE(w.card().getBounds().intersects(w.rig.card(w.right)->getBounds()));
            EXPECT_FALSE(w.card().getBounds().intersects(w.rig.card(w.below)->getBounds()));
            while (w.card().getWidth() > narrow && w.rig.canvas.undo.undo())
                w.land();
            ASSERT_EQ(w.card().getWidth(), narrow);
        }
    }
}

// Let go part-way through a step, everything goes on from where it is drawn.
TEST(OnCardLiveWidth, AReleasePartWayThroughAStepGoesOnFromWhereEverythingIsDrawn) {
    LiveRig w("Delay");
    ASSERT_NE(w.editor, nullptr);
    const int delta = 560 - w.card().getWidth();
    w.press();
    w.pullTo(delta);
    w.frame(50.0f);
    const auto cardMid = w.card().getBounds();
    const auto rightMid = w.drawn(w.right);
    ASSERT_LT(cardMid.getWidth(), 560);
    w.release(delta);
    EXPECT_TRUE(w.editor->isGlidingForTest());
    EXPECT_EQ(w.card().getWidth(), cardMid.getWidth()) << "no jump at the release";
    EXPECT_LE(std::abs(w.drawn(w.right).getX() - rightMid.getX()), 1);
    w.land();
    EXPECT_EQ(w.card().getWidth(), 560);
    EXPECT_FALSE(w.card().getBounds().intersects(w.drawn(w.right)));
}

TEST(OnCardLiveWidth, EscapeWhileTheEdgeIsHeldPutsEverythingBackAndEditLayoutGoesOn) {
    for (const auto& type : kCards)
        for (const bool partWay : {false, true}) {
            SCOPED_TRACE(type + (partWay ? " part-way" : " landed"));
            LiveRig w(type);
            ASSERT_NE(w.editor, nullptr);
            const auto partsBefore = w.parts();
            const auto cardBefore = w.card().getBounds();
            const auto rightBefore = w.drawn(w.right), belowBefore = w.drawn(w.below);
            const auto modelBefore = w.model();
            const int delta = 700 - cardBefore.getWidth();
            w.press();
            w.pullTo(delta / 2);
            w.pullTo(delta);
            w.frame(60.0f);
            if (!partWay)
                w.land();
            const int shown = w.card().getWidth();
            ASSERT_GT(shown, cardBefore.getWidth());
            EXPECT_TRUE(w.editor->sendEscapeToDragForTest());
            EXPECT_EQ(w.card().getWidth(), shown) << "it glides back";
            w.frame(60.0f);
            EXPECT_TRUE(strictlyBetween(w.card().getWidth(), cardBefore.getWidth(), shown));
            w.pullTo(delta + 40); // the rest of the gesture does nothing
            w.release(delta + 40);
            w.land();
            EXPECT_EQ(w.card().getBounds(), cardBefore);
            EXPECT_EQ(w.parts(), partsBefore);
            EXPECT_EQ(w.drawn(w.right), rightBefore);
            EXPECT_EQ(w.drawn(w.below), belowBefore);
            EXPECT_EQ(w.model(), modelBefore);
            EXPECT_FALSE(w.editor->isClosed()) << "only the drag was cancelled";
        }
}

// A key goes to the focused control and up through its parents before any listener on the window hears it, so with the
// keys anywhere in the session Esc has to end the drag there, not the session.
TEST(OnCardLiveWidth, EscapeFromAnyFocusedStopOfTheSessionEndsOnlyTheHeldEdge) {
    LiveRig w("Filter");
    ASSERT_NE(w.editor, nullptr);
    const auto cardBefore = w.card().getBounds();
    const int stops = [&] {
        int count = 0;
        for (auto* stop : w.editor->createKeyboardFocusTraverser()->getAllComponents(w.editor))
            count += stop->getWantsKeyboardFocus() ? 1 : 0;
        return count;
    }();
    ASSERT_GT(stops, 3);
    for (int index = 0; index < stops; ++index) {
        juce::Component* focused = nullptr;
        int at = 0;
        for (auto* stop : w.editor->createKeyboardFocusTraverser()->getAllComponents(w.editor))
            if (stop->getWantsKeyboardFocus() && at++ == index)
                focused = stop;
        ASSERT_NE(focused, nullptr);
        SCOPED_TRACE(focused->getTitle() + " / " + focused->getName());
        w.press();
        w.pullTo(700 - cardBefore.getWidth());
        w.land();
        ASSERT_GT(w.card().getWidth(), cardBefore.getWidth());
        bool handled = false;
        for (auto* c = focused; c != nullptr && !handled; c = c->getParentComponent())
            handled = c->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        EXPECT_TRUE(handled);
        ASSERT_FALSE(w.editor->isClosed()) << "Esc closed Edit Layout";
        w.release(700 - cardBefore.getWidth());
        w.land();
        EXPECT_EQ(w.card().getBounds(), cardBefore);
    }
}

// The tag naming the width and the lit edge went away in the frame of the release.
TEST(OnCardLiveWidth, TheWidthTagAndTheLitEdgeFadeInAndOut) {
    enum class End { Release, Escape, StrayClick, Cancel };
    for (const auto end : {End::Release, End::Escape, End::StrayClick, End::Cancel}) {
        SCOPED_TRACE((int)end);
        LiveRig w("Delay");
        ASSERT_NE(w.editor, nullptr);
        const FadeGuard fades;
        auto* tag = w.editor->findChildWithID("cardWidthTag");
        ASSERT_NE(tag, nullptr);
        w.press();
        EXPECT_TRUE(tag->isVisible());
        EXPECT_LT(tag->getAlpha(), 0.1f) << "it fades in";
        EXPECT_LT(w.handle().litAmount(), 0.1f);
        fades.step(1.0f);
        EXPECT_FLOAT_EQ(tag->getAlpha(), 1.0f);
        EXPECT_FLOAT_EQ(w.handle().litAmount(), 1.0f);
        const int delta = end == End::StrayClick ? 0 : 420 - w.card().getWidth();
        if (delta != 0) {
            w.pullTo(delta);
            w.land();
        }
        if (end == End::Escape)
            ASSERT_TRUE(w.editor->sendEscapeToDragForTest());
        else if (end == End::Cancel)
            w.editor->cancel();
        else
            w.release(delta);
        EXPECT_TRUE(tag->isVisible()) << "still there in the frame of the end";
        EXPECT_GT(tag->getAlpha(), 0.9f);
        EXPECT_GT(w.handle().litAmount(), 0.9f);
        fades.step(0.5f);
        EXPECT_NEAR(tag->getAlpha(), 0.5f, 0.05f);
        EXPECT_NEAR(w.handle().litAmount(), 0.5f, 0.05f);
        fades.step(1.0f);
        EXPECT_FALSE(tag->isVisible());
        EXPECT_FLOAT_EQ(w.handle().litAmount(), 0.0f);
    }
}

// The tag covered the header's buttons, half a pencil showing under it.
TEST(OnCardLiveWidth, TheWidthTagHidesNoHeaderButton) {
    for (const auto& type : kCards) {
        SCOPED_TRACE(type);
        LiveRig w(type);
        ASSERT_NE(w.editor, nullptr);
        auto* tag = w.editor->findChildWithID("cardWidthTag");
        ASSERT_NE(tag, nullptr);
        w.press();
        w.pullTo(700 - w.card().getWidth());
        w.land();
        ASSERT_TRUE(tag->isVisible());
        const auto at = w.card().getLocalArea(tag, tag->getLocalBounds());
        EXPECT_TRUE(w.card().getLocalBounds().contains(at));
        for (auto* child : w.card().getChildren())
            if (dynamic_cast<juce::Button*>(child) != nullptr && child->isVisible())
                EXPECT_FALSE(child->getBounds().intersects(at)) << child->getTitle();
        w.release(700 - w.card().getWidth());
    }
}

// A press let go where it was left the drag running: its tag stayed and the next Esc went to it.
TEST(OnCardLiveWidth, APressLetGoWithoutMovingEndsTheDrag) {
    LiveRig w("Delay");
    ASSERT_NE(w.editor, nullptr);
    const auto modelBefore = w.model();
    w.press();
    ASSERT_GT(w.editor->getWidthDragStepForTest(), 0.0);
    w.release(0);
    EXPECT_EQ(w.editor->getWidthDragStepForTest(), 0.0);
    EXPECT_FALSE(w.editor->sendEscapeToDragForTest());
    EXPECT_EQ(w.model(), modelBefore);
}

TEST(OnCardLiveWidth, ReduceMotionShowsEachStepAtOnce) {
    LiveRig w("Delay", /*motion*/ false);
    ASSERT_NE(w.editor, nullptr);
    const int delta = 560 - w.card().getWidth();
    w.press();
    w.pullTo(delta);
    EXPECT_FALSE(w.editor->isGlidingForTest());
    EXPECT_EQ(w.card().getWidth(), 560);
    EXPECT_FALSE(w.card().getBounds().intersects(w.drawn(w.right)));
    w.release(delta);
    EXPECT_EQ(w.card().getWidth(), 560);
}

// ---- The guard over every gesture ------------------------------------------------------------------------

namespace {

struct Gesture {
    const char* name;
    const char* card;
    std::function<void(LiveRig&)> run; // ends with the gesture shown or written, its glide just begun
};

/** The control of a lane card and the drag that takes it into a lane which makes the card wider. */
std::optional<std::pair<juce::String, juce::Point<int>>> wideningMove(LiveRig& w) {
    const auto& plan = w.card().getCardBody()->getPlan();
    const int content = w.card().bodyGeometry().contentW;
    const auto view = synth::cardbody::laneGridView(plan, content);
    for (const auto& cell : view.cells)
        for (int to = 0; to < (int)view.slots.size(); ++to)
            if (to != cell.lane && !cell.paramIds.empty() && w.editor->getOutlineForTest(cell.paramIds[0]) != nullptr &&
                synth::cardbody::previewLaneMove(plan, cell.paramIds[0], view.laneSections[(size_t)to], 0, content)
                    .widens) {
                const auto& section = plan.sections[(size_t)view.laneSections[(size_t)to]];
                return std::pair{cell.paramIds[0],
                                 juce::Point<int>(view.slots[(size_t)to].getCentreX(), section.cellTop + 4) -
                                     w.editor->getCellRectForTest(cell.paramIds[0]).getCentre()};
            }
    return std::nullopt;
}

void dropIntoAnotherLane(LiveRig& w) {
    const auto move = wideningMove(w);
    ASSERT_TRUE(move.has_value());
    Pointer p(*w.editor, move->first);
    p.moveBy(move->second);
    w.land();
    p.release();
    w.land();
}

void pressDelete(LiveRig& w, const juce::String& key) {
    auto* outline = w.editor->getOutlineForTest(key);
    ASSERT_NE(outline, nullptr) << key;
    outline->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
}

/** A Filter as wide as it is only for the control `moved` names. The whole Filter needs more than one column even
 *  without its Cutoff, so removing that alone rightly leaves the card on its step: Resonance and Key Track go first. */
void widenForOneControl(LiveRig& w, juce::String& moved) {
    for (const auto* key : {"resonance", "keyTrack"}) {
        pressDelete(w, key);
        w.land();
    }
    const auto move = wideningMove(w);
    ASSERT_TRUE(move.has_value());
    moved = move->first;
    dropIntoAnotherLane(w);
    ASSERT_EQ(w.card().getWidth(), cw::stepWidthPx(1.5));
}

} // namespace

TEST(OnCardLiveWidth, EveryGestureThatChangesTheCardsWidthGlidesItsEdge) {
    const Gesture gestures[] = {
        {"edge drag", "Delay",
         [](LiveRig& w) {
             w.press();
             w.pullTo(560 - w.card().getWidth());
         }},
        {"arrow on the edge", "Delay",
         [](LiveRig& w) { w.handle().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)); }},
        {"Return on the edge", "Delay",
         [](LiveRig& w) {
             w.handle().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
             w.land();
             w.handle().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
         }},
        {"control drag", "Filter",
         [](LiveRig& w) {
             const auto move = wideningMove(w);
             ASSERT_TRUE(move.has_value());
             Pointer p(*w.editor, move->first);
             p.moveBy(move->second); // still held
         }},
        {"undo of a control drag", "Filter",
         [](LiveRig& w) {
             dropIntoAnotherLane(w);
             w.rig.canvas.undo.undo();
             w.editor->runQueuedSyncForTest();
         }},
        {"remove", "Filter",
         [](LiveRig& w) {
             juce::String moved;
             widenForOneControl(w, moved);
             ASSERT_FALSE(moved.isEmpty());
             pressDelete(w, moved);
             w.editor->finishShrinkForTest(); // its picture shrinks first, then the write
         }},
        {"undo of a remove", "Filter",
         [](LiveRig& w) {
             juce::String moved;
             widenForOneControl(w, moved);
             ASSERT_FALSE(moved.isEmpty());
             pressDelete(w, moved);
             w.land();
             w.rig.canvas.undo.undo();
             w.editor->runQueuedSyncForTest();
         }},
        {"add", "Filter",
         [](LiveRig& w) {
             juce::String moved;
             widenForOneControl(w, moved);
             ASSERT_FALSE(moved.isEmpty());
             pressDelete(w, moved);
             w.land();
             w.editor->getAddButtonForTest().onClick();
             ASSERT_NE(w.editor->getAddPanelForTest(), nullptr);
             auto* row = w.editor->getAddPanelForTest()->getRowForTest(moved);
             ASSERT_NE(row, nullptr);
             row->onPick();
         }},
        {"preset", "Delay",
         [](LiveRig& w) {
             w.handle().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
             w.handle().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
             w.land();
             w.editor->savePresetForTest("Wide");
             w.handle().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
             w.land();
             const auto menu = w.editor->buildPresetMenuForTest();
             const auto* item = cardbody_test::menuItem(menu, "Wide");
             ASSERT_NE(item, nullptr);
             item->action();
         }},
    };
    for (const auto& gesture : gestures) {
        SCOPED_TRACE(gesture.name);
        LiveRig w(gesture.card);
        ASSERT_NE(w.editor, nullptr);
        gesture.run(w);
        if (HasFatalFailure())
            return;
        const auto cardFrom = w.card().getBounds();
        const auto rightFrom = w.drawn(w.right);
        ASSERT_TRUE(w.editor->isGlidingForTest());
        w.frame(60.0f);
        const auto cardMid = w.card().getBounds();
        const auto rightMid = w.drawn(w.right);
        w.land();
        const auto cardTo = w.card().getBounds();
        ASSERT_NE(cardFrom.getWidth(), cardTo.getWidth()) << "the gesture was to change the width";
        EXPECT_TRUE(strictlyBetween(cardMid.getWidth(), cardFrom.getWidth(), cardTo.getWidth()));
        if (const auto rightTo = w.drawn(w.right); rightTo != rightFrom)
            EXPECT_TRUE(rightMid != rightFrom && rightMid != rightTo) << "the next card glides in step";
        EXPECT_FALSE(cardTo.intersects(w.drawn(w.right)));
    }
}
