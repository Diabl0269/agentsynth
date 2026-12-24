// AutomationLaneHomeTests.cpp -- lanes sit where their module sits: a group edit moves them in the same undo step
// (docs/timeline/automation.md#which-track-a-lane-lands-on). The AutomationLaneRehomeTest half covers which edits may
// move a lane: a feeder never takes a group off its track, a load re-homes only unassigned lanes, a hand-placed lane
// stays until its module's home changes, and an edit recorded after the fact re-homes at once. Runs the real
// MainComponent.

#include "AutomationLaneHomeFixture.h"
#include "MainComponent/MainComponentTimelineOpsHost.h"
#include "UI/Graph/ModMatrixComponent.h"

namespace {
using namespace lane_home_test;
} // namespace

TEST(AutomationLaneHomeTest, AHeadingFollowsARenameOfItsSequencerAndTheUndo) {
    VoiceScene s;
    ASSERT_NE(findTitled(s.mc, "Sequencer, 1 lane"), nullptr);

    s.mc.getGraphEditor().setModuleDisplayName(s.sequencer->nodeID, "Acid");
    s.hearEdit();
    EXPECT_NE(findTitled(s.mc, "Acid, 1 lane"), nullptr);

    s.mc.simulateUndoClick();
    EXPECT_NE(findTitled(s.mc, "Sequencer, 1 lane"), nullptr);
}

TEST(AutomationLaneHomeTest, AHeadingFollowsARenameOfItsVoicesGroupAndTheUndo) {
    VoiceScene s;
    const auto group = s.group({s.sequencer, s.filter});
    ASSERT_TRUE(group.isNotEmpty());
    auto& macros = s.mc.getGraphEditor().getMacroController();

    macros.renameMacro(group, "Wobble");
    s.hearEdit();
    EXPECT_NE(findTitled(s.mc, "Wobble, 1 lane"), nullptr);
    macros.renameMacro(group, "Growl");
    s.hearEdit();
    EXPECT_NE(findTitled(s.mc, "Growl, 1 lane"), nullptr);

    s.mc.simulateUndoClick();
    EXPECT_NE(findTitled(s.mc, "Wobble, 1 lane"), nullptr);
}

TEST(AutomationLaneHomeTest, GroupingAVoiceWithATracksStripMovesItsLanesInTheSameUndoStep) {
    VoiceScene s;
    ASSERT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);

    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track);
    EXPECT_EQ(s.automationTracks(), 0) << "the emptied Automation track goes";

    s.mc.simulateUndoClick();
    EXPECT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation) << "one undo takes back the group and the move";
    EXPECT_TRUE(s.mc.getGraphEditor().getMacros().getAll().empty());

    s.mc.simulateRedoClick();
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track);
    EXPECT_EQ(s.automationTracks(), 0);
}

// Sampled as the lane sets off, nothing under its new track may have moved yet; then it all eases down together.
void expectRowsEaseDown(VoiceScene& s, const std::function<void()>& move) {
    auto& panel = s.mc.getTimelinePanel();
    auto& lanes = panel.getAutomationLanes();
    lanes.stepBlockMotionForTest(1.0f);
    const auto top = [&panel](int row) { return panel.getClipLaneArea().getRowLayout().trackTop(row); };
    const int before = top(1);

    move();
    EXPECT_EQ(top(1), before) << "the track under the destination has not moved yet";
    lanes.stepBlockMotionForTest(0.5f);
    const int middle = top(1);
    EXPECT_GT(middle, before);
    lanes.stepBlockMotionForTest(1.0f);
    EXPECT_LT(middle, top(1));
}

TEST(AutomationLaneHomeTest, ATracksFirstLaneArrivingPushesTheRowsBelowDownFromWhereTheyStood) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    s.mc.getTimelinePanel().setTrackAutomationExpanded(s.track, true);
    FadeAnimateGuard animate;
    auto& lanes = s.mc.getTimelinePanel().getAutomationLanes();
    lanes.stepBlockMotionForTest(1.0f);
    const auto& layout = s.mc.getTimelinePanel().getClipLaneArea();
    const int alone = layout.getRowLayout().trackTop(1);
    // The empty track's add row gives way to a lane taller than itself, so the rows below only ever go down.
    expectRowsEaseDown(s, [&s] { ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty()); });

    s.mc.simulateUndoClick();
    lanes.stepBlockMotionForTest(1.0f);
    EXPECT_EQ(layout.getRowLayout().trackTop(1), alone);
}

