// MacroFaceMotionTests.cpp
//
// Moving things on a macro's face in Edit Layout with real mouse and key events: the right edge shows the face and the
// cards around it at each width while it is held, and a control takes a place among the others by drag or arrow.
// docs/layout/card-width-steps.md, docs/macros/custom-module-design.md.

#include "../UI/Graph/CardLayoutEditor/OnCard/OnCardTestHelpers.h"
#include "MacroFaceRig.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include <algorithm>
#include <functional>
#include <map>
#include <tuple>

using namespace macro_face_test;

namespace {

bool strictlyBetween(int value, int a, int b) { return value > std::min(a, b) && value < std::max(a, b); }

bool near(juce::Rectangle<float> a, juce::Rectangle<float> b, float by) {
    return std::abs(a.getX() - b.getX()) <= by && std::abs(a.getY() - b.getY()) <= by &&
           std::abs(a.getRight() - b.getRight()) <= by && std::abs(a.getBottom() - b.getBottom()) <= by;
}

const NodeID kReverbNode{8};
const NodeID kDelayNode{9};

/** The Wobble Bass face in Edit Layout with motion on. */
struct MotionRig {
    FaceRig rig{kWobbleBass, {}, /*reducedMotion*/ false};
    CardLayoutOnCardEditor* editor = nullptr;

    explicit MotionRig(bool saved) {
        glide().setForceAnimateForTest(true);
        editor = rig.open();
        if (editor == nullptr)
            return;
        editor->setForceAnimateForTest(true);
        land();
        if (saved) { // a face the project already holds
            editor->done();
            glide().finish();
            editor = rig.open();
            editor->setForceAnimateForTest(true);
            land();
        }
    }
    ~MotionRig() { glide().finish(); }

    CardGlideAnimator& glide() { return rig.editor.getCardGlide(); }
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
    ModuleComponent* module(NodeID id) {
        for (auto* c : rig.editor.getModuleComponents())
            if (c->getNodeId() == id)
                return c;
        return nullptr;
    }
    juce::Rectangle<int> drawn(NodeID id) {
        auto* c = module(id);
        const auto moving = glide().currentRectFor(c);
        return moving.isEmpty() ? c->getBounds() : moving;
    }
    std::vector<juce::Rectangle<int>> parts() {
        std::vector<juce::Rectangle<int>> out;
        for (auto* child : rig.card()->getChildren())
            if (child->isVisible() && !child->getBounds().isEmpty())
                out.push_back(child->getBounds());
        // By place: a rebuilt face adds its controls after the Poly pill it kept.
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            return std::make_tuple(a.getY(), a.getX(), a.getWidth(), a.getHeight()) <
                   std::make_tuple(b.getY(), b.getX(), b.getWidth(), b.getHeight());
        });
        return out;
    }
    juce::String model() {
        juce::String out = juce::JSON::toString(rig.editor.getMacros().toVar());
        for (auto* node : rig.engine.getGraph().getNodes())
            out << (int)node->nodeID.uid << ":" << node->properties["x"].toString() << ","
                << node->properties["y"].toString() << "\n";
        return out;
    }

    juce::Point<float> pressAt;
    void press() {
        pressAt = handle().localPointToGlobal(handle().getLocalBounds().getCentre().toFloat());
        handle().mouseDown(mouse(0, juce::ModifierKeys::leftButtonModifier));
    }
    void pullTo(int delta) { handle().mouseDrag(mouse(delta, juce::ModifierKeys::leftButtonModifier)); }
    void release(int delta) { handle().mouseUp(mouse(delta, 0)); }

    /** Each control's drawn outline, on the canvas. */
    std::map<juce::String, juce::Rectangle<float>> outlines() {
        std::map<juce::String, juce::Rectangle<float>> out;
        for (const auto& key : rig.drawn())
            if (auto* outline = editor->getOutlineForTest(key))
                out[key] = outline->getOutlineArea() + (outline->getPosition() + editor->getPosition()).toFloat();
        return out;
    }
    /** Each outlined control's own bounds, on the canvas. */
    std::map<juce::String, juce::Rectangle<int>> widgets() {
        std::map<juce::String, juce::Rectangle<int>> out;
        for (const auto& item : rig.card()->getCardBody()->getPlan().items)
            if (item.shown && item.param != nullptr && item.widget != nullptr && item.widget->isVisible() &&
                editor->getOutlineForTest(item.key()) != nullptr)
                out[item.key()] = item.widget->getBounds() + rig.card()->getPosition();
        return out;
    }

    /** The face's controls in order, group by group: "|" ends a group. The Rate counts once. */
    juce::String order() {
        juce::StringArray out;
        const auto& plan = rig.card()->getCardBody()->getPlan();
        for (const auto& section : plan.sections) {
            for (int i : section.items)
                if (const auto& item = plan.items[(size_t)i]; item.shown && !item.sync)
                    out.add(item.captionText());
            out.add("|");
        }
        return out.joinIntoString(" ");
    }

