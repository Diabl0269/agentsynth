// EqKeySourceProjectTests.cpp (docs/mixer/sends-and-buses.md#an-eq-bands-source): a source picked in a real project,
// where each track's EQ sits inside its channel macro: one undo step, and it survives undo and redo, a save and a
// load, and the copy a track duplicate makes.

#include "../../UniqueTempDir.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Mixer/EqKeySource/EqKeySource.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

class MockProviderEKSP : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockEKSP"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"MockModel"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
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
    juce::String model = "MockModel";
    int requestTimeoutMs = 240000;
};

std::unique_ptr<MainComponent> makeApp() {
    auto app = std::make_unique<MainComponent>(std::make_unique<MockProviderEKSP>());
    app->setSize(1400, 900);
    app->getAudioEngine().suspendDeviceCallback();
    app->newPatchForTest();
    return app;
}

/** Two audio tracks: "Audio 1" is the kick, "Audio 2" the bass, whose EQ listens. */
struct EqProjectRig {
    std::unique_ptr<MainComponent> app = makeApp();

    juce::AudioProcessorGraph& graph() { return app->getAudioEngine().getGraph(); }
    std::vector<NodeID> strips() {
        std::vector<NodeID> out;
        for (auto* node : graph().getNodes())
            if (dynamic_cast<ChannelStripModule*>(node->getProcessor()) != nullptr)
                out.push_back(node->nodeID);
        std::sort(out.begin(), out.end(), [](NodeID a, NodeID b) { return a.uid < b.uid; });
        return out;
    }
    std::vector<NodeID> eqs() {
        std::vector<NodeID> out;
        for (auto* node : graph().getNodes())
            if (dynamic_cast<ParametricEQModule*>(node->getProcessor()) != nullptr)
                out.push_back(node->nodeID);
        return out;
    }
    ParametricEQModule* eqAt(NodeID id) {
        auto* node = graph().getNodeForId(id);
        return node != nullptr ? dynamic_cast<ParametricEQModule*>(node->getProcessor()) : nullptr;
    }
    /** The EQs with a band on Key 1 that a channel feeds. */
    std::vector<NodeID> listeningEqs() {
        std::vector<NodeID> out;
        for (const auto id : eqs())
            if (eqAt(id)->getBandKey(1) == 0 && synth::findEqKeyFeeders(graph(), id, 0).size() == 1)
                out.push_back(id);
        return out;
    }
    bool edit(const std::function<bool()>& mutation) {
        auto& editor = app->getGraphEditor();
        bool changed = false;
        app->getUndoManager().recordGraphAndMacroChange(graph(), editor.getMacros(), [&] {
            changed = editor.getMacroController().applyProgrammaticConnectionChange(
                editor.getAutoCreateMacroPortsOnDragEnabled(), mutation);
            editor.updateComponents();
        });
        return changed;
    }
    /** Band 2 of the first EQ that may hear another channel listens to that channel. */
    bool pickForTheBass() {
        for (const auto eq : eqs()) {
            const auto sources = synth::listEqKeySources(graph(), eq);
            if (sources.empty())
                continue;
            eqAt(eq)->setBandEnabled(1, true);
            return edit([&] {
                return synth::pickEqBandSource(graph(), &app->getGraphEditor().getMacros(), eq, 1,
                                               sources.front().strip) == synth::EqKeyPick::picked;
            });
        }
        return false;
    }
};

} // namespace

TEST(EqKeySourceProject, APickIsOneUndoStepAndUndoAndRedoCarryAllOfIt) {
    EqProjectRig rig;
    rig.app->simulateAddAudioTrackClick();
    rig.app->simulateAddAudioTrackClick();
    const int serial = rig.app->getUndoManager().getEditSerial();
    ASSERT_TRUE(rig.pickForTheBass());
    EXPECT_EQ(rig.app->getUndoManager().getEditSerial(), serial + 1);
    ASSERT_EQ(rig.listeningEqs().size(), 1u);
    const auto picked = rig.eqAt(rig.listeningEqs()[0])->getPickedKey(0);
    EXPECT_TRUE(picked.sourceUuid.isNotEmpty());
    EXPECT_TRUE(picked.sourceName.startsWith("Audio ")) << picked.sourceName;

    ASSERT_TRUE(rig.app->getUndoManager().undo());
    EXPECT_TRUE(rig.listeningEqs().empty());
    for (const auto id : rig.eqs()) {
        EXPECT_EQ(rig.eqAt(id)->getBandKey(1), -1);
        EXPECT_TRUE(rig.eqAt(id)->getPickedKey(0).sourceUuid.isEmpty());
        EXPECT_TRUE(synth::findEqKeyFeeders(rig.graph(), id, 0).empty());
    }
    ASSERT_TRUE(rig.app->getUndoManager().redo());
    ASSERT_EQ(rig.listeningEqs().size(), 1u);
    EXPECT_EQ(rig.eqAt(rig.listeningEqs()[0])->getPickedKey(0).sourceUuid, picked.sourceUuid);
}

