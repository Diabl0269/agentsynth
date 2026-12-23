// AutomationLaneRehomeTests.cpp -- which edits may move a lane: a feeder never takes a group off its track, a load
// re-homes only unassigned lanes, a hand-placed lane stays until its module's home changes, and an edit recorded
// after the fact re-homes at once (docs/timeline/automation.md#which-track-a-lane-lands-on).

#include "AutomationLaneHomeFixture.h"
#include "MainComponent/MainComponentTimelineOpsHost.h"
#include "UI/Graph/ModMatrixComponent.h"

namespace {

using namespace lane_home_test;

// A second MIDI track with no channel strip of its own, playing into the voice's filter.
synth::TrackId addFeederTrack(VoiceScene& s) {
    s.mc.simulateAddMidiTrackClick();
    const auto second = s.doc().getTracks()[1]; // new tracks go above the Automation track
    auto oscillator = s.add("Oscillator");
    auto& graph = s.mc.getAudioEngine().getGraph();
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    EXPECT_TRUE(graph.addConnection({{s.nodeFor(second.bindingUuid)->nodeID, midi}, {oscillator->nodeID, midi}}));
    EXPECT_TRUE(graph.addConnection({{oscillator->nodeID, 0}, {s.filter->nodeID, 0}}));
    EXPECT_TRUE(graph.addConnection({{s.filter->nodeID, 0}, {s.strip->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();
    return second.id;
}

synth::TrackId holder(VoiceScene& s) { return s.doc().getTrackForLane(s.laneOfFilter())->id; }

void expectSharedWith(VoiceScene& s, synth::TrackId under, const juce::String& otherName) {
    auto& panel = s.mc.getTimelinePanel();
    panel.setTrackAutomationExpanded(under, true);
    auto* header = panel.laneHeaderForTest(s.laneOfFilter());
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getDescription().fromFirstOccurrenceOf(". ", false, false), "Shared with " + otherName);
}

} // namespace

TEST(AutomationLaneRehomeTest, AStriplessTrackFeedingAGroupLeavesItsLanesOnTheGroupsTrack) {
    VoiceScene s;
    const auto feeder = addFeederTrack(s);
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    EXPECT_EQ(holder(s), s.track);
    expectSharedWith(s, s.track, s.doc().getTrack(feeder)->name);
}

TEST(AutomationLaneRehomeTest, AGroupHoldingATracksTrackInIsThatTracksWhicheverTrackComesFirst) {
    VoiceScene s;
    const auto feeder = addFeederTrack(s);
    ASSERT_TRUE(s.doc().moveTrack(feeder, 0));
    const auto trackIn = s.nodeFor(s.doc().getTrack(s.track)->bindingUuid);
    ASSERT_TRUE(s.group({trackIn, s.strip, s.filter}).isNotEmpty());
    EXPECT_EQ(holder(s), s.track);
}

TEST(AutomationLaneRehomeTest, ALoadMovesUnassignedLanesAndLeavesHandPlacedOnes) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto other = s.doc().getTracks()[1].id;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    ASSERT_EQ(holder(s), s.track);
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.laneOfFilter(), other)); // the header menu's "Move to track"
    auto delay = s.add("Delay");
    ASSERT_TRUE(s.mc.getAudioEngine().getGraph().addConnection({{s.filter->nodeID, 0}, {delay->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();
    s.mc.automateParameter(delay->nodeID, "mix");
    const auto delayUuid = VoiceScene::uuidOf(delay);
    // Saved on the Automation track although its module belongs to the first track, as an older build wrote it.
    auto unassigned = s.doc().addTrack(synth::TrackKind::Automation, "Automation");
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.doc().getLaneForParam(delayUuid, "mix")->id, unassigned));
    const auto macros = s.mc.getGraphEditor().getMacros().getAll().front().id;
    s.mc.getGraphEditor().getMacroController().addSelectionToMacro(macros, {delayUuid});
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.doc().getLaneForParam(delayUuid, "mix")->id,
                                        s.doc().addTrack(synth::TrackKind::Automation, "Automation")));

    const auto bundle = juce::File::createTempFile(".agsproj");
    ASSERT_TRUE(s.mc.saveProjectForTest(bundle));
    ASSERT_TRUE(s.mc.openProjectForTest(bundle));
    bundle.deleteRecursively();

    EXPECT_EQ(holder(s), other) << "a hand-placed lane stays where it was put";
    EXPECT_EQ(s.doc().getTrackForLane(s.doc().getLaneForParam(delayUuid, "mix")->id)->id, s.track)
        << "a lane saved unassigned follows its module";
}

TEST(AutomationLaneRehomeTest, AnUnrelatedCableLeavesAHandPlacedLane) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto other = s.doc().getTracks()[1].id;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.laneOfFilter(), other));
    auto& graph = s.mc.getAudioEngine().getGraph();
    auto delay = s.add("Delay");
    s.mc.getUndoManager().recordStructuralChange(
        graph, [&] { graph.addConnection({{s.filter->nodeID, 0}, {delay->nodeID, 0}}); });
    EXPECT_EQ(holder(s), other);
}

TEST(AutomationLaneRehomeTest, AnAiBatchLeavesAHandPlacedLane) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto other = s.doc().getTracks()[1].id;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.laneOfFilter(), other));
    s.mc.getTimelineOpsHostForTest().assignLanesToOwners();
    EXPECT_EQ(holder(s), other);
}