TEST(AutomationLaneHomeTest, ALaneJoiningOthersPushesTheRowsBelowDownFromWhereTheyStood) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    auto delay = s.add("Delay");
    ASSERT_TRUE(s.mc.getAudioEngine().getGraph().addConnection({{s.filter->nodeID, 0}, {delay->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();
    s.mc.automateParameter(delay->nodeID, "mix");
    const auto group = s.group({s.strip, s.filter});
    ASSERT_TRUE(group.isNotEmpty());
    s.mc.getTimelinePanel().setTrackAutomationExpanded(s.track, true);
    FadeAnimateGuard animate;
    expectRowsEaseDown(s, [&s, &delay, &group] {
        s.mc.getGraphEditor().getMacroController().addSelectionToMacro(group, {VoiceScene::uuidOf(delay)});
    });
}

TEST(AutomationLaneHomeTest, UngroupingSendsTheLanesBackOut) {
    VoiceScene s;
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    s.mc.getGraphEditor().setSelectedNodes({s.strip->nodeID, s.filter->nodeID});
    s.mc.getGraphEditor().getMacroController().ungroupSelection();
    ASSERT_TRUE(s.mc.getGraphEditor().getMacros().getAll().empty());
    EXPECT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);
    EXPECT_EQ(s.automationTracks(), 1);

    s.mc.simulateUndoClick();
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track);
    EXPECT_EQ(s.automationTracks(), 0);
}

TEST(AutomationLaneHomeTest, AGroupNoTrackOwnsMovesNothing) {
    VoiceScene s;
    const auto revision = s.doc().getRevision();
    ASSERT_TRUE(s.group({s.sequencer, s.filter}).isNotEmpty());
    EXPECT_EQ(s.kindHoldingLane(), synth::TrackKind::Automation);
    EXPECT_EQ(s.doc().getRevision(), revision);
}

TEST(AutomationLaneHomeTest, ALaneUnderATrackNamesTheOtherTracksThatUseItsModule) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto second = s.doc().getTracks()[1];
    auto& graph = s.mc.getAudioEngine().getGraph();
    NodePtr secondIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == second.bindingUuid)
            secondIn = node;
    ASSERT_NE(secondIn, nullptr);
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    auto secondOscillator = s.add("Oscillator");
    ASSERT_TRUE(graph.addConnection({{secondIn->nodeID, midi}, {secondOscillator->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{secondOscillator->nodeID, 0}, {s.filter->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    ASSERT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track);

    auto& panel = s.mc.getTimelinePanel();
    panel.setTrackAutomationExpanded(s.track, true);
    auto* header = panel.laneHeaderForTest(s.laneOfFilter());
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getDescription().fromFirstOccurrenceOf(". ", false, false), "Shared with " + second.name);
    EXPECT_FALSE(header->getSharedMarkArea().isEmpty());
}

TEST(AutomationLaneHomeTest, ASecondTrackPlayingIntoATracksChainLeavesTheLaneOnThatTrack) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto second = s.doc().getTracks()[1];
    auto& graph = s.mc.getAudioEngine().getGraph();
    NodePtr secondIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == second.bindingUuid)
            secondIn = node;
    ASSERT_NE(secondIn, nullptr);
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    auto secondOscillator = s.add("Oscillator");
    auto secondStrip = s.add("Channel Strip");
    ASSERT_TRUE(graph.addConnection({{secondIn->nodeID, midi}, {secondOscillator->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{secondOscillator->nodeID, 0}, {secondStrip->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{secondOscillator->nodeID, 0}, {s.filter->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{s.filter->nodeID, 0}, {s.strip->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();

    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track) << "the group is still the first track's";

    auto& panel = s.mc.getTimelinePanel();
    panel.setTrackAutomationExpanded(s.track, true);
    auto* header = panel.laneHeaderForTest(s.laneOfFilter());
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getDescription().fromFirstOccurrenceOf(". ", false, false), "Shared with " + second.name);
}

// A cable moves no lane and no heading, yet changes who else uses the module.
TEST(AutomationLaneHomeTest, TheSharedMarkFollowsACableAndItsUndo) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto second = s.doc().getTracks()[1];
    auto& graph = s.mc.getAudioEngine().getGraph();
    NodePtr secondIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == second.bindingUuid)
            secondIn = node;
    ASSERT_NE(secondIn, nullptr);
    auto secondOscillator = s.add("Oscillator");
    ASSERT_TRUE(graph.addConnection({{secondIn->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                     {secondOscillator->nodeID, juce::AudioProcessorGraph::midiChannelIndex}}));
    s.mc.getGraphEditor().updateComponents();
    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    auto& panel = s.mc.getTimelinePanel();
    panel.setTrackAutomationExpanded(s.track, true);
    const auto mark = [&] { return panel.laneHeaderForTest(s.laneOfFilter())->getSharedMarkArea(); };
    ASSERT_TRUE(mark().isEmpty());

    s.mc.getUndoManager().recordStructuralChange(
        graph, [&] { graph.addConnection({{secondOscillator->nodeID, 0}, {s.filter->nodeID, 0}}); });
    s.hearEdit();
    EXPECT_FALSE(mark().isEmpty());
    s.mc.simulateUndoClick();
    EXPECT_TRUE(mark().isEmpty()) << "the undo takes the mark with the cable";
    s.mc.simulateRedoClick();
    EXPECT_FALSE(mark().isEmpty());
}

// The one-step transfer a card drag from one group's border into another's records.
TEST(AutomationLaneHomeTest, MovingAModuleFromOneTracksGroupToAnothersMovesItsLanesInOneUndoStep) {
    VoiceScene s;
    s.mc.simulateAddMidiTrackClick();
    const auto second = s.doc().getTracks()[1];
    auto& graph = s.mc.getAudioEngine().getGraph();
    NodePtr secondIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == second.bindingUuid)
            secondIn = node;
    ASSERT_NE(secondIn, nullptr);
    auto secondOscillator = s.add("Oscillator");
    auto secondStrip = s.add("Channel Strip");
    ASSERT_TRUE(graph.addConnection({{secondIn->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                     {secondOscillator->nodeID, juce::AudioProcessorGraph::midiChannelIndex}}));
    ASSERT_TRUE(graph.addConnection({{secondOscillator->nodeID, 0}, {secondStrip->nodeID, 0}}));
    s.mc.getGraphEditor().updateComponents();
    const auto first = s.group({s.strip, s.filter});
    const auto other = s.group({secondOscillator, secondStrip});
    ASSERT_TRUE(first.isNotEmpty() && other.isNotEmpty());
    ASSERT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track);

    auto& editor = s.mc.getGraphEditor();
    auto& macros = editor.getMacroController();
    s.mc.getUndoManager().recordGraphAndMacroChange(graph, editor.getMacros(), [&] {
        macros.removeSelectionFromMacro(first, {VoiceScene::uuidOf(s.filter)}, false);
        macros.addSelectionToMacro(other, {VoiceScene::uuidOf(s.filter)}, false);
    });
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, second.id);

    s.mc.simulateUndoClick();
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, s.track) << "one undo brings the lane back";
    s.mc.simulateRedoClick();
    EXPECT_EQ(s.doc().getTrackForLane(s.laneOfFilter())->id, second.id);
}

// Lanes of a deleted module are kept (docs/timeline/tracks.md), so they must still read as words.
TEST(AutomationLaneHomeTest, ALaneWhoseModuleWasDeletedWithItsGroupReadsMissingModule) {
    VoiceScene s;
    const auto group = s.group({s.strip, s.filter});
    ASSERT_TRUE(group.isNotEmpty());
    s.mc.getTimelinePanel().setTrackAutomationExpanded(s.track, true);
    s.mc.getGraphEditor().getMacroController().deleteMacroAndMembers(group);
    s.hearEdit();

    auto* header = s.mc.getTimelinePanel().laneHeaderForTest(s.laneOfFilter());
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getDescription().upToFirstOccurrenceOf(".", false, false), "Missing module");
    EXPECT_TRUE(header->getTitle().contains("Cutoff")) << header->getTitle();
}

TEST(AutomationLaneHomeTest, TheAddRowsTextFadesOutWhenATracksFirstLaneArrivesAndBackOnUndo) {
    VoiceScene s;
    s.mc.getTimelinePanel().setTrackAutomationExpanded(s.track, true);
    FadeAnimateGuard animate;
    auto& lanes = s.mc.getTimelinePanel().getAutomationLanes();
    auto* row = lanes.addRowFor(s.track);
    ASSERT_NE(row, nullptr);
    ASSERT_FALSE(row->isCompact());

    ASSERT_TRUE(s.group({s.strip, s.filter}).isNotEmpty());
    lanes.stepBlockMotionForTest(1.0f);
    ASSERT_TRUE(row->isCompact());
    EXPECT_TRUE(row->isCrossFading()) << "the text goes through frames, not in one";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(row->getAlpha(), 1.0f);

    s.mc.simulateUndoClick();
    lanes.stepBlockMotionForTest(1.0f);
    EXPECT_TRUE(row->isCrossFading());
}

// --- Which edits may move a lane ---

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
