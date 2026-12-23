// AutomationLaneHomeTests.cpp -- lanes sit where their module sits: a group edit moves them in the same undo step
// (docs/timeline/automation.md#which-track-a-lane-lands-on). Runs the real MainComponent.

#include "AutomationLaneHomeFixture.h"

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
