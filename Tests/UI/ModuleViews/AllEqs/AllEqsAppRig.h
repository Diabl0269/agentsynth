// AllEqsAppRig.h -- the whole app with two audio tracks, for the tests of the All EQs window.
#pragma once

#include "../../../TestWait.h"
#include "../../../fixtures/saved-project/SavedProjectFixture.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "MainComponent/MainComponent.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/AllEqs/AllEqsWindow.h"
#include <gtest/gtest.h>

namespace synth::test {

/** The app with two audio tracks, each with an EQ on its channel. */
struct AllEqsAppRig {
    std::unique_ptr<MainComponent> app;

    explicit AllEqsAppRig(bool native = false) {
        synth::ui::AllEqsHost::setCreatesNativeWindowsForTest(native);
        app = std::make_unique<MainComponent>(std::make_unique<synth::test::SavedProjectFixtureProvider>());
        app->setSize(1400, 900);
        app->getAudioEngine().suspendDeviceCallback();
        app->newPatchForTest();
        app->simulateAddAudioTrackClick();
        app->simulateAddAudioTrackClick();
        synth::test::flushMessageQueue();
    }
    ~AllEqsAppRig() {
        app.reset();
        synth::ui::AllEqsHost::setCreatesNativeWindowsForTest(true);
    }

    synth::ui::AllEqsHost& host() { return app->getGraphEditor().getCardKeyboard().getAllEqs(); }
    juce::AudioProcessorGraph::Node* eq(int i) {
        for (auto* node : app->getAudioEngine().getGraph().getNodes())
            if (isEq(*node) && i-- == 0)
                return node;
        return nullptr;
    }
    juce::String uuid(int i) { return synth::AIStateMapper::ensureNodeUuid(eq(i)); }
    void open(int i) {
        ASSERT_NE(eq(i), nullptr);
        host().showEq(uuid(i));
        synth::test::flushMessageQueue();
    }
    juce::Component::SafePointer<synth::ui::AllEqsWindow> window() { return host().getWindow(); }
    juce::String trackName(int i) { return app->getTimelineDoc().getTracks()[(size_t)i].name; }
    /** Takes track `i`'s EQ out of its channel the way the Mixer does, so the chain closes up behind it. */
    void removeEqFromMixer(int i) {
        auto& editor = app->getGraphEditor();
        auto& graph = app->getAudioEngine().getGraph();
        const auto name = trackName(i);
        const auto snapshot = synth::buildMixerSnapshot(graph, app->getTimelineDoc(), editor.getMacros());
        for (const auto& column : snapshot.columns)
            for (const auto& entry : column.inserts)
                if (const auto* node = graph.getNodeForId(entry.nodeId);
                    column.name == name && node != nullptr && isEq(*node)) {
                    ASSERT_TRUE(synth::spliceOutInsert(graph, entry.nodeId, column.nodeId));
                    editor.requestDeleteModule(entry.nodeId);
                    return;
                }
        FAIL() << "no EQ on " << name;
    }
    static bool isEq(const juce::AudioProcessorGraph::Node& node) {
        const auto* module = dynamic_cast<const ModuleBase*>(node.getProcessor());
        return module != nullptr && module->getModuleType() == ModuleType::ParametricEQ;
    }
};

} // namespace synth::test
