// TransportPressFocusTests.cpp -- a press on a transport button leaves Space to the song: it never takes the
// keyboard, and a button or text field that held it hands it to the open editor or the clip lanes. Presses and keys go
// through the window's peer, so JUCE's own focus rules run.
#include "../../TestSettingsHelpers.h"
#include "../../TestWait.h"
#include "../Layout/RealKeyDelivery.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include <gtest/gtest.h>

namespace {

using Tab = synth::ui::BottomDockComponent::Tab;
using synth::test::real_keys::deliver;
using synth::test::real_keys::kSpace;
using synth::test::real_keys::takeFocus;

class MockProviderTPF : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockTPF"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"MockModel"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return "MockModel"; }
    void setRequestTimeoutMs(int) override {}
    int getRequestTimeoutMs() const override { return 0; }
};

class TransportPressFocusTest : public ::testing::Test {
protected:
    auto& panel() { return mc_->getTimelinePanel(); }
    auto& bar() { return panel().getTransportBar(); }

    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true; // the suite's windows hide behind the developer's
        mc_ = std::make_unique<MainComponent>(std::make_unique<MockProviderTPF>());
        mc_->setSize(1400, 900);
        mc_->getAudioEngine().suspendDeviceCallback();
        mc_->newPatchForTest();
        mc_->addToDesktop(0);
        mc_->setVisible(true);
        mc_->simulateAddMidiTrackClick();
        mc_->setMainViewForTest(Tab::Timeline);
        mc_->resized();
        ASSERT_TRUE(synth::test::waitUntil(
            [&] { return panel().getClipLaneArea().isShowing() && bar().getRecordButton().getWidth() > 0; }, 3000));
        ASSERT_TRUE(takeFocus(panel().getClipLaneArea())) << "this machine would not give a window the keyboard";
    }
    void TearDown() override {
        juce::ComponentPeer::ignoreWindowOrderForHitTests = false;
        mc_.reset();
    }

    void click(juce::Component& target) {
        juce::String error;
        ASSERT_TRUE(synth::testmode::click(target, target.getLocalBounds().getCentre(), synth::testmode::Button::left,
                                           1, {}, error))
            << error;
        synth::test::flushMessageQueue();
    }

    static juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }

    synth::test::PersistedKeysGuard guard_{{"bottomDockVisible", "bottomDockActiveTab", "bottomDockTabOrder"}};
    std::unique_ptr<MainComponent> mc_;
};

TEST_F(TransportPressFocusTest, APressOnAnyTransportButtonNeverTakesTheKeys) {
    for (auto* button :
         {&bar().getReturnToStartButton(), &bar().getPlayStopButton(), &bar().getRecordButton(), &bar().getLoopButton(),
          &bar().getPunchButton(), &bar().getMetronomeButton(), &bar().getTapButton()}) {
        EXPECT_FALSE(button->getMouseClickGrabsKeyboardFocus()) << button->getName();
        EXPECT_TRUE(button->getWantsKeyboardFocus()) << button->getName() << " stays a Tab stop";
    }
}

TEST_F(TransportPressFocusTest, APressHandsTheKeysFromASidePaneButtonToTheClipLanes) {
    auto& stale = panel().getSidePaneButton();
    for (auto* button : {&bar().getReturnToStartButton(), &bar().getPlayStopButton(), &bar().getRecordButton(),
                         &bar().getLoopButton(), &bar().getTapButton()}) {
        ASSERT_TRUE(takeFocus(stale));
        click(*button);
        EXPECT_EQ(focused(), &panel().getClipLaneArea()) << button->getName();
    }
}

TEST_F(TransportPressFocusTest, SpaceAfterThePressNeverPressesTheButtonThatHadTheKeys) {
    auto& stale = panel().getSidePaneButton();
    int presses = 0;
    stale.onClick = [&] { ++presses; };
    ASSERT_TRUE(takeFocus(stale));
    click(bar().getRecordButton());
    ASSERT_NE(focused(), nullptr);
    deliver(*focused(), kSpace);
    EXPECT_EQ(presses, 0);
}

TEST_F(TransportPressFocusTest, APressCommitsAnOpenTempoFieldAndLeavesIt) {
    ASSERT_TRUE(takeFocus(bar().getBpmLabel()));
    bar().getBpmLabel().showEditor();
    synth::test::flushMessageQueue(); // the label leaves its modal state one turn later
    ASSERT_NE(dynamic_cast<juce::TextEditor*>(focused()), nullptr);
    click(bar().getPlayStopButton());
    EXPECT_EQ(focused(), &panel().getClipLaneArea());
    EXPECT_FALSE(bar().getBpmLabel().isBeingEdited());
}

TEST_F(TransportPressFocusTest, APressLeavesTheKeysOnAnEditSurface) {
    click(bar().getRecordButton());
    EXPECT_EQ(focused(), &panel().getClipLaneArea());
}

TEST_F(TransportPressFocusTest, SpaceStillPressesATabFocusedRecord) {
    int toggles = 0;
    bar().onRecordToggled = [&](bool) { ++toggles; };
    ASSERT_TRUE(takeFocus(bar().getRecordButton()));
    deliver(bar().getRecordButton(), kSpace);
    EXPECT_EQ(toggles, 1);
}

TEST_F(TransportPressFocusTest, APressOnTheStatusBarTransportDoesTheSame) {
    ASSERT_TRUE(takeFocus(panel().getSidePaneButton()));
    click(mc_->getStatusBar().getTransportButton());
    EXPECT_EQ(focused(), &panel().getClipLaneArea());
}

TEST_F(TransportPressFocusTest, AStatusBarPressWithTheTimelineClosedStillTakesTheKeysOffAButton) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->getBottomDock().setVisible(false);
    mc_->resized();
    auto& stale = mc_->getStatusBar().getTransportButton();
    ASSERT_TRUE(takeFocus(stale));
    click(mc_->getStatusBar().getTransportButton());
    EXPECT_NE(focused(), &stale);
}

} // namespace
