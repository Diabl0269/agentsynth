// AllEqsProjectTests.cpp -- the All EQs window in the whole app: closed by another project and by
// the app going away; and, where a real window can open, where the keyboard is.

#include "AllEqsAppRig.h"
#include "TestPaths.h"

using AppRig = synth::test::AllEqsAppRig;

namespace {
juce::Button* spectrumToggleIn(juce::Component& parent) {
    for (auto* child : parent.getChildren()) {
        if (auto* button = dynamic_cast<juce::Button*>(child);
            button != nullptr && button->getButtonText() == "Show Spectrum")
            return button;
        if (auto* found = spectrumToggleIn(*child))
            return found;
    }
    return nullptr;
}
} // namespace

TEST(AllEqsInTheApp, AnotherProjectClosesItAlsoWithASwitchOnItsWay) {
    AppRig rig;
    rig.open(0);
    const auto window = rig.window();
    ASSERT_NE(window.getComponent(), nullptr);
    rig.host().showEq(rig.uuid(1));
    ASSERT_TRUE(rig.app->openProjectForTest(
        juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("eq-compare-band.agsproj")));
    EXPECT_EQ(window.getComponent(), nullptr);
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getWindow(), nullptr) << "the new project's EQs do not open it";
}

TEST(AllEqsInTheApp, ANewPatchAndAFactoryPresetCloseIt) {
    AppRig rig;
    rig.open(0);
    auto window = rig.window();
    ASSERT_NE(window.getComponent(), nullptr);
    rig.app->newPatchForTest();
    EXPECT_EQ(window.getComponent(), nullptr);

    rig.app->simulateAddAudioTrackClick();
    rig.open(0);
    window = rig.window();
    ASSERT_NE(window.getComponent(), nullptr);
    rig.app->simulateLoadFactoryPresetForTest(0);
    EXPECT_EQ(window.getComponent(), nullptr);
}

TEST(AllEqsInTheApp, TheAppAndTheEngineTakeItWithThem) {
    AppRig rig;
    rig.open(0);
    auto window = rig.window();
    ASSERT_NE(window.getComponent(), nullptr);
    rig.app.reset();
    EXPECT_EQ(window.getComponent(), nullptr);

    AppRig stopped;
    stopped.open(0);
    window = stopped.window();
    ASSERT_NE(window.getComponent(), nullptr);
    stopped.app->getAudioEngine().onBeforeShutdown(); // what a plugin's processor runs first
    EXPECT_EQ(window.getComponent(), nullptr);
}

class AllEqsKeyboardFocus : public NeedsDisplayTest {};

TEST_F(AllEqsKeyboardFocus, ItFollowsASwitchAndStaysOutOfTheWindowWhenItWasElsewhere) {
    AppRig rig(/*native*/ true);
    rig.open(0);
    ASSERT_NE(rig.window().getComponent(), nullptr);
    const auto focused = [&](juce::Component& c) { return c.hasKeyboardFocus(true); };
    auto* toggle = spectrumToggleIn(*rig.window());
    ASSERT_NE(toggle, nullptr);
    toggle->grabKeyboardFocus();
    if (!synth::test::waitUntil([&] { return focused(*toggle); }, 3000))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    rig.host().showEq(rig.uuid(1));
    synth::test::flushMessageQueue();
    ASSERT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    toggle = spectrumToggleIn(*rig.window());
    ASSERT_NE(toggle, nullptr);
    EXPECT_TRUE(focused(*toggle)) << "the matching control of the new body";

    juce::TextButton elsewhere("Main window");
    elsewhere.setBounds(0, 0, 80, 30);
    elsewhere.addToDesktop(0);
    elsewhere.setVisible(true);
    elsewhere.toFront(true);
    elsewhere.grabKeyboardFocus();
    ASSERT_TRUE(synth::test::waitUntil([&] { return focused(elsewhere); }, 3000));
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(1)->nodeID);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(0));
    EXPECT_FALSE(focused(*rig.window()));
    elsewhere.removeFromDesktop();
}
