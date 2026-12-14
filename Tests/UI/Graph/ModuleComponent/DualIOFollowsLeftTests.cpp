// A Dual I/O card with a cable on its Left only says its Right follows Left, as Audio Output already does.
// The guard walks every Dual I/O module with a stereo input pair, so a module added later is covered without anyone
// remembering to list it.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "Modules/OscillatorModule.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ModuleComponentInternal.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace {

void setBoolParam(juce::AudioProcessor& proc, const char* id, bool value) {
    for (auto* p : proc.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p); withId && withId->paramID == id)
            p->setValueNotifyingHost(value ? 1.0f : 0.0f);
}

struct SplitModuleRig {
    AudioEngine engine{AudioEngine::HostMode::Standalone};
    juce::AudioProcessorGraph::Node::Ptr source;
    juce::AudioProcessorGraph::Node::Ptr node;
    ModuleBase* module = nullptr;

    explicit SplitModuleRig(const juce::String& type, bool poly = false) {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        source = graph.addNode(std::make_unique<OscillatorModule>());
        node = graph.addNode(synth::AIStateMapper::createModule(type));
        module = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module != nullptr) {
            setBoolParam(*module, "dualIO", true);
            if (poly)
                setBoolParam(*module, "poly", true);
        }
    }
    bool cable(int rawChannel) {
        return engine.getGraph().addConnection({{source->nodeID, 0}, {node->nodeID, rawChannel}});
    }
    bool uncable(int rawChannel) {
        return engine.getGraph().removeConnection({{source->nodeID, 0}, {node->nodeID, rawChannel}});
    }
    bool rightFollowsLeft() {
        engine.refreshNormalling();
        return detail::rightInputFollowsLeft(*module, 1);
    }
};

} // namespace

// Regression test for FRO2816: a split card with only Left cabled showed a bare Right jack.
// The hint is on every Dual I/O stereo-pair module in the four wiring states, and only on the Right jack.
TEST(DualIOFollowsLeft, EveryStereoPairModuleSaysRightFollowsLeftWhileOnlyLeftIsCabled) {
    int checked = 0;
    for (const auto& type : synth::AIStateMapper::dualIOCapableModuleTypes()) {
        SplitModuleRig probe(type);
        ASSERT_NE(probe.module, nullptr) << type;
        if (!probe.module->hasStereoAudioInputPair())
            continue;
        ++checked;
        const int right = probe.module->rightAudioLegChannel();
        ASSERT_GT(right, 0) << type;
        // The Right is visible jack 1, and it reads as the Right of the Left beside it.
        EXPECT_TRUE(
            detail::isLeftOfLabelledPair(probe.module->getInputPortLabel(0), probe.module->getInputPortLabel(1)))
            << type << ": visible jack 1 must be the Right of the pair";

        EXPECT_FALSE(probe.rightFollowsLeft()) << type << ": nothing cabled";
        ASSERT_TRUE(probe.cable(0)) << type;
        EXPECT_TRUE(probe.rightFollowsLeft()) << type << ": Left only";
        EXPECT_FALSE(detail::rightInputFollowsLeft(*probe.module, 0)) << type << ": the Left jack never follows";
        EXPECT_FALSE(detail::rightInputFollowsLeft(*probe.module, 2)) << type << ": a CV jack never follows";
        ASSERT_TRUE(probe.cable(right)) << type;
        EXPECT_FALSE(probe.rightFollowsLeft()) << type << ": both cabled";
        ASSERT_TRUE(probe.uncable(right)) << type;
        EXPECT_TRUE(probe.rightFollowsLeft()) << type << ": Right unplugged goes back to following";
        setBoolParam(*probe.module, "dualIO", false);
        EXPECT_FALSE(probe.rightFollowsLeft()) << type << ": a collapsed jack has no Right to label";
    }
    EXPECT_GE(checked, 14) << "the stereo-pair modules were not found";
}

TEST(DualIOFollowsLeft, ALeftOnlyPolyFilterSaysRightFollowsLeft) {
    SplitModuleRig probe("Filter", /*poly=*/true);
    ASSERT_NE(probe.module, nullptr);
    ASSERT_TRUE(probe.cable(0));
    EXPECT_TRUE(probe.rightFollowsLeft());
    ASSERT_TRUE(probe.cable(probe.module->rightAudioLegChannel()));
    EXPECT_FALSE(probe.rightFollowsLeft());
}

TEST(DualIOFollowsLeft, TheCardLabelAndTheOutputLabelUseOneWording) {
    SplitModuleRig probe("Filter");
    ASSERT_NE(probe.module, nullptr);
    EXPECT_EQ(detail::inputJackLabel(probe.module, 1, false), probe.module->getInputPortLabel(1));
    EXPECT_EQ(detail::inputJackLabel(probe.module, 1, true), probe.module->getInputPortLabel(1) + " (follows L)");
    EXPECT_EQ(synth::ui::audioOutputJackLabel(1, true), "Right (follows L)");
    EXPECT_EQ(detail::inputJackLabel(probe.module, 0, false), probe.module->getInputPortLabel(0));
}
