// MixerSendListTests.cpp (docs/mixer/sends-and-buses.md): the mixer column's send rows,
// driven through a real off-screen MainComponent (newPatchForTest() + simulateAddAudioTrackClick(),
// the same rig style as MixerPanelComponentTests.cpp) so the whole chain is exercised -- the Core
// flow, the undo transaction around it, the snapshot rebuild, and the row's own parameter
// attachment.
//
//   * add / remove   -- a row appears and the cable is really in the graph; removing clears both
//   * level knob     -- attached to the strip's own sendNLevel parameter, so moving it moves the
//                        parameter (and therefore host automation) with no lane plumbing
//   * PRE/POST       -- one undo step, restored by undo
//   * bus column     -- "Add Bus" on the dock adds a Kind::Bus column
//   * unbind         -- a document replacement tears the row attachments down FIRST, the same
//                        crash MixerPanelUndoUnbindTests.cpp pins for the fader and pan, plus a
//                        full undo drain as the crash pin

#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ChannelStripModule.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

// Same minimal mock as every other headless MainComponent test in this suite -- a unique name to
// avoid an ODR clash across test translation units.
class MockProviderMSLT : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockMSLT"; }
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

ChannelStripModule* stripAt(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
}

// Fires a real mouseDown+mouseUp on `component`'s own centre -- the "test the real mouse
// path" convention MixerColumnComponentTests.cpp's synthesizeMouseUp and
// MixerColumnMidiLearnTests.cpp's realChildMouseEvent both use, rather than calling the row's
// headless toggle seam directly. Takes juce::Component&, not juce::Button&, so this also works on
// the M button below: juce::Button overrides mouseDown/mouseUp as PROTECTED, but access control is
// resolved against the expression's static type, and juce::Component declares both public.
void clickComponent(juce::Component& component) {
    const auto pos = component.getLocalBounds().getCentre().toFloat();
    const juce::ModifierKeys mods(juce::ModifierKeys::leftButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    component.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f,
                                         0.0f, 0.0f, &component, &component, now, pos, now, 1, false));
    component.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f,
                                       0.0f, 0.0f, &component, &component, now, pos, now, 1, false));
}

/** One audio track (its own channel strip) plus one empty bus, both already showing as columns. */
struct SendRig {
    std::unique_ptr<MainComponent> mc;
    NodeID bus;

    SendRig() {
        mc = std::make_unique<MainComponent>(std::make_unique<MockProviderMSLT>());
        mc->setSize(1400, 900);
        mc->getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
        mc->getAudioEngine().suspendDeviceCallback();
        mc->newPatchForTest();
        mc->simulateAddAudioTrackClick();
        bus = panel().createBus();
        panel().rebuild();
    }

    synth::ui::MixerPanelComponent& panel() { return mc->getBottomDock().getMixerPanel(); }
    juce::AudioProcessorGraph& graph() { return mc->getAudioEngine().getGraph(); }

    /** The track's own strip column -- always the first, since buses are appended after every
     *  track-driven strip (docs/mixer/sends-and-buses.md D6). */
    synth::ui::MixerColumnComponent* sourceColumn() { return panel().getStripColumnForTest(0); }
};

} // namespace

TEST(MixerSendListTests, AddBusPutsABusColumnAfterTheTrackStrips) {
    SendRig rig;
    ASSERT_NE(rig.bus, NodeID{}) << "createBus must build a channel";
    EXPECT_TRUE(synth::isBusStrip(rig.graph(), rig.bus));

    auto* busColumn = rig.panel().getStripColumnForTest(1);
    ASSERT_NE(busColumn, nullptr) << "the bus gets a column of its own, after the track strip";
    EXPECT_EQ(busColumn->getNodeId(), rig.bus);
    EXPECT_EQ(rig.panel().getStripColumnForTest(2), nullptr);
}