private:
    juce::MouseEvent mouse(int delta, int mods) {
        return cardbody_test::mouseAt(handle(), handle().getLocalPoint(nullptr, pressAt.translated((float)delta, 0.0f)),
                                      juce::ModifierKeys(mods));
    }
};

const juce::String kResonance = FaceRig::key(kFilter, "resonance");
const juce::String kCoarse = FaceRig::key(kOsc, "coarse");

} // namespace

TEST(MacroFaceMotion, TheEdgeShowsEachWidthWhileHeldAndTheReleaseMovesNothing) {
    for (const bool saved : {false, true}) {
        SCOPED_TRACE(saved ? "a saved face" : "the suggested face");
        MotionRig w(saved);
        ASSERT_NE(w.editor, nullptr);
        const auto opened = w.rig.card()->getBounds();
        ASSERT_EQ(opened.getWidth(), 560);
        const auto modelBefore = w.model();
        const bool undoBefore = w.rig.undo.canUndo();
        const auto reverbHome = w.drawn(kReverbNode), delayHome = w.drawn(kDelayNode);
        w.press();
        int delta = 0;
        for (const int width : {700, 420, 280, 420, 700}) {
            SCOPED_TRACE(width);
            const auto cardFrom = w.rig.card()->getBounds();
            const auto partsFrom = w.parts();
            const auto reverbFrom = w.drawn(kReverbNode), delayFrom = w.drawn(kDelayNode);
            delta = width - 560;
            w.pullTo(delta);
            ASSERT_TRUE(w.editor->isGlidingForTest());
            EXPECT_EQ(w.rig.card()->getBounds(), cardFrom);
            w.frame(60.0f);
            const auto cardMid = w.rig.card()->getBounds();
            const auto partsMid = w.parts();
            const auto reverbMid = w.drawn(kReverbNode), delayMid = w.drawn(kDelayNode);
            w.land();
            const auto cardTo = w.rig.card()->getBounds();
            EXPECT_EQ(cardTo.getWidth(), width) << "at its new width before the release";
            EXPECT_TRUE(strictlyBetween(cardMid.getWidth(), cardFrom.getWidth(), width));
            EXPECT_NE(partsMid, partsFrom);
            EXPECT_NE(partsMid, w.parts()) << "the controls are on their way with it";
            if (reverbFrom != w.drawn(kReverbNode))
                EXPECT_TRUE(reverbMid != reverbFrom && reverbMid != w.drawn(kReverbNode));
            if (delayFrom != w.drawn(kDelayNode))
                EXPECT_TRUE(delayMid != delayFrom && delayMid != w.drawn(kDelayNode));
            EXPECT_FALSE(cardTo.intersects(w.drawn(kReverbNode)));
            EXPECT_FALSE(cardTo.intersects(w.drawn(kDelayNode)));
            EXPECT_EQ(w.model(), modelBefore);
            EXPECT_EQ(w.rig.undo.canUndo(), undoBefore);
        }
        EXPECT_NE(w.drawn(kReverbNode), reverbHome) << "the wider face pushes its neighbour";
        const auto shown = w.parts();
        const auto cardShown = w.rig.card()->getBounds();
        const auto reverbShown = w.drawn(kReverbNode), delayShown = w.drawn(kDelayNode);
        w.release(delta);
        EXPECT_FALSE(w.editor->isGlidingForTest());
        EXPECT_FALSE(w.glide().isLive());
        w.editor->runQueuedSyncForTest();
        EXPECT_EQ(w.rig.card()->getBounds(), cardShown);
        EXPECT_EQ(w.parts(), shown);
        EXPECT_EQ(w.drawn(kReverbNode), reverbShown);
        EXPECT_EQ(w.drawn(kDelayNode), delayShown);
        EXPECT_EQ(w.rig.macro().face->widthStep, 2.5);

        ASSERT_TRUE(w.rig.undoOnce());
        w.land();
        EXPECT_EQ(w.rig.card()->getBounds(), opened) << "one undo step";
        EXPECT_EQ(w.model(), modelBefore);
        EXPECT_EQ(w.drawn(kReverbNode), reverbHome);
        EXPECT_EQ(w.drawn(kDelayNode), delayHome);
    }
}

