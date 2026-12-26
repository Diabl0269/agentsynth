// Concern: the Undo History's model on AppUndoManager: getHistory() names every step and keeps its id, and jumpBy(N)
// lands on the same document as N single undos or redos, in one restore (one edit-serial and restore-serial bump, the
// restore hooks once), with redo still working after it (docs/layout/undo-history.md).
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "Modules/OscillatorModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <gtest/gtest.h>
#include <set>

namespace {

// Not UndoRedoTestFixture.h: it brings every module header the other UndoRedo files use.
juce::RangedAudioParameter* findParam(juce::AudioProcessor* processor, const juce::String& paramId) {
    for (auto* param : processor->getParameters())
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param); p != nullptr && p->paramID == paramId)
            return dynamic_cast<juce::RangedAudioParameter*>(param);
    return nullptr;
}

juce::String dumpGraph(juce::AudioProcessorGraph& g) {
    return juce::JSON::toString(synth::AIStateMapper::graphToJSON(g));
}

struct JumpRig {
    juce::AudioProcessorGraph graph;
    AppUndoManager undo;
    synth::TimelineDoc doc;
    juce::RangedAudioParameter* fine = nullptr;
    synth::TrackId track;

    // Five steps of three kinds: a parameter, a track added, a track renamed, a mute, another parameter.
    JumpRig() {
        auto* osc = graph.addNode(std::make_unique<OscillatorModule>()).get();
        fine = findParam(osc->getProcessor(), "fine");
        knob(0.7f);
        undo.recordTimelineChange(doc, [&] { track = doc.addTrack(synth::TrackKind::Midi, "Bass"); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackName(track, "Lead"); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackMuted(track, true); });
        knob(0.2f);
    }
    void knob(float value) {
        undo.captureBeforeState(graph);
        fine->setValueNotifyingHost(value);
        undo.pushSnapshotFromCapture(graph);
    }
    juce::String state() { return dumpGraph(graph) + juce::JSON::toString(doc.toVar()); }
};

} // namespace

// One rig per case, so the documents compare byte for byte (two rigs would differ in their node uuids): N single undos
// give the state to reach, the redos return to the latest step, and one jump must land on that same state.
TEST(UndoHistoryJump, AJumpBackLandsWhereTheSameNumberOfSingleUndosDoes) {
    for (int steps = 1; steps <= 5; ++steps) {
        JumpRig rig;
        const auto latest = rig.state();
        for (int i = 0; i < steps; ++i)
            ASSERT_TRUE(rig.undo.undo());
        const auto byUndos = rig.state();
        for (int i = 0; i < steps; ++i)
            ASSERT_TRUE(rig.undo.redo());
        ASSERT_EQ(rig.state(), latest);
        EXPECT_EQ(rig.undo.jumpBy(-steps), steps);
        EXPECT_EQ(rig.state(), byUndos) << steps << " steps back";
        EXPECT_EQ(rig.undo.getHistory().done.size(), (size_t)(5 - steps));
        EXPECT_EQ(rig.undo.getHistory().undone.size(), (size_t)steps);
    }
}

TEST(UndoHistoryJump, AJumpForwardLandsWhereTheSameNumberOfSingleRedosDoes) {
    JumpRig rig;
    ASSERT_EQ(rig.undo.jumpBy(-5), 5);
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(rig.undo.redo());
    const auto byRedos = rig.state();
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.undo.jumpBy(3), 3);
    EXPECT_EQ(rig.state(), byRedos);
}

