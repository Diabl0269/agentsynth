// AIApplyBudgetTests.cpp
//
// The main-thread-stall guard for the AI edit plan (an answer once froze the app for 34 s on a real multi-track
// project). A full-song answer is previewed when it arrives and applied on the card's Apply, both on the message
// thread, against the shared real saved project (macros open, folded and nested, modulators, a hosted plugin), grown
// with extra instrument tracks so the live graph is the size of a real session. Each step is timed against a budget
// with bench::timeAgainstBudget; the budgets are generous (a loaded CI machine) and catch growth in kind, not noise.
// The disabled bench prints the real times: ./Tests --gtest_also_run_disabled_tests
// --gtest_filter='AIApplyBudget.DISABLED_*'

#include "../TestWait.h"
#include "../fixtures/saved-project/SavedProjectFixture.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "StallProbe.h"
#include "TestPaths.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <cstdio>

namespace {

juce::var fullSongPlan() {
    const auto file = juce::File(TESTS_ROOT_DIR).getChildFile("fixtures/ai-plans/full-song-answer.json");
    return juce::JSON::parse(file.loadFileAsString());
}

void growProject(MainComponent& mc, int extraTracks) {
    for (int i = 0; i < extraTracks; ++i)
        mc.getTimelinePanel().applyAddTrackMenuChoice(
            synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

struct CountingListener : synth::TimelineDoc::Listener {
    void timelineChanged(const synth::TimelineDoc&) override { ++calls; }
    int calls = 0;
};

struct Times {
    bench::BudgetResult preview, apply, undo, redo;
    int applyNotifications = 0;
    int planOps = 0;
};

Times measure(int extraTracks) {
    synth::test::SavedProjectFixture project;
    auto mc = project.open();
    EXPECT_NE(mc, nullptr);
    Times times;
    if (mc == nullptr)
        return times;
    growProject(*mc, extraTracks);
    const juce::var plan = fullSongPlan();
    auto& service = mc->getAiService();
    bool previewOk = false, applyOk = false;
    times.preview = bench::timeAgainstBudget("previewing a full-song answer", 1500,
                                             [&] { previewOk = service.previewProjectEdit(plan).ok; });
    CountingListener listener;
    mc->getTimelineDoc().addListener(&listener);
    times.apply = bench::timeAgainstBudget("applying a full-song answer", 2000,
                                           [&] { applyOk = service.applyProjectEdit(plan).ok; });
    mc->getTimelineDoc().removeListener(&listener);
    times.applyNotifications = listener.calls;
    times.planOps = plan.getProperty("timelineOps", {}).getArray()->size();
    EXPECT_TRUE(previewOk);
    EXPECT_TRUE(applyOk);
    times.undo = bench::timeAgainstBudget("undoing the applied answer", 1500, [&] { mc->getUndoManager().undo(); });
    times.redo = bench::timeAgainstBudget("redoing the applied answer", 1500, [&] { mc->getUndoManager().redo(); });
    return times;
}

} // namespace

// The guard counts work, not milliseconds (a coverage build on a loaded runner is far slower than the app): every
// timeline notification refreshes the whole timeline panel, so an apply may send about one per op, never one per note.
// The real times are in the disabled bench below.
TEST(AIApplyBudget, AFullSongAnswerTellsTheTimelineAboutOncePerOpHoweverManyNotesItPlaces) {
    const Times times = measure(12);
    EXPECT_GT(times.planOps, 0);
    EXPECT_LE(times.applyNotifications, 2 * times.planOps)
        << "the apply notified the timeline " << times.applyNotifications << " times for " << times.planOps << " ops";
}

TEST(AIApplyBudget, TheBudgetHelperFlagsACallThatRunsPastItsBudget) {
    const auto slow = bench::timeAgainstBudget("a slow action", 5, [] { juce::Thread::sleep(30); });
    EXPECT_TRUE(slow.exceeded);
    EXPECT_GE(slow.ms, 30.0);
    EXPECT_NE(slow.report().find("a slow action"), std::string::npos);
    const auto quick = bench::timeAgainstBudget("a quick action", 1000, [] {});
    EXPECT_FALSE(quick.exceeded);
}

TEST(AIApplyBudget, DISABLED_PrintsWhatAFullSongAnswerCostsAtSeveralProjectSizes) {
    for (const int extra : {0, 12, 40}) {
        const Times t = measure(extra);
        std::printf(
            "extra tracks %2d: preview %6.0f ms, apply %6.0f ms (%d notifications, %d ops), undo %6.0f ms, redo "
            "%6.0f ms\n",
            extra, t.preview.ms, t.apply.ms, t.applyNotifications, t.planOps, t.undo.ms, t.redo.ms);
    }
}

// --- AI version steps glide ---
// AIEditGlideTests.cpp -- an AI edit and every step back and forth through it (the version arrows, a card's Undo and
// Apply again, "Go back and redo" all end in restorePlanSnapshot) move the canvas as Cmd+Z does: read right after the
// call, with no message pumped in between, a removed card is shrinking, an added one growing and a turned knob is drawn
// at its old value. The real MainComponent, on the real saved project. docs/layout/undo-glide.md.

namespace {

using synth::ui::AnimationMode;
using NodeID = juce::AudioProcessorGraph::NodeID;

struct Motion {
    explicit Motion(AnimationMode mode) {
        synth::ui::setAnimationMode(mode);
        synth::ui::setReducedMotionForTest(mode == AnimationMode::reduced);
        synth::ui::SliderValueGlide::forceAllForTest(mode != AnimationMode::off); // forcing skips the Off check too
    }
    ~Motion() {
        synth::ui::setAnimationMode(AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::SliderValueGlide::forceAllForTest(false);
    }
};

constexpr double kOpen = 8000.0;
constexpr double kClosed = 300.0;

// The saved project with one Filter on the canvas, and a plan that closes it and runs it into a new module.
struct Rig {
    Rig() {
        mc = project.open();
        if (mc == nullptr)
            return;
        auto node = mc->getAudioEngine().getGraph().addNode(std::make_unique<FilterModule>());
        filter = node->nodeID;
        synth::AIStateMapper::ensureNodeUuid(node.get());
        node->properties.set("x", 200);
        node->properties.set("y", 900);
        cutoff().setValueNotifyingHost(cutoff().convertTo0to1((float)kOpen));
        editor().updateComponents();
        for (int i = 0; i < 40; ++i)
            editor().zoomAroundCentre(-1.0f); // all the way out: only a card in view is animated
        editor().settleZoomNowForTest();
        editor().getCardGlideForTest().setForceAnimateForTest(true);
        settle();
    }
    GraphEditor& editor() { return mc->getGraphEditor(); }
    juce::RangedAudioParameter& cutoff() {
        for (auto* p : mc->getAudioEngine().getGraph().getNodeForId(filter)->getProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged->paramID == "cutoff")
                return *ranged;
        throw std::runtime_error("no cutoff");
    }
    ModuleComponent* card() {
        for (auto* c : editor().getModuleComponents())
            if (c != nullptr && c->getNodeId() == filter)
                return c;
        return nullptr;
    }
    juce::Slider& knob() { return dynamic_cast<juce::Slider&>(*card()->getCardBody()->findWidget("cutoff")); }
    double drawnCutoff() { return synth::ui::drawnValueOf(knob()); }
    synth::ui::SliderValueGlide& glide() {
        return *dynamic_cast<synth::ui::RestoreGlidingSlider&>(knob()).valueGlide();
    }
    /** What the card's response curve is told about the Cutoff knob. */
    std::optional<synth::ui::DrawnControl> curveFollows() {
        for (auto* child : card()->getChildren())
            if (auto* view = dynamic_cast<FrequencyResponseComponent*>(child))
                return view->drawnControl("cutoff");
        return std::nullopt;
    }
    int ghosts() {
        auto& cards = editor().getCardGlideForTest();
        return cards.enterGhostCount() + cards.exitGhostCount();
    }
    void settle() {
        editor().finishCardGlideForTest();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
        editor().finishCardGlideForTest();
        glide().stepForTest(1000.0);
    }
    synth::ProjectEditResult apply(const char* added = "Reverb") {
        return mc->getAiService().applyProjectEdit(
            juce::JSON::parse(R"({"mode":"merge","nodes":[{"id":)" + juce::String((int)filter.uid) +
                              R"(,"type":"Filter","params":{"cutoff":)" + juce::String(kClosed) +
                              R"(}},{"id":900001,"type":")" + added + R"("}],"connections":[{"src":)" +
                              juce::String((int)filter.uid) + R"(,"srcPort":0,"dst":900001,"dstPort":0}]})"));
    }

    synth::test::SavedProjectFixture project;
    std::unique_ptr<MainComponent> mc;
    NodeID filter;
};

struct Step {
    const char* name;
    double from, to;
    std::function<bool(Rig&, const synth::ProjectEditResult&)> run;
};

// In the order they are taken: each starts where the one before it ended.
const std::vector<Step>& steps() {
    static const std::vector<Step> all{
        {"back to the version before", kClosed, kOpen,
         [](Rig& r, const auto& e) { return r.mc->getAiService().restorePlanSnapshot(*e.liveBefore).ok; }},
        {"forward to the version after", kOpen, kClosed,
         [](Rig& r, const auto& e) { return r.mc->getAiService().restorePlanSnapshot(*e.liveAfter).ok; }},
        {"Cmd+Z of that step", kClosed, kOpen, [](Rig& r, const auto&) { return r.mc->getUndoManager().undo(); }},
        {"Shift+Cmd+Z", kOpen, kClosed, [](Rig& r, const auto&) { return r.mc->getUndoManager().redo(); }},
    };
    return all;
}

} // namespace

// Regression test for FRO3096: a version step rebuilt the canvas one message late, so every card vanished for a frame
// and came back at its new place and value.
TEST(AIEditGlide, EveryStepThroughAnAiEditGrowsShrinksAndTurnsWhatItChanges) {
    Motion motion(AnimationMode::full);
    Rig r;
    ASSERT_NE(r.mc, nullptr);
    const auto expectTravel = [&](double from, double to) {
        ASSERT_NE(r.card(), nullptr) << "the cards are there at once";
        EXPECT_GE(r.ghosts(), 1) << "the Reverb grows in or shrinks away";
        EXPECT_NEAR(r.cutoff().convertFrom0to1(r.cutoff().getValue()), to, 2.0) << "the sound is there at once";
        EXPECT_NEAR(r.drawnCutoff(), from, 0.02 * from) << "the first frame is still at the old value";
        r.editor().finishCardGlideForTest();
        EXPECT_TRUE(synth::test::waitUntil([&] { // the knob waits until its card shows, then this is its first step
            r.glide().stepForTest(40.0);
            return std::abs(r.drawnCutoff() - from) > 0.02 * from;
        }));
        EXPECT_GT(r.drawnCutoff(), kClosed * 1.02);
        EXPECT_LT(r.drawnCutoff(), kOpen * 0.98);
        ASSERT_TRUE(r.curveFollows().has_value()) << "the response curve travels with the knob";
        EXPECT_NEAR(r.curveFollows()->value, r.drawnCutoff(), 1.0);
        r.settle();
        EXPECT_NEAR(r.drawnCutoff(), to, 2.0);
        EXPECT_FALSE(synth::ui::isValueGliding(r.knob()));
        EXPECT_FALSE(r.curveFollows().has_value());
        EXPECT_FLOAT_EQ(r.card()->getAlpha(), 1.0f);
    };
    const auto edit = r.apply();
    ASSERT_TRUE(edit.ok) << edit.message;
    ASSERT_TRUE(edit.liveBefore != nullptr && edit.liveAfter != nullptr);
    {
        SCOPED_TRACE("Apply");
        expectTravel(kOpen, kClosed);
    }
    for (const auto& step : steps()) {
        SCOPED_TRACE(step.name);
        ASSERT_TRUE(step.run(r, edit));
        expectTravel(step.from, step.to);
    }
}

// Regression test for FRO3096: the arrow from one version to the other drew the new card's cable to nowhere while the
// old card was still shrinking.
TEST(AIEditGlide, AStepThatSwapsCardsRunsOldCablesOldCardNewCardNewCables) {
    for (const auto mode : {AnimationMode::full, AnimationMode::reduced}) {
        SCOPED_TRACE(mode == AnimationMode::full ? "full" : "reduced");
        Motion motion(mode);
        Rig r;
        ASSERT_NE(r.mc, nullptr);
        synth::ui::setAnimationMode(mode);
        const auto first = r.apply("Reverb");
        ASSERT_TRUE(first.ok) << first.message;
        r.settle();
        ASSERT_TRUE(r.mc->getAiService().restorePlanSnapshot(*first.liveBefore).ok);
        r.settle();
        const auto second = r.apply("Delay");
        ASSERT_TRUE(second.ok) << second.message;
        r.settle();
        r.editor().finishCableRetractForTest();

        const int serial = r.mc->getUndoManager().getRestoreSerial();
        ASSERT_TRUE(r.mc->getAiService().restorePlanSnapshot(*first.liveAfter).ok);
        EXPECT_EQ(r.mc->getUndoManager().getRestoreSerial(), serial + 1) << "the timeline and mixer glide on this";
        auto& cards = r.editor().getCardGlideForTest();
        auto& cables = r.editor().getCableRetractForTest();
        ASSERT_EQ(cards.exitGhostCount(), 1);
        ASSERT_EQ(cards.enterGhostCount(), 1);
        ASSERT_TRUE(cables.hasDepartures());
        ASSERT_GT(cables.numGrowing(), 0u);
        const auto& timeline = cards.timeline();
        EXPECT_DOUBLE_EQ(timeline.leadMs, cables.durationMs()) << "the old card waits for its cables";
        EXPECT_NEAR(cables.arrivalHoldMs(), timeline.grownAtMs(), 0.5) << "the new cables wait for their card";
        cables.applyAtMs(timeline.leadMs);
        EXPECT_FLOAT_EQ(cables.opacity(), 0.0f) << "the old cables are in before the old card shrinks";
        EXPECT_FLOAT_EQ(cables.growOpacity(), 0.0f);
        cables.applyAtMs(timeline.grownAtMs() - 1.0);
        EXPECT_FLOAT_EQ(cables.growOpacity(), 0.0f) << "no cable while its card still grows";
        cables.applyAtMs(cables.totalMs());
        EXPECT_FLOAT_EQ(cables.growOpacity(), 1.0f);
        r.settle();
        r.editor().finishCableRetractForTest();
    }
}

TEST(AIEditGlide, AVersionStepKeepsTheCardsItDoesNotRemove) {
    Motion motion(AnimationMode::full);
    Rig r;
    ASSERT_NE(r.mc, nullptr);
    const auto edit = r.apply();
    ASSERT_TRUE(edit.ok) << edit.message;
    r.settle();
    const juce::Component::SafePointer<ModuleComponent> card(r.card());
    ASSERT_TRUE(r.mc->getAiService().restorePlanSnapshot(*edit.liveBefore).ok);
    EXPECT_EQ(card.getComponent(), r.card());
    ASSERT_TRUE(synth::test::flushMessageQueue()); // a rebuild one message later would show here
    EXPECT_EQ(card.getComponent(), r.card());
}

TEST(AIEditGlide, ReduceMotionFadesTheValueInPlaceAndOffIsInstant) {
    for (const auto mode : {AnimationMode::reduced, AnimationMode::off}) {
        SCOPED_TRACE(mode == AnimationMode::off ? "off" : "reduced");
        Motion motion(mode);
        Rig r;
        ASSERT_NE(r.mc, nullptr);
        synth::ui::setAnimationMode(mode); // the window read its own setting when it opened
        const auto edit = r.apply();
        ASSERT_TRUE(edit.ok) << edit.message;
        r.settle();
        ASSERT_TRUE(r.mc->getAiService().restorePlanSnapshot(*edit.liveBefore).ok);
        EXPECT_NEAR(r.drawnCutoff(), kOpen, 2.0) << "at its value on the first frame";
        if (mode == AnimationMode::off) {
            EXPECT_EQ(r.ghosts(), 0);
            EXPECT_FLOAT_EQ(r.glide().alpha(), 1.0f);
        } else {
            EXPECT_LT(r.glide().alpha(), 1.0f) << "it fades in";
        }
        r.settle();
        EXPECT_FLOAT_EQ(r.glide().alpha(), 1.0f);
    }
}