TEST(MixerSendListTests, AddingASendWiresTheCableAndShowsARow) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    const auto sourceId = column->getNodeId();

    auto& sendList = column->getSendListForTest();
    EXPECT_TRUE(sendList.canAddSend());
    const auto targets = sendList.availableTargets();
    EXPECT_NE(std::find(targets.begin(), targets.end(), rig.bus), targets.end())
        << "the bus must be offered as a target";

    sendList.addSendTo(rig.bus);
    rig.panel().rebuild();

    auto* strip = stripAt(rig.graph(), sourceId);
    ASSERT_NE(strip, nullptr);
    EXPECT_TRUE(strip->isSendActive(0));
    // Both strips sit in channel macros, so each leg reaches the bus through macro ports
    // (docs/macros/auto-ports.md#programmatic-connections); follow each leg through them.
    const auto connections = rig.graph().getConnections();
    const auto landing = [&](int sourceChannel) {
        for (const auto& c : connections)
            if (c.source.nodeID == sourceId && c.source.channelIndex == sourceChannel)
                return synth::resolveThroughPorts(rig.graph(), connections, c.destination);
        return juce::AudioProcessorGraph::NodeAndChannel{};
    };
    // A bus's sends land on the head of its own insert chain, so its inserts process them.
    const auto head = synth::busChainHead(rig.graph(), rig.bus);
    ASSERT_NE(head, rig.bus);
    const auto [headLeft, headRight] = synth::busHeadInputChannels(rig.graph(), head, rig.bus);
    EXPECT_EQ(landing(ChannelStripModule::sendLeftChannel(0)),
              (juce::AudioProcessorGraph::NodeAndChannel{head, headLeft}));
    EXPECT_EQ(landing(ChannelStripModule::sendRightChannel(0)),
              (juce::AudioProcessorGraph::NodeAndChannel{head, headRight}));
    EXPECT_EQ(synth::findSendTarget(rig.graph(), sourceId, 0), rig.bus);
    EXPECT_EQ(rig.sourceColumn()->getSendListForTest().getRowCountForTest(), 1);
}

TEST(MixerSendListTests, TheLevelKnobDrivesTheStripsOwnSendLevelParameter) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    const auto sourceId = column->getNodeId();
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();

    auto& sendList = rig.sourceColumn()->getSendListForTest();
    ASSERT_TRUE(sendList.isAttachedForTest(0)) << "the row must attach to the parameter, not shadow it";
    auto* knob = sendList.getKnobForTest(0);
    ASSERT_NE(knob, nullptr);

    auto* param = stripAt(rig.graph(), sourceId)->getSendLevelParameter(0);
    ASSERT_NE(param, nullptr);
    EXPECT_NEAR(param->get(), 0.0f, 1.0e-4f) << "a new send is unity, not silent";

    knob->setValue(-12.0, juce::sendNotificationSync);
    EXPECT_NEAR(param->get(), -12.0f, 0.05f) << "the knob writes the host-visible parameter directly";
}

TEST(MixerSendListTests, ThePanKnobDrivesTheStripsOwnSendPanParameter) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    const auto sourceId = column->getNodeId();
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();

    auto& sendList = rig.sourceColumn()->getSendListForTest();
    auto* panKnob = sendList.getPanKnobForTest(0);
    ASSERT_NE(panKnob, nullptr);

    auto* param = stripAt(rig.graph(), sourceId)->getSendPanParameter(0);
    ASSERT_NE(param, nullptr);
    EXPECT_NEAR(param->get(), 0.0f, 1.0e-4f) << "a new send is centred, not panned";

    panKnob->setValue(-1.0, juce::sendNotificationSync);
    EXPECT_NEAR(param->get(), -1.0f, 0.05f) << "the pan knob writes the host-visible parameter directly";
}

