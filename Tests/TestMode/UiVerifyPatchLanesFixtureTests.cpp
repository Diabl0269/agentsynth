// Tools/ui-verify/fixtures/patch-lanes.agsproj: a "Bass" track whose strip sits in a group with a nested group inside,
// a "Lead" track with its own group that also plays the Bass filter (the shared mark), a Sequencer voice no track plays
// (cutoff, resonance and delay mix lanes) and a collapsed group of spare modules, for the patch-section scenario. One
// test proves the committed fixture still loads that way; a disabled one regenerates it through the app's real save
// path:
//   build-ci-local/Tests/Tests --gtest_also_run_disabled_tests
//   --gtest_filter=UiVerifyPatchLanesFixture.DISABLED_WritesPatchLanesProject

#include "../UI/Timeline/TimelinePanel/TimelinePanelTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "ProjectBundle.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include <gtest/gtest.h>

namespace {

using NodePtr = juce::AudioProcessorGraph::Node::Ptr;

juce::File fixtureBundle() {
    return juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("patch-lanes.agsproj");
}

NodePtr add(juce::AudioProcessorGraph& graph, const juce::String& type, int x, int y) {
    auto node = graph.addNode(synth::AIStateMapper::createModule(type));
    const auto uuid = juce::Uuid().toDashedString();
    node->properties.set("uuid", uuid);
    node->properties.set("x", x);
    node->properties.set("y", y);
    if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
        module->setNodeUuid(uuid);
    return node;
}

juce::String uuidOf(const NodePtr& node) { return node->properties["uuid"].toString(); }

} // namespace

TEST(UiVerifyPatchLanesFixture, DISABLED_WritesPatchLanesProject) {
    MainComponent mc{std::make_unique<MockProviderTL>()};
    mc.setSize(1600, 1000);
    mc.getAudioEngine().getDeviceManager().closeAudioDevice();
    auto& graph = mc.getAudioEngine().getGraph();
    graph.clear();
    mc.simulateAddMidiTrackClick();
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.getTracks().front().id;
    doc.setTrackName(track, "Bass");
    NodePtr trackIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == doc.getTracks().front().bindingUuid)
            trackIn = node;
    ASSERT_NE(trackIn, nullptr);
    trackIn->properties.set("x", 40);
    trackIn->properties.set("y", 60);

    auto bassOsc = add(graph, "Oscillator", 280, 60);
    auto bassFilter = add(graph, "Filter", 560, 60);
    auto strip = add(graph, "Channel Strip", 840, 60);
    auto sequencer = add(graph, "Sequencer", 40, 460);
    auto voiceOsc = add(graph, "Oscillator", 380, 460);
    auto voiceFilter = add(graph, "Filter", 660, 460);
    auto delay = add(graph, "Delay", 940, 460);
    auto lfo = add(graph, "LFO", 40, 900);
    auto adsr = add(graph, "Envelope", 340, 900);

    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    ASSERT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {bassOsc->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{bassOsc->nodeID, 0}, {bassFilter->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{bassFilter->nodeID, 0}, {strip->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{sequencer->nodeID, midi}, {voiceOsc->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{voiceOsc->nodeID, 0}, {voiceFilter->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{voiceFilter->nodeID, 0}, {delay->nodeID, 0}}));
    mc.simulateAddMidiTrackClick();
    const auto lead = doc.getTracks()[1].id;
    doc.setTrackName(lead, "Lead");
    NodePtr leadIn;
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == doc.getTrack(lead)->bindingUuid)
            leadIn = node;
    ASSERT_NE(leadIn, nullptr);
    leadIn->properties.set("x", 40);
    leadIn->properties.set("y", 260);
    auto leadOsc = add(graph, "Oscillator", 280, 260);
    auto leadStrip = add(graph, "Channel Strip", 560, 260);
    ASSERT_TRUE(graph.addConnection({{leadIn->nodeID, midi}, {leadOsc->nodeID, midi}}));
    ASSERT_TRUE(graph.addConnection({{leadOsc->nodeID, 0}, {leadStrip->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{leadOsc->nodeID, 0}, {bassFilter->nodeID, 0}})); // the Bass filter, used by both
    mc.getGraphEditor().updateComponents();

    auto& macros = mc.getGraphEditor().getMacroController();
    const auto group = [&](std::initializer_list<NodePtr> nodes, const juce::String& name) {
        std::vector<juce::AudioProcessorGraph::NodeID> ids;
        for (const auto& node : nodes)
            ids.push_back(node->nodeID);
        mc.getGraphEditor().setSelectedNodes(ids);
        const auto id = macros.groupSelectionIntoMacro();
        macros.renameMacro(id, name);
        return id;
    };
    ASSERT_TRUE(group({bassOsc, bassFilter, strip}, "Bass group").isNotEmpty());
    ASSERT_TRUE(group({bassOsc, bassFilter}, "Tone").isNotEmpty());
    ASSERT_TRUE(group({leadOsc, leadStrip}, "Lead group").isNotEmpty());
    const auto spares = group({lfo, adsr}, "Spares");
    ASSERT_TRUE(spares.isNotEmpty());
    macros.setMacroCollapsed(spares, true);
    mc.getGraphEditor().setSelectedNodes({});

    mc.automateParameter(bassFilter->nodeID, "cutoff");
    mc.automateParameter(voiceFilter->nodeID, "cutoff");
    mc.automateParameter(voiceFilter->nodeID, "resonance");
    mc.automateParameter(delay->nodeID, "mix");
    ASSERT_NE(doc.getLaneForParam(uuidOf(delay), "mix"), nullptr);
    ASSERT_NE(doc.getLaneForParam(uuidOf(voiceFilter), "resonance"), nullptr);

    const auto bundle = fixtureBundle();
    bundle.deleteRecursively();
    ASSERT_TRUE(mc.saveProjectForTest(bundle));
    ASSERT_TRUE(synth::ProjectBundle::isBundle(bundle));
}

TEST(UiVerifyPatchLanesFixture, TheCommittedProjectHoldsAVoiceUnderPatchAndALaneOnTheTrack) {
    const auto bundle = fixtureBundle();
    ASSERT_TRUE(synth::ProjectBundle::isBundle(bundle)) << bundle.getFullPathName();

    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    synth::TimelineDoc timeline;
    synth::MidiRemoteProjectDoc midiRemote;
    const auto result = synth::ProjectBundle::load(bundle, engine.getGraph(), timeline, editor.getPatchDocument(),
                                                   editor.getMacros(), midiRemote, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_EQ(timeline.getTracks().size(), 3u);
    EXPECT_EQ(timeline.getTracks().front().lanes.size(), 1u);
    EXPECT_EQ(timeline.getTracks().back().kind, synth::TrackKind::Automation);
    EXPECT_EQ(timeline.getTracks().back().lanes.size(), 3u);
    EXPECT_EQ(editor.getMacros().getAll().size(), 4u);
}