// The output jack was placed by the saved width, so it stood in the middle of a wider card and vanished off a narrower
// one until the release.
TEST(MacroFaceMotion, TheOutputJackAndItsCableStayOnTheEdgeInEveryFrameOfADrag) {
    for (const bool saved : {false, true}) {
        SCOPED_TRACE(saved ? "a saved face" : "the suggested face");
        MotionRig w(saved);
        ASSERT_NE(w.editor, nullptr);
        auto& controller = w.rig.editor.getMacroController();
        const auto fromEdge = [&] {
            std::vector<int> out;
            for (const auto& port : controller.macroCardPortLayout(w.rig.macroId))
                out.push_back(port.isInput ? port.jackPos.x : w.rig.card()->getWidth() - port.jackPos.x);
            return out;
        };
        const auto cableFromEdge = [&] {
            for (const auto& cable : w.rig.editor.buildVisibleCables())
                if (cable.destNodeId == kReverbNode.uid)
                    return w.rig.card()->getRight() - juce::roundToInt(cable.p1.x);
            return -1000;
        };
        const auto atRest = fromEdge();
        const int cableAtRest = cableFromEdge();
        ASSERT_GE(atRest.size(), 2u);
        ASSERT_NE(cableAtRest, -1000);
        w.press();
        for (const int width : {700, 420, 280, 560}) {
            SCOPED_TRACE(width);
            w.pullTo(width - 560);
            for (const float ms : {0.0f, 40.0f, 110.0f}) {
                w.frame(ms);
                EXPECT_EQ(fromEdge(), atRest);
                EXPECT_EQ(cableFromEdge(), cableAtRest);
            }
            w.land();
            EXPECT_EQ(fromEdge(), atRest);
            EXPECT_EQ(cableFromEdge(), cableAtRest);
            auto* tag = w.editor->findChildWithID("cardWidthTag");
            ASSERT_NE(tag, nullptr);
            const auto tagAt = w.rig.card()->getLocalArea(tag, tag->getLocalBounds());
            EXPECT_LE(tagAt.getBottom(), w.rig.card()->titleStrip()) << "the width tag stays on the title strip";
            EXPECT_LE((float)tagAt.getRight(), w.rig.card()->getToggleBadgeBoundsForTest(false).getX());
            EXPECT_FALSE(tagAt.intersects(w.rig.card()->getEditButton()->getBounds()));
            for (const auto& port : controller.macroCardPortLayout(w.rig.macroId))
                EXPECT_LE(tagAt.getBottom(), port.jackPos.y - 7) << "and clears the jack's dot";
        }
        w.release(0);
    }
}

TEST(MacroFaceMotion, EscapeWhileTheEdgeIsHeldPutsTheFaceAndItsNeighboursBack) {
    for (const bool saved : {false, true}) {
        MotionRig w(saved);
        ASSERT_NE(w.editor, nullptr);
        const auto cardBefore = w.rig.card()->getBounds();
        const auto partsBefore = w.parts();
        const auto reverbBefore = w.drawn(kReverbNode), delayBefore = w.drawn(kDelayNode);
        const auto modelBefore = w.model();
        w.press();
        w.pullTo(140);
        w.frame(60.0f);
        ASSERT_TRUE(w.editor->sendEscapeToDragForTest());
        w.release(140);
        w.land();
        EXPECT_EQ(w.rig.card()->getBounds(), cardBefore);
        EXPECT_EQ(w.parts(), partsBefore);
        EXPECT_EQ(w.drawn(kReverbNode), reverbBefore);
        EXPECT_EQ(w.drawn(kDelayNode), delayBefore);
        EXPECT_EQ(w.model(), modelBefore);
        EXPECT_NE(w.rig.onCard(), nullptr) << "Edit Layout goes on";
    }
}