TEST(MixerSendListTests, MonoItemInTheTargetMenuIsOneUndoStepAndUndoRestoresIt) {
    // showTargetMenu() itself never runs headless (juce::PopupMenu has no test seam) -- drive the
    // same real method its "Mono" item's callback calls, same convention
    // togglePreFaderForRow/toggleMuteForRow's own tests use above/below.
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();

    const auto sourceId = rig.sourceColumn()->getNodeId();
    ASSERT_FALSE(stripAt(rig.graph(), sourceId)->isSendMono(0));

    rig.sourceColumn()->getSendListForTest().toggleMonoForRow(0);
    rig.panel().rebuild();
    EXPECT_TRUE(stripAt(rig.graph(), rig.sourceColumn()->getNodeId())->isSendMono(0));

    ASSERT_TRUE(rig.mc->getUndoManager().undo());
    rig.panel().rebuild();
    auto* afterUndo = rig.sourceColumn();
    ASSERT_NE(afterUndo, nullptr);
    EXPECT_FALSE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendMono(0))
        << "the Mono flip is one undo step, carried in the strip's trusted extra state";
    EXPECT_TRUE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendActive(0)) << "and the send itself survives";
}

// The mono marker is a painted dot, so a screen reader learns "mono" from the pan knob's title.
TEST(MixerSendListTests, AMonoSendsPanKnobTitleSaysMono) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();
    auto* pan = rig.sourceColumn()->getSendListForTest().getPanKnobForTest(0);
    ASSERT_NE(pan, nullptr);
    EXPECT_FALSE(pan->getTitle().contains("(mono)"));

    rig.sourceColumn()->getSendListForTest().toggleMonoForRow(0);
    rig.panel().rebuild();
    pan = rig.sourceColumn()->getSendListForTest().getPanKnobForTest(0);
    ASSERT_NE(pan, nullptr);
    EXPECT_TRUE(pan->getTitle().endsWith("(mono)")) << pan->getTitle();
}

TEST(MixerSendListTests, PreFaderToggleIsOneUndoStepAndUndoRestoresIt) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();

    const auto sourceId = rig.sourceColumn()->getNodeId();
    ASSERT_FALSE(stripAt(rig.graph(), sourceId)->isSendPreFader(0));

    rig.sourceColumn()->getSendListForTest().togglePreFaderForRow(0);
    rig.panel().rebuild();
    EXPECT_TRUE(stripAt(rig.graph(), rig.sourceColumn()->getNodeId())->isSendPreFader(0));

    ASSERT_TRUE(rig.mc->getUndoManager().undo());
    rig.panel().rebuild();
    auto* afterUndo = rig.sourceColumn();
    ASSERT_NE(afterUndo, nullptr);
    EXPECT_FALSE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendPreFader(0))
        << "the PRE/POST flip is one undo step, carried in the strip's trusted extra state";
    EXPECT_TRUE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendActive(0)) << "and the send itself survives";
}

TEST(MixerSendListTests, MuteButtonClickIsOneUndoStepAndUndoRestoresIt) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();
    // Same "size the panel for a real click" step MixerPanelComponentTests.cpp's own
    // ClickingAColumnSelectsItsOwningMacroOnTheCanvas test uses -- rebuild() alone does not lay the
    // column's children out at a real pixel size.
    rig.panel().setSize(1400, 300);
    rig.panel().resized();

    auto* muteButton = rig.sourceColumn()->getSendListForTest().getMuteButtonForTest(0);
    ASSERT_NE(muteButton, nullptr);
    ASSERT_GT(muteButton->getWidth(), 0) << "the row must be really laid out for a real click to land";
    EXPECT_FALSE(muteButton->getToggleState());

    const auto sourceId = rig.sourceColumn()->getNodeId();
    ASSERT_FALSE(stripAt(rig.graph(), sourceId)->isSendMuted(0));

    clickComponent(*muteButton);
    rig.panel().rebuild();
    EXPECT_TRUE(stripAt(rig.graph(), rig.sourceColumn()->getNodeId())->isSendMuted(0))
        << "a real click on the M button toggles mute through synth::setSendMuted";

    ASSERT_TRUE(rig.mc->getUndoManager().undo());
    rig.panel().rebuild();
    auto* afterUndo = rig.sourceColumn();
    ASSERT_NE(afterUndo, nullptr);
    EXPECT_FALSE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendMuted(0))
        << "the mute click is one undo step, carried in the strip's trusted extra state";
    EXPECT_TRUE(stripAt(rig.graph(), afterUndo->getNodeId())->isSendActive(0)) << "and the send itself survives";
}