// The mixer, the mod matrix and card menus edit first and record afterwards.
TEST(AutomationLaneRehomeTest, ACableRecordedFromACaptureReHomesInTheSameUndoStep) {
    VoiceScene s;
    ASSERT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);
    auto& graph = s.mc.getAudioEngine().getGraph();
    const auto trackIn = s.nodeFor(s.doc().getTrack(s.track)->bindingUuid);
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;

    auto& undo = s.mc.getUndoManager();
    undo.captureBeforeState(graph);
    ASSERT_TRUE(graph.removeConnection({{s.sequencer->nodeID, midi}, {s.voiceOscillator->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {s.voiceOscillator->nodeID, midi}}));
    undo.pushSnapshotFromCapture(graph);
    EXPECT_EQ(holder(s), s.track);
    EXPECT_EQ(s.automationTracks(), 0);

    s.mc.simulateUndoClick();
    EXPECT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation) << "one undo takes back the cable and the move";
    s.mc.simulateRedoClick();
    EXPECT_EQ(holder(s), s.track);
}

// A card drag hands its press-time capture to the combined graph and group record.
TEST(AutomationLaneRehomeTest, ARecordGivenAnEarlierCaptureComparesAgainstThatCapture) {
    VoiceScene s;
    auto& graph = s.mc.getAudioEngine().getGraph();
    const auto trackIn = s.nodeFor(s.doc().getTrack(s.track)->bindingUuid);
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    auto& undo = s.mc.getUndoManager();

    undo.captureBeforeState(graph);
    ASSERT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {s.voiceOscillator->nodeID, midi}}));
    ASSERT_TRUE(graph.removeConnection({{s.sequencer->nodeID, midi}, {s.voiceOscillator->nodeID, midi}}));
    const auto before = undo.takeCapturedGraphBeforeState();
    undo.recordGraphAndMacroChange(graph, s.mc.getGraphEditor().getMacros(), [] {}, before);
    EXPECT_EQ(holder(s), s.track);
}

TEST(AutomationLaneRehomeTest, UndoPutsAHandPlacedLaneBackWhereItWasPut) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto other = s.doc().getTracks()[1].id;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    ASSERT_TRUE(
        s.mc.getUndoManager().recordTimelineChange(s.doc(), [&] { s.doc().moveLaneToTrack(s.laneOfFilter(), other); }));
    s.mc.getGraphEditor().setSelectedNodes({s.strip->nodeID, s.filter->nodeID});
    s.mc.getGraphEditor().getMacroController().ungroupSelection(); // the module's home changes, so the lane moves
    ASSERT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);

    s.mc.simulateUndoClick();
    EXPECT_EQ(holder(s), other);
    s.mc.simulateRedoClick();
    EXPECT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);
}

// The capture a drag hands over must not leak into a record that was not given it.
TEST(AutomationLaneRehomeTest, AnAbandonedCaptureDoesNotReHomeALaterEdit) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto other = s.doc().getTracks()[1].id;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    auto& graph = s.mc.getAudioEngine().getGraph();
    auto& undo = s.mc.getUndoManager();
    undo.captureBeforeState(graph);
    undo.takeCapturedGraphBeforeState(); // a click that dragged nothing
    ASSERT_TRUE(s.doc().moveLaneToTrack(s.laneOfFilter(), other));
    auto delay = s.add("Delay");
    undo.recordStructuralChange(graph, [&] { graph.addConnection({{s.filter->nodeID, 0}, {delay->nodeID, 0}}); });
    EXPECT_EQ(holder(s), other);
}

TEST(AutomationLaneRehomeTest, AMatrixTargetChangeMovesTheModulatorsLaneInOneUndoStep) {
    VoiceScene s;
    auto& graph = s.mc.getAudioEngine().getGraph();
    auto trackFilter = s.add("Filter");
    ASSERT_TRUE(graph.addConnection({{trackFilter->nodeID, 0}, {s.strip->nodeID, 0}}));
    auto lfo = s.add("LFO");
    auto& editor = s.mc.getGraphEditor();
    editor.updateComponents();
    auto& matrix = editor.getModMatrix();
    matrix.setBounds(0, 0, 600, 400);
    static_cast<juce::Button*>(matrix.findChildWithID("addModulation"))->onClick();
    matrix.updateRowsFromGraph();
    const auto pick = [&matrix](juce::ComboBox* combo, const NodePtr& node, int channel) {
        ASSERT_NE(combo, nullptr);
        combo->setSelectedId(ModMatrixComponent::encodeComboId(node->nodeID, channel), juce::sendNotificationSync);
        matrix.updateRowsFromGraph();
    };
    constexpr int cutoffCv = 1; // FilterModule's Cutoff CV channel
    pick(matrix.getRowSourceComboForTest(0), lfo, 0);
    pick(matrix.getRowDestComboForTest(0), s.filter, cutoffCv);
    s.mc.automateParameter(lfo->nodeID, "rateHz");
    const auto kindHolding = [&s, uuid = VoiceScene::uuidOf(lfo)] {
        const auto* lane = s.doc().getLaneForParam(uuid, "rateHz");
        return lane != nullptr ? s.doc().getTrackForLane(lane->id)->kind : synth::TrackKind::Audio;
    };
    ASSERT_EQ(kindHolding(), synth::TrackKind::Automation);

    pick(matrix.getRowDestComboForTest(0), trackFilter, cutoffCv);
    EXPECT_EQ(kindHolding(), synth::TrackKind::Midi);
    s.mc.simulateUndoClick();
    EXPECT_EQ(kindHolding(), synth::TrackKind::Automation) << "one undo takes back the target and the move";
}