TEST(EqKeySourceProject, ASavedProjectOpensWithItsSourceAndCanStillLetItGo) {
    const auto file = synth::test::uniqueTempFile("eq-key-source.agsproj");
    juce::String source;
    {
        EqProjectRig rig;
        rig.app->simulateAddAudioTrackClick();
        rig.app->simulateAddAudioTrackClick();
        ASSERT_TRUE(rig.pickForTheBass());
        source = rig.eqAt(rig.listeningEqs().at(0))->getPickedKey(0).sourceUuid;
        ASSERT_TRUE(rig.app->saveProjectForTest(file));
    }
    EqProjectRig opened;
    ASSERT_TRUE(opened.app->openProjectForTest(file)) << opened.app->getStatusBar().getTransientMessageForTest();
    ASSERT_EQ(opened.listeningEqs().size(), 1u);
    const auto eq = opened.listeningEqs()[0];
    EXPECT_FALSE(opened.eqAt(eq)->isBandSourceMissing(1));
    EXPECT_EQ(opened.eqAt(eq)->getPickedKey(0).sourceUuid, source);
    ASSERT_TRUE(opened.edit([&] {
        synth::pickEqBandKey(opened.graph(), eq, 1, -1);
        return true;
    }));
    EXPECT_TRUE(synth::findEqKeyFeeders(opened.graph(), eq, 0).empty());
    for (const auto strip : opened.strips())
        EXPECT_FALSE(synth::resolveSendTarget(opened.graph(), strip, 0).isValid());
    file.deleteRecursively();
}

TEST(EqKeySourceProject, ADuplicatedTracksEQListensToTheSameSource) {
    EqProjectRig rig;
    rig.app->simulateAddAudioTrackClick();
    rig.app->simulateAddAudioTrackClick();
    ASSERT_TRUE(rig.pickForTheBass());
    const auto original = rig.listeningEqs().at(0);
    const auto source = synth::findEqKeyFeeders(rig.graph(), original, 0);

    // The track whose chain holds the listening EQ: the one that is not the source.
    const auto tracks = rig.app->getTimelineDoc().getTracks();
    for (const auto& track : tracks)
        if (rig.listeningEqs().size() == 1 && rig.eqAt(original)->getPickedKey(0).sourceName != track.name)
            ((synth::ui::TrackHeaderHost&)*rig.app).duplicateTrack(track.id);
    const auto listening = rig.listeningEqs();
    ASSERT_EQ(listening.size(), 2u);
    for (const auto id : listening) {
        EXPECT_EQ(synth::findEqKeyFeeders(rig.graph(), id, 0), source);
        EXPECT_FALSE(rig.eqAt(id)->isBandSourceMissing(1));
    }
    // The copy letting go takes only its own cable.
    const auto copy = listening[0] == original ? listening[1] : listening[0];
    rig.edit([&] {
        synth::pickEqBandKey(rig.graph(), copy, 1, -1);
        return true;
    });
    EXPECT_TRUE(synth::findEqKeyFeeders(rig.graph(), copy, 0).empty());
    EXPECT_EQ(synth::findEqKeyFeeders(rig.graph(), original, 0), source);
}

// The jacks follow the cable in both directions: undoing the pick takes Key 2 away again and redoing it brings it back.
TEST(EqKeySourceProject, TheCardsKeyJacksFollowUndoAndRedo) {
    EqProjectRig rig;
    rig.app->simulateAddAudioTrackClick();
    rig.app->simulateAddAudioTrackClick();
    const auto shown = [&] {
        int most = 0;
        for (const auto id : rig.eqs()) {
            int keys = 0;
            for (int jack = 0; jack < rig.eqAt(id)->getVisibleInputPortCount(); ++jack)
                keys += rig.eqAt(id)->getInputPortLabel(jack).startsWith("Key ") ? 1 : 0;
            most = std::max(most, keys);
        }
        return most;
    };
    ASSERT_EQ(shown(), 1);
    ASSERT_TRUE(rig.pickForTheBass());
    EXPECT_EQ(shown(), 2);
    ASSERT_TRUE(rig.app->getUndoManager().undo());
    EXPECT_EQ(shown(), 1);
    ASSERT_TRUE(rig.app->getUndoManager().redo());
    EXPECT_EQ(shown(), 2);
}