TEST(UndoHistoryJump, RedoStillWorksAfterAJumpAndANewEditDropsTheLaterSteps) {
    JumpRig rig;
    const auto latest = rig.state();
    ASSERT_EQ(rig.undo.jumpBy(-3), 3);
    ASSERT_TRUE(rig.undo.canRedo()) << "the steps a jump passed stay redoable, as Logic and Cubase keep them";
    ASSERT_TRUE(rig.undo.redo());
    EXPECT_EQ(rig.undo.getHistory().undone.size(), 2u);
    EXPECT_EQ(rig.undo.jumpBy(2), 2);
    EXPECT_EQ(rig.state(), latest);
    EXPECT_FALSE(rig.undo.canRedo());

    ASSERT_EQ(rig.undo.jumpBy(-2), 2);
    rig.knob(0.9f);
    EXPECT_TRUE(rig.undo.getHistory().undone.empty()) << "a new edit replaces the later steps";
}

TEST(UndoHistoryJump, AJumpIsOneRestoreHoweverManyStepsItPasses) {
    JumpRig rig;
    int before = 0, after = 0;
    rig.undo.setRestoreHooks([&] { ++before; }, [&] { ++after; });
    const int serial = rig.undo.getEditSerial(), restores = rig.undo.getRestoreSerial();
    ASSERT_EQ(rig.undo.jumpBy(-4), 4);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1) << "the document turns dirty once";
    EXPECT_EQ(rig.undo.getRestoreSerial(), restores + 1);
    EXPECT_EQ(before, 1);
    EXPECT_EQ(after, 1);
}

TEST(UndoHistoryJump, AJumpPastEitherEndStopsThereAndZeroDoesNothing) {
    JumpRig rig;
    const int serial = rig.undo.getEditSerial();
    EXPECT_EQ(rig.undo.jumpBy(0), 0);
    EXPECT_EQ(rig.undo.jumpBy(3), 0) << "nothing to redo";
    EXPECT_EQ(rig.undo.getEditSerial(), serial) << "a jump that moved nothing is no edit";
    EXPECT_EQ(rig.undo.jumpBy(-50), 5);
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_EQ(rig.undo.jumpBy(50), 5);
}

TEST(UndoHistoryJump, EveryStepHasANameAndAnIdThatSurvivesUndoAndRedo) {
    JumpRig rig;
    const auto history = rig.undo.getHistory();
    ASSERT_EQ(history.done.size(), 5u);
    std::set<int> ids;
    for (const auto& step : history.done) {
        EXPECT_TRUE(step.label.isNotEmpty());
        EXPECT_NE(step.label, "Edit") << "every step here says what it did";
        ids.insert(step.id);
    }
    EXPECT_EQ(ids.size(), 5u) << "ids are distinct";
    EXPECT_TRUE(history.done[0].label.startsWith("Change ")) << history.done[0].label;
    EXPECT_EQ(history.done[1].label, "Add track");
    EXPECT_EQ(history.done[1].detail, "Bass");
    EXPECT_EQ(history.done[2].label, "Rename track");
    EXPECT_EQ(history.done[3].label, "Mute track");

    ASSERT_EQ(rig.undo.jumpBy(-2), 2);
    const auto back = rig.undo.getHistory();
    ASSERT_EQ(back.undone.size(), 2u);
    EXPECT_EQ(back.undone[0].id, history.done[3].id) << "the next redo is the step undone last";
    EXPECT_EQ(back.undone[1].id, history.done[4].id);
    ASSERT_EQ(rig.undo.jumpBy(2), 2);
    for (size_t i = 0; i < history.done.size(); ++i)
        EXPECT_EQ(rig.undo.getHistory().done[i].id, history.done[i].id);
}

TEST(UndoHistoryJump, ANamedTransactionKeepsItsNameOverWhatItsActionsDid) {
    juce::AudioProcessorGraph graph;
    AppUndoManager undo;
    ASSERT_TRUE(undo.recordAIPatch(graph, "AI patch",
                                   [&] {
                                       graph.addNode(std::make_unique<OscillatorModule>());
                                       return true;
                                   },
                                   {}, {}));
    const auto history = undo.getHistory();
    ASSERT_EQ(history.done.size(), 1u);
    EXPECT_EQ(history.done[0].label, "AI patch") << "the name the caller gave wins over \"Add module\"";
}