// Cancel put the plain card back at once while the dashed outlines of the suggested controls faded out round nothing,
// with the frame and "+ Add control" already at the plain card's size over a card still shrinking to it.
TEST(MacroFaceMotion, CancelLeavesNoOutlineWithoutItsControlInAnyFrame) {
    enum class Case { Suggestion, MovedControl, Untouched };
    for (const auto which : {Case::Suggestion, Case::MovedControl, Case::Untouched}) {
        SCOPED_TRACE((int)which);
        MotionRig w(which != Case::Suggestion);
        ASSERT_NE(w.editor, nullptr);
        if (which == Case::MovedControl) {
            ASSERT_TRUE(w.rig.press(kResonance, juce::KeyPress::leftKey));
            w.land();
        }
        const auto keys = w.rig.drawn();
        ASSERT_GE(keys.size(), 3);
        const auto opened = w.rig.card()->getBounds();
        juce::Component::SafePointer<CardLayoutOnCardEditor> closing(w.editor);
        w.editor->cancel();
        for (float ms = 0.0f; ms < 170.0f; ms += 10.0f) {
            SCOPED_TRACE(ms);
            ASSERT_NE(closing.getComponent(), nullptr);
            if (w.glide().isLive())
                w.glide().applyTweenAt(std::min(1.0f, ms / 160.0f));
            closing->stepFadeForTest(ms);
            int shown = 0;
            for (const auto& key : keys)
                if (const auto* outline = closing->getOutlineForTest(key); outline != nullptr && outline->isVisible())
                    ++shown;
            if (which == Case::Untouched)
                EXPECT_GT(shown, 0) << "a card that is as it was fades out with its outlines on their controls";
            else
                EXPECT_EQ(shown, 0) << "an outline with no control under it";
            const auto moving = w.glide().currentRectFor(w.rig.card());
            const auto card = moving.isEmpty() ? w.rig.card()->getBounds() : moving;
            if (which == Case::Suggestion && ms == 0.0f)
                EXPECT_EQ(card, opened) << "the card starts to shrink from its suggested size";
            const auto frame = closing->getBounds()
                                   .withTrimmedTop(CardLayoutOnCardEditor::kTabRoom)
                                   .withTrimmedBottom(CardLayoutOnCardEditor::kAddStripHeight);
            EXPECT_EQ(frame, card) << "the frame is on the card as drawn";
        }
    }
}

// The suggested face opens wider than the plain card, over its neighbour; the neighbour makes room and Cancel gives
// the room back with nothing to undo.
TEST(MacroFaceMotion, CancelOnASuggestionPutsTheNeighboursBack) {
    FaceRig plain(kWobbleBass, {}, true);
    const auto at = [](FaceRig& rig, NodeID id) {
        for (auto* c : rig.editor.getModuleComponents())
            if (c->getNodeId() == id)
                return c->getBounds();
        return juce::Rectangle<int>();
    };
    const auto reverb = at(plain, kReverbNode), delay = at(plain, kDelayNode);
    auto* open = plain.open();
    ASSERT_NE(open, nullptr);
    EXPECT_FALSE(plain.card()->getBounds().intersects(at(plain, kReverbNode)));
    EXPECT_FALSE(plain.card()->getBounds().intersects(at(plain, kDelayNode)));
    open->cancel();
    EXPECT_EQ(at(plain, kReverbNode), reverb);
    EXPECT_EQ(at(plain, kDelayNode), delay);
    EXPECT_FALSE(plain.undo.canUndo());
}

