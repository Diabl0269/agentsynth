#pragma once

// The plugin card canvas rig shared by HostedPluginCard*Tests.cpp: an LFO and a loaded two-in, two-out plugin on a
// real canvas. Header-only; not registered in a CMake list.

#include "../../../StubPluginInstance.h"
#include "../../../TestWait.h"
#include "../CardBody/CardBodyTestHelpers.h"
#include "Modules/LFOModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include <chrono>

namespace hosted_card_test {

using cardbody_test::CardCanvas;
using cardbody_test::NodeID;
using synth::HostedPluginModule;
using synth::test::StubBackend;
using synth::test::StubParamSpec;
using synth::test::StubPluginInstance;

template <typename Predicate>
bool pumpUntil(Predicate predicate, int timeoutMs = 2000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    do {
        if (predicate())
            return true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    } while (std::chrono::steady_clock::now() < deadline);
    return predicate();
}

inline juce::PluginDescription stubDescription() {
    juce::PluginDescription description;
    description.name = "Mod Plugin";
    description.pluginFormatName = "VST3";
    description.uniqueId = 0xC0DE02;
    description.deprecatedUid = 0xC0DE02;
    description.fileOrIdentifier = "/nonexistent/test/path/ModPlugin.vst3";
    return description;
}

// Ten parameters: the automatic card layout shows the first eight, so "p8" and "p9" start off the card.
inline std::vector<StubParamSpec> tenParams() {
    std::vector<StubParamSpec> specs;
    for (int i = 0; i < 10; ++i)
        specs.push_back({"p" + juce::String(i), "Param " + juce::String(i), 0.25f});
    return specs;
}

// A plugin whose saved state follows its parameter values, like a real one: a modulated parameter that moves changes
// what the graph snapshot holds.
class StateTrackingStub : public StubPluginInstance {
public:
    using StubPluginInstance::StubPluginInstance;
    void getStateInformation(juce::MemoryBlock& destData) override {
        juce::String state;
        for (auto* param : getParameters())
            state << juce::String(param->getValue(), 4) << ",";
        destData.reset();
        destData.append(state.toRawUTF8(), state.getNumBytesAsUTF8());
    }
    void setStateInformation(const void* data, int sizeInBytes) override {
        const auto values =
            juce::StringArray::fromTokens(juce::String::fromUTF8(static_cast<const char*>(data), sizeInBytes), ",", "");
        for (int i = 0; i < juce::jmin(values.size(), getParameters().size()); ++i)
            if (values[i].isNotEmpty())
                getParameters()[i]->setValueNotifyingHost(values[i].getFloatValue());
    }
};

struct PluginCanvas : CardCanvas {
    StubBackend backend;
    NodeID lfoId, pluginId;
    HostedPluginModule* hosted = nullptr;

    PluginCanvas() {
        backend.setFactory(
            [] { return std::make_unique<StateTrackingStub>(2, 2, "Mod Plugin", 0xC0DE02, "VST3", tenParams()); });
        lfoId = add(std::make_unique<LFOModule>(), 0, 0);
        auto owned = std::make_unique<HostedPluginModule>();
        hosted = owned.get();
        pluginId = add(std::move(owned), 600, 0);
        hosted->loadPlugin(stubDescription(), backend);
        EXPECT_TRUE(pumpUntil([this] { return hosted->hasInstance(); }));
        editor.updateComponents();
        card(lfoId)->setTopLeftPosition(0, 0);
        card(pluginId)->setTopLeftPosition(600, 0);
    }

    juce::Point<int> knobPoint(const juce::String& paramId) {
        auto* plugin = card(pluginId);
        for (auto* child : plugin->getChildren())
            if (child->getComponentID() == "hostedKnob:" + paramId)
                return plugin->getPosition() + child->getBounds().getCentre();
        ADD_FAILURE() << "no knob for " << paramId;
        return {};
    }

    bool routedTo(int channel) {
        for (const auto& routing : engine.getModulationRoutings())
            if (routing.sourceNodeID == lfoId && routing.destNodeID == pluginId && routing.destChannelIndex == channel)
                return true;
        return false;
    }

    void dropCableAt(juce::Point<int> point) {
        editor.beginConnectionDrag(card(lfoId), 0, /*isInput*/ false, /*isMidi*/ false, {0, 0});
        editor.dragConnection(point);
        editor.endConnectionDrag(point);
    }
};

} // namespace hosted_card_test
