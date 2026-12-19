// AutomationLaneKeepsValueTests.cpp -- creating an automation lane only attaches it: the parameter keeps the
// value it had, the new lane's flat line starts there, and one undo removes the lane.

#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

class QuietProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "Quiet"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"Model"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
        response.content = "ok";
        if (callback)
            callback(response);
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "Model";
    int requestTimeoutMs = 240000;
};

void resetBottomDockVisibleKey() {
    juce::ApplicationProperties props;
    props.setStorageParameters(synth::userSettingsOptions());
    if (auto* s = props.getUserSettings()) {
        s->setValue("bottomDockVisible", "0");
        s->saveIfNeeded();
    }
}

class LaneKeepsValueTest : public ::testing::Test {
protected:
    void SetUp() override { resetBottomDockVisibleKey(); }
    void TearDown() override { resetBottomDockVisibleKey(); }
};

juce::AudioProcessorGraph::Node::Ptr addFilter(MainComponent& mc, const juce::String& trackInUuid,
                                               juce::RangedAudioParameter*& resonance) {
    auto& graph = mc.getAudioEngine().getGraph();
    auto withUuid = [](juce::AudioProcessorGraph::Node::Ptr node) {
        const auto uuid = juce::Uuid().toDashedString();
        node->properties.set("uuid", uuid);
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setNodeUuid(uuid);
        return node;
    };
    auto osc = withUuid(graph.addNode(synth::AIStateMapper::createModule("Oscillator")));
    auto filter = withUuid(graph.addNode(synth::AIStateMapper::createModule("Filter")));
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == trackInUuid)
            graph.addConnection({{node->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                 {osc->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
    graph.addConnection({{osc->nodeID, 0}, {filter->nodeID, 0}});
    resonance = findParameterByID(filter->getProcessor(), "resonance");
    return filter;
}

} // namespace

TEST_F(LaneKeepsValueTest, AutomateOnAKnobAndThePickerKeepTheKnobsValueAndUndoRemovesTheLane) {
    MainComponent mc(std::make_unique<QuietProvider>());
    mc.simulateAddMidiTrackClick();
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.getTracks().front().id;
    juce::RangedAudioParameter* resonance = nullptr;
    auto filter = addFilter(mc, doc.getTracks().front().bindingUuid, resonance);
    ASSERT_NE(resonance, nullptr);
    const auto range = resonance->getNormalisableRange();
    resonance->setValueNotifyingHost(resonance->convertTo0to1(range.start + 0.35f * (range.end - range.start)));
    const float before = resonance->convertFrom0to1(resonance->getValue());
    ASSERT_NE(before, resonance->convertFrom0to1(resonance->getDefaultValue()));

    mc.automateParameter(filter->nodeID, "resonance");
    const synth::AutomationLane* lane = nullptr;
    for (const auto& t : doc.getTracks())
        for (const auto& l : t.lanes)
            if (l.paramId == "resonance")
                lane = &l;
    ASSERT_NE(lane, nullptr);
    EXPECT_NEAR(lane->range.defaultValue, before, 1.0e-4f) << "the lane line starts at the knob's value";
    EXPECT_NEAR(resonance->convertFrom0to1(resonance->getValue()), before, 1.0e-4f);

    ASSERT_TRUE(mc.getUndoManager().undo());
    EXPECT_NEAR(resonance->convertFrom0to1(resonance->getValue()), before, 1.0e-4f) << "undo leaves the knob alone";
    for (const auto& t : doc.getTracks())
        for (const auto& l : t.lanes)
            EXPECT_NE(l.paramId, "resonance");

    // The "Add automation..." picker path (and the lane header's) goes through the same target builder.
    bool found = false;
    for (const auto& p : mc.getAutomatableParametersForTest(track)) {
        if (p.paramId != "resonance")
            continue;
        const auto laneId = mc.addAutomationLaneForTest(track, p);
        ASSERT_TRUE(laneId.isValid());
        EXPECT_NEAR(doc.getLane(laneId)->range.defaultValue, before, 1.0e-4f);
        EXPECT_NEAR(resonance->convertFrom0to1(resonance->getValue()), before, 1.0e-4f);
        found = true;
        break;
    }
    EXPECT_TRUE(found);
}