TEST(MacroFaceMotion, TheSwitchGlidesEveryControlFromColumnsToRows) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto from = w.parts();
    const auto cardFrom = w.rig.card()->getBounds();
    auto& arrange = w.editor->getEditBarForTest().getArrangeSwitch();
    arrange.setFillGlideOffScreenForTest(true);
    EXPECT_FLOAT_EQ(arrange.getFillPosition(), 1.0f);
    ASSERT_TRUE(arrange.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    ASSERT_TRUE(w.editor->isGlidingForTest());
    arrange.stepFillGlideForTest(40.0);
    EXPECT_GT(arrange.getFillPosition(), 0.0f) << "the lit side slides over with the controls";
    EXPECT_LT(arrange.getFillPosition(), 1.0f);
    w.frame(60.0f);
    const auto mid = w.parts();
    const auto cardMid = w.rig.card()->getBounds();
    w.land();
    EXPECT_NE(mid, from);
    EXPECT_NE(mid, w.parts());
    const auto cardTo = w.rig.card()->getBounds();
    ASSERT_NE(cardTo.getHeight(), cardFrom.getHeight());
    EXPECT_TRUE(strictlyBetween(cardMid.getHeight(), cardFrom.getHeight(), cardTo.getHeight()));
    EXPECT_FALSE(cardTo.intersects(w.drawn(kDelayNode)));
}

// A control alone on its line has a wider cell than one with neighbours, and the glide began from the cell: a dropdown
// jumped half the difference to the side, past the card's edge, and was drawn that much wider.
TEST(MacroFaceMotion, TheSwitchStartsEveryControlWhereItIsDrawn) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto startsWhereDrawn = [&w](const char* what, const std::function<bool()>& change) {
        SCOPED_TRACE(what);
        const auto widgets = w.widgets();
        const auto outlines = w.outlines();
        ASSERT_GT(widgets.size(), 6u);
        ASSERT_TRUE(change());
        ASSERT_TRUE(w.editor->isGlidingForTest());
        w.frame(0.0f);
        EXPECT_EQ(w.widgets(), widgets);
        for (const auto& [key, area] : w.outlines()) // the ink is measured on either layout: equal but for rounding
            EXPECT_TRUE(near(area, outlines.at(key), 0.01f)) << key << " " << area.toString();
        for (const float ms : {10.0f, 60.0f, 120.0f}) {
            w.frame(ms);
            for (const auto& [key, bounds] : w.widgets()) {
                EXPECT_TRUE(w.rig.card()->getBounds().contains(bounds)) << key << " at " << ms << " ms";
                EXPECT_EQ(bounds.getWidth(), widgets.at(key).getWidth()) << key << " at " << ms << " ms";
            }
        }
        w.land();
    };
    const auto press = [&w](int key) {
        return w.editor->getEditBarForTest().getArrangeSwitch().keyPressed(juce::KeyPress(key));
    };
    startsWhereDrawn("to rows", [&] { return press(juce::KeyPress::leftKey); });
    startsWhereDrawn("to columns", [&] { return press(juce::KeyPress::rightKey); });
    startsWhereDrawn("undo", [&] {
        const bool undone = w.rig.undoOnce();
        w.editor->runQueuedSyncForTest();
        return undone;
    });
}

TEST(MacroFaceMotion, EveryOutlineStaysOnItsControlInEveryFrameOfADrag) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto offsets = [&w] {
        std::map<juce::String, juce::Point<int>> out;
        const auto outlines = w.outlines();
        for (const auto& [key, bounds] : w.widgets())
            out[key] = outlines.at(key).getCentre().roundToInt() - bounds.getCentre();
        return out;
    };
    const auto atRest = offsets();
    w.press();
    for (const int width : {420, 280, 700, 560}) {
        w.pullTo(width - 560);
        for (const float ms : {0.0f, 40.0f, 110.0f, 159.0f}) {
            SCOPED_TRACE(juce::String(width) + " at " + juce::String(ms));
            w.frame(ms);
            for (const auto& [key, offset] : offsets()) {
                const auto where = key + " outline " + w.outlines().at(key).toString() + " widget " +
                                   w.widgets().at(key).toString() + " cell " +
                                   w.editor->getCellRectForTest(key).toString();
                EXPECT_NEAR(offset.x, atRest.at(key).x, 2) << where;
                EXPECT_NEAR(offset.y, atRest.at(key).y, 2) << where;
            }
        }
        w.land();
    }
    w.release(0);
}