TEST(MixerSendListTests, RemovingASendClearsTheCableAndTheRow) {
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();

    const auto sourceId = rig.sourceColumn()->getNodeId();
    rig.sourceColumn()->getSendListForTest().removeRow(0);
    rig.panel().rebuild();

    EXPECT_FALSE(stripAt(rig.graph(), rig.sourceColumn()->getNodeId())->isSendActive(0));
    EXPECT_FALSE(rig.graph().isConnected({{sourceId, ChannelStripModule::sendLeftChannel(0)}, {rig.bus, 0}}));
    EXPECT_EQ(rig.sourceColumn()->getSendListForTest().getRowCountForTest(), 0);
}

TEST(MixerSendListTests, SendRowsUnbindBeforeADocumentReplacementFreesTheirParameters) {
    // The same crash MixerPanelUndoUnbindTests.cpp pins for the fader/pan pair: a row holds a
    // SliderParameterAttachment onto the strip's sendNLevel, and anything that frees that strip
    // while the row still points at it is a use-after-free inside
    // AudioProcessorParameter::removeListener. New Patch is the cleanest way to prove the seam --
    // GraphEditor::newPatch()'s doClear() calls detachAllModuleComponents() directly, which is
    // MixerPanelComponent::unbindAllColumns() -> MixerColumnComponent::unbindFromGraph() ->
    // MixerSendList::unbindFromGraph(). The counter only moves for a row that really was attached,
    // so this asserts the hook fired and did work, not merely that nothing crashed.
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();
    ASSERT_TRUE(rig.sourceColumn()->getSendListForTest().isAttachedForTest(0));

    const int liveUnbindsBefore = synth::ui::MixerSendList::getLiveUnbindCallCountForTest();
    rig.mc->newPatchForTest();

    EXPECT_GT(synth::ui::MixerSendList::getLiveUnbindCallCountForTest(), liveUnbindsBefore)
        << "New Patch must drop the send row's live sendNLevel attachment BEFORE it clears the graph";
    EXPECT_EQ(rig.panel().getStripColumnForTest(0), nullptr);
}

TEST(MixerSendListTests, AFullUndoDrainNeverTouchesAFreedSendParameter) {
    // Undoing the send itself does NOT go through that hook, and must not: AppUndoManager's
    // preRestore is deliberately LAZY (see its comment) -- a send is connections only, so the
    // node-preserving apply keeps the strip and its sendNLevel parameters alive and there is
    // nothing to detach from. The hazard is the steps AFTER it, which do remove nodes. A
    // regression here looks like a crash or a deadlock inside AudioProcessorParameter::
    // removeListener, not a failed EXPECT.
    SendRig rig;
    auto* column = rig.sourceColumn();
    ASSERT_NE(column, nullptr);
    column->getSendListForTest().addSendTo(rig.bus);
    rig.panel().rebuild();
    ASSERT_TRUE(rig.sourceColumn()->getSendListForTest().isAttachedForTest(0));

    // Undo the send, then the bus, then the track: each later step is a graph-replacing restore
    // that frees whatever the mixer was last bound to.
    while (rig.mc->getUndoManager().canUndo())
        ASSERT_TRUE(rig.mc->getUndoManager().undo());

    rig.panel().rebuild();
    EXPECT_EQ(rig.panel().getStripColumnForTest(0), nullptr) << "every channel is gone and nothing dangled";
}
