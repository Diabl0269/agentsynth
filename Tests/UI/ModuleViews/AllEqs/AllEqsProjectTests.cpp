// AllEqsProjectTests.cpp -- the All EQs window in the whole app: closed by another project and by
// the app going away; and, where a real window can open, where the keyboard is.

#include "../../../TestWait.h"
#include "../../../fixtures/saved-project/SavedProjectFixture.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "MainComponent/MainComponent.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/AllEqs/AllEqsWindow.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>

using synth::ui::AllEqsHost;
using synth::ui::AllEqsWindow;

namespace {

/** The app with two audio tracks, each with an EQ on its channel. */
struct AppRig {
    std::unique_ptr<MainComponent> app;

    explicit AppRig(bool native = false) {
        AllEqsHost::setCreatesNativeWindowsForTest(native);
        app = std::make_unique<MainComponent>(std::make_unique<synth::test::SavedProjectFixtureProvider>());
        app->setSize(1400, 900);
        app->getAudioEngine().suspendDeviceCallback();
        app->newPatchForTest();
        app->simulateAddAudioTrackClick();
        app->simulateAddAudioTrackClick();
        synth::test::flushMessageQueue();
    }
    ~AppRig() {
        app.reset();
        AllEqsHost::setCreatesNativeWindowsForTest(true);
    }

    AllEqsHost& host() { return app->getGraphEditor().getCardKeyboard().getAllEqs(); }
    juce::AudioProcessorGraph::Node* eq(int i) {
        for (auto* node : app->getAudioEngine().getGraph().getNodes())
            if (dynamic_cast<ParametricEQModule*>(node->getProcessor()) != nullptr && i-- == 0)
                return node;
        return nullptr;
    }
    juce::String uuid(int i) { return synth::AIStateMapper::ensureNodeUuid(eq(i)); }
    void open(int i) {
        ASSERT_NE(eq(i), nullptr);
        host().showEq(uuid(i));
        synth::test::flushMessageQueue();
    }
    juce::Component::SafePointer<AllEqsWindow> window() { return host().getWindow(); }
};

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
    rig.host().getBody()->getSpectrumToggle().grabKeyboardFocus();
    if (!synth::test::waitUntil([&] { return focused(rig.host().getBody()->getSpectrumToggle()); }, 3000))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    rig.host().showEq(rig.uuid(1));
    synth::test::flushMessageQueue();
    ASSERT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    EXPECT_TRUE(focused(rig.host().getBody()->getSpectrumToggle())) << "the matching control of the new body";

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