TEST(MacroFaceMotion, ADraggedControlTakesAPlaceInAnotherGroupWithTheOthersMakingRoomFirst) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto before = w.order();
    const auto modelBefore = w.model();
    const auto coarse = w.editor->getOutlineForTest(kCoarse)->getBounds();
    oncard_test::Pointer pointer(*w.editor, kResonance);
    pointer.moveTo({coarse.getX() + 6, coarse.getCentreY()});
    EXPECT_EQ(w.model(), modelBefore);
    w.land();
    const auto slot = w.editor->getDropSlotForTest();
    EXPECT_FALSE(slot.isEmpty()) << "the place it would take is lit";
    const auto coarseShown = w.editor->getCellRectForTest(kCoarse);
    pointer.release();
    w.land();
    EXPECT_EQ(w.order(), before.replace(" Resonance", "").replace("Coarse", "Resonance Coarse"));
    EXPECT_EQ(w.editor->getCellRectForTest(kCoarse), coarseShown) << "the release leaves what was shown";
    EXPECT_EQ(w.editor->getCellRectForTest(kResonance), slot);
    EXPECT_EQ(w.editor->getEditBarForTest().getArrangeSwitch().getSelectedIndex(), -1) << "a hand arrangement";

    ASSERT_TRUE(w.rig.undoOnce());
    w.land();
    EXPECT_EQ(w.order(), before);
    EXPECT_EQ(w.model(), modelBefore);
}

TEST(MacroFaceMotion, EscapeDuringAControlDragPutsEveryControlBack) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto before = w.parts();
    const auto cardBefore = w.rig.card()->getBounds();
    const auto coarse = w.editor->getOutlineForTest(kCoarse)->getBounds();
    oncard_test::Pointer pointer(*w.editor, kResonance);
    pointer.moveTo(coarse.getCentre());
    w.frame(60.0f);
    ASSERT_TRUE(w.editor->sendEscapeToDragForTest());
    w.land();
    EXPECT_EQ(w.parts(), before);
    EXPECT_EQ(w.rig.card()->getBounds(), cardBefore);
}

TEST(MacroFaceMotion, AnArrowMovesAControlOnePlaceAndOnIntoTheNextGroup) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto before = w.order();
    ASSERT_TRUE(before.contains("Type Cutoff Resonance | Shape")) << before;
    ASSERT_TRUE(w.rig.press(kResonance, juce::KeyPress::leftKey));
    w.land();
    EXPECT_TRUE(w.order().contains("Type Resonance Cutoff | Shape")) << w.order();
    ASSERT_TRUE(w.rig.press(kResonance, juce::KeyPress::rightKey));
    w.land();
    EXPECT_EQ(w.order(), before);
    ASSERT_TRUE(w.rig.press(kResonance, juce::KeyPress::downKey));
    w.land();
    EXPECT_TRUE(w.order().contains("Type Cutoff | Resonance Shape")) << w.order();
    EXPECT_TRUE(w.editor->getLastAnnouncementForTest().contains("LFO"));
}

TEST(MacroFaceMotion, TheRateMovesAndLeavesWithItsSyncButton) {
    MotionRig w(true);
    ASSERT_NE(w.editor, nullptr);
    const auto rate = w.editor->getOutlineForTest(FaceRig::key(kLfo, "rateHz")) != nullptr
                          ? FaceRig::key(kLfo, "rateHz")
                          : FaceRig::key(kLfo, "rateSync");
    ASSERT_TRUE(w.rig.press(rate, juce::KeyPress::upKey));
    w.land();
    ASSERT_TRUE(w.rig.press(rate, juce::KeyPress::upKey)); // over the Shape, into the Filter's group
    w.land();
    juce::StringArray groups;
    for (const auto& section : w.rig.macro().face->layout.sections)
        for (const auto& item : section.items)
            if (const auto& id = std::get<synth::CardParamItem>(item).paramId;
                id == "rateHz" || id == "rateSync" || id == "mode")
                groups.addIfNotAlreadyThere(section.id);
    EXPECT_EQ(groups.size(), 1) << "Rate, its note lengths and Sync stay together";

    ASSERT_TRUE(w.rig.remove(rate));
    w.land();
    for (const auto& section : w.rig.macro().face->layout.sections)
        for (const auto& item : section.items) {
            const auto& id = std::get<synth::CardParamItem>(item).paramId;
            EXPECT_TRUE(id != "rateHz" && id != "rateSync" && id != "mode") << id;
        }
}
