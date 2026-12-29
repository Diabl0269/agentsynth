// HostedPluginCardCableTests.cpp
//
// What a plugin card on the canvas must not take away: the cables on its jacks while the plugin is not loaded (asleep,
// or failed to load), and the plugin's own settings when an older canvas step is undone and redone.

#include "Modules/FilterModule.h"
#include "PluginCanvas.h"

using namespace hosted_card_test;

namespace {

juce::AudioProcessorGraph::Connection leftCable(NodeID plugin, NodeID filter) {
    return {{plugin, 0}, {filter, FilterModule::legBaseChannel(0)}};
}

juce::AudioProcessorGraph::Connection rightCable(NodeID plugin, NodeID filter) {
    return {{plugin, 1}, {filter, FilterModule::legBaseChannel(1)}};
}

juce::String stateOf(HostedPluginModule& hosted) {
    auto* instance = dynamic_cast<StubPluginInstance*>(hosted.getActiveInstanceForEditor());
    return instance != nullptr ? instance->payload : juce::String("<no instance>");
}

} // namespace

// Regression test for FRO3278: putting a plugin to sleep deleted the cables on its right and extra output channels.
TEST(HostedPluginCardCableTest, SleepAndWakeKeepBothCablesOfAStereoPlugin) {
    PluginCanvas canvas;
    const auto filterId = canvas.add(std::make_unique<FilterModule>(), 1200, 0);
    canvas.editor.updateComponents();
    auto& graph = canvas.engine.getGraph();
    ASSERT_TRUE(graph.addConnection(leftCable(canvas.pluginId, filterId)));
    ASSERT_TRUE(graph.addConnection(rightCable(canvas.pluginId, filterId)));

    ASSERT_TRUE(canvas.hosted->suspendForSleep());
    ASSERT_TRUE(synth::test::flushMessageQueue());
    canvas.hosted->resumeAfterSleep(canvas.backend);
    ASSERT_TRUE(pumpUntil([&canvas] { return canvas.hosted->hasInstance(); }));
    ASSERT_TRUE(synth::test::flushMessageQueue());

    EXPECT_TRUE(graph.isConnected(leftCable(canvas.pluginId, filterId)));
    EXPECT_TRUE(graph.isConnected(rightCable(canvas.pluginId, filterId))) << "the right leg is gone after wake";
}

// Regression test for FRO3278: a plugin that failed to load lost the cables already on its right channel.
TEST(HostedPluginCardCableTest, AFailedLoadKeepsTheCablesAlreadyOnThePlugin) {
    StubBackend backend;
    backend.failWith = "not installed";
    CardCanvas canvas;
    auto owned = std::make_unique<HostedPluginModule>();
    auto* hosted = owned.get();
    const auto pluginId = canvas.add(std::move(owned), 600, 0);
    hosted->loadPlugin(stubDescription(), backend); // the failure arrives later, on the message queue
    const auto filterId = canvas.add(std::make_unique<FilterModule>(), 1200, 0);
    canvas.editor.updateComponents();
    auto& graph = canvas.engine.getGraph();
    ASSERT_TRUE(graph.addConnection(leftCable(pluginId, filterId)));
    ASSERT_TRUE(graph.addConnection(rightCable(pluginId, filterId)));
    ASSERT_TRUE(hosted->isLoading());

    ASSERT_TRUE(pumpUntil([hosted] { return !hosted->isLoading(); }));
    ASSERT_TRUE(synth::test::flushMessageQueue());
    ASSERT_FALSE(hosted->hasInstance());

    EXPECT_TRUE(graph.isConnected(leftCable(pluginId, filterId)));
    EXPECT_TRUE(graph.isConnected(rightCable(pluginId, filterId))) << "the right leg is gone after the failed load";
}

// Regression test for FRO3284: undoing a cable rewound what had been changed inside the plugin since.
TEST(HostedPluginCardCableTest, UndoAndRedoOfACableKeepThePluginsOwnLaterChanges) {
    PluginCanvas canvas;
    // A plugin that restores the state it saved, unlike the rig's own stub.
    canvas.backend.setFactory(
        [] { return std::make_unique<StubPluginInstance>(2, 2, "Mod Plugin", 0xC0DE02, "VST3", tenParams()); });
    canvas.hosted->loadPlugin(stubDescription(), canvas.backend);
    ASSERT_TRUE(pumpUntil([&canvas] { return !canvas.hosted->isLoading() && canvas.hosted->hasInstance(); }));
    ASSERT_TRUE(synth::test::flushMessageQueue());
    canvas.editor.updateComponents();
    auto* instance = dynamic_cast<StubPluginInstance*>(canvas.hosted->getActiveInstanceForEditor());
    ASSERT_NE(instance, nullptr);
    ASSERT_EQ(dynamic_cast<StateTrackingStub*>(instance), nullptr) << "sanity: the reload swapped the stub";

    instance->payload = "before the cable";
    canvas.dropCableAt(canvas.knobPoint("p2"));
    const int channel = canvas.hosted->modChannelForParam("p2");
    ASSERT_TRUE(canvas.routedTo(channel));
    instance->payload = "picked in the plugin window"; // no gesture, so no undo step of its own
    const int loads = canvas.backend.createCount;

    ASSERT_TRUE(canvas.undo.undo());
    canvas.editor.updateComponents();
    ASSERT_FALSE(canvas.routedTo(channel));
    EXPECT_EQ(stateOf(*canvas.hosted), "picked in the plugin window") << "undo of a cable reset the plugin's sound";

    ASSERT_TRUE(canvas.undo.redo());
    canvas.editor.updateComponents();
    ASSERT_TRUE(canvas.routedTo(channel));
    EXPECT_EQ(stateOf(*canvas.hosted), "picked in the plugin window") << "redo did not bring the sound back";
    EXPECT_EQ(canvas.backend.createCount, loads);
}
