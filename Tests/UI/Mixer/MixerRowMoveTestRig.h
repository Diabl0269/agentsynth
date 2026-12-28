#pragma once

// MixerRowMoveTestRig.h: a real off-screen MainComponent with insert and send rows to walk, move and select, for the
// mixer row tests (docs/mixer/row-motion.md).
#include "../../TestSettingsHelpers.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MixerNativeHost.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerInsertList/MixerInsertList.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerSendList.h"
#include <gtest/gtest.h>

namespace synth::test::mixer {

class RowMoveMockProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockRowMove"; }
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

inline juce::KeyPress key(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }
inline juce::KeyPress altDown() { return key(juce::KeyPress::downKey, juce::ModifierKeys::altModifier); }
inline juce::KeyPress altUp() { return key(juce::KeyPress::upKey, juce::ModifierKeys::altModifier); }

/** Two tracks, two buses, and two sends on the first track (slot 0 -> busA, slot 1 -> busB). */
struct MoveRig {
    synth::test::PersistedKeysGuard guard{{"bottomDockVisible", "bottomDockActiveTab", "bottomDockTabOrder",
                                           "mixerSectionInsertsHidden", "mixerSectionSendsHidden",
                                           "mixerSectionEqHidden"}};
    MainComponent mc{std::make_unique<RowMoveMockProvider>()};
    juce::AudioProcessorGraph::NodeID busA, busB;

    MoveRig() {
        mc.setSize(1400, 900);
        mc.getBottomDock().getMixerPanel().setVisible(true);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        busA = panel().createBus();
        busB = panel().createBus();
        panel().rebuild();
        panel().getStripColumnForTest(0)->getSendList().addSendTo(busA);
        panel().getStripColumnForTest(0)->getSendList().addSendTo(busB);
        panel().rebuild();
        for (const auto section :
             {synth::ui::MixerSection::Inserts, synth::ui::MixerSection::Sends, synth::ui::MixerSection::Eq})
            panel().getSectionLayout().setHidden(section, false);
        panel().setSize(1400, 700);
        panel().resized();
    }

    synth::ui::MixerPanelComponent& panel() { return mc.getBottomDock().getMixerPanel(); }
    synth::ui::MixerColumnComponent& column() { return *panel().getStripColumnForTest(0); }
    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }

    void enterRows() {
        ASSERT_TRUE(panel().keyPressed(key(juce::KeyPress::rightKey)));
        ASSERT_TRUE(panel().keyPressed(key(juce::KeyPress::downKey)));
    }

    int insertRows() { return column().getInsertList().getRowCount(); }

    void stepToFirstSend() {
        for (int i = 0; i < insertRows(); ++i)
            panel().keyPressed(key(juce::KeyPress::downKey));
        ASSERT_EQ(panel().getFocusedRowForTest(), (synth::ui::MixerRowRef{synth::ui::MixerRowKind::Send, 0}));
    }

    juce::String insertUuid(int row) { return column().getInsertList().getRowUuid(row); }

    synth::ui::MixerInsertList& inserts() { return column().getInsertList(); }
    synth::ui::MixerSendList& sends() { return column().getSendList(); }
    juce::Point<int> insertPoint(int row) { return inserts().getRowBounds(row).withTrimmedRight(56).getCentre(); }
    // The default chain comes with bypassed modules; a test about an active row turns them on.
    void unbypassAll() {
        for (int row = 0; row < inserts().getRowCount(); ++row)
            if (auto* bypass = inserts().getBypassButtonForTest(row); bypass != nullptr && bypass->getToggleState()) {
                inserts().toggleBypassForRow(row);
                panel().rebuild();
            }
    }
    // Room for every section, so a press on a send row lands on it.
    void showOn(NativeHost& host) {
        host.setSize(1400, 780);
        panel().setBounds(0, 0, 1400, 700);
        host.canvas.setBounds(0, 710, 1400, 60);
    }
    juce::Point<int> sendNamePoint(int row) {
        const auto bounds = sends().getRowBounds(row);
        return {bounds.getX() + 10, bounds.getCentreY()};
    }
};

} // namespace synth::test::mixer
