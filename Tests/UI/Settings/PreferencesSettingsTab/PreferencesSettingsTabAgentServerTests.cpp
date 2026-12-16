// PreferencesSettingsTabAgentServerTests.cpp: the AI category's agent server switch -- absent where the app has no
// server (a plugin), off by default, a real click or Return turns the server on and saves the choice, the Copy button
// copies the connect command, and turning it off stops the server.
#include "../../../TestWait.h"
#include "AI/Mcp/McpServerController.h"
#include "PreferencesSettingsTabTestFixture.h"
#include "UI/Layout/ReducedMotion.h"

namespace {

using Category = PreferencesSettingsTab::Category;

void clickThroughMouse(juce::Component& component) {
    const auto centre = component.getLocalBounds().toFloat().getCentre();
    const auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    const auto now = juce::Time::getCurrentTime();
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto event = [&](juce::ModifierKeys m) {
        return juce::MouseEvent(source, centre, m, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &component, &component, now, centre,
                                now, 1, false);
    };
    component.mouseEnter(event(juce::ModifierKeys()));
    component.mouseDown(event(mods));
    component.mouseUp(event(juce::ModifierKeys()));
}

void drain() {
    for (int i = 0; i < 3; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
}

struct NoTools : synth::mcp::McpTools {
    juce::var listTools() override { return juce::Array<juce::var>(); }
    bool hasTool(const juce::String&) const override { return false; }
    synth::mcp::McpToolResult callTool(const juce::String&, const juce::var&) override { return {}; }
};

struct Server {
    synth::mcp::McpServerController controller{std::make_unique<NoTools>(), "1.0"};
};

struct Rig {
    PreferencesSettingsTab tab;
    explicit Rig(juce::ApplicationProperties& props)
        : tab(props) {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        tab.setSize(500, 700);
        tab.setVisible(true);
        tab.setSelectedCategory(Category::AI);
        drain();
    }
    ~Rig() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
};

} // namespace

TEST_F(PreferencesSettingsTabTest, WithNoServerTheAgentSwitchIsNeverShown) {
    ASSERT_EQ(synth::mcp::McpServerController::current(), nullptr);
    Rig rig(appProperties);
    EXPECT_EQ(rig.tab.agentServerToggleForTest().getParentComponent(), nullptr);
    EXPECT_FALSE(rig.tab.agentServerToggleForTest().isVisible());
}

TEST_F(PreferencesSettingsTabTest, TheAgentSwitchIsOffByDefaultAndAClickStartsAndSavesIt) {
    Server server;
    Rig rig(appProperties);
    auto& toggle = rig.tab.agentServerToggleForTest();
    ASSERT_TRUE(toggle.isVisible());
    EXPECT_EQ(toggle.getTitle(), "Let AI agents on this computer edit your patch");
    EXPECT_TRUE(toggle.getTooltip().isNotEmpty());
    EXPECT_FALSE(toggle.getToggleState());
    EXPECT_FALSE(server.controller.isRunning());
    EXPECT_FALSE(rig.tab.agentServerCopyButtonForTest().isVisible());

    clickThroughMouse(toggle);
    drain();
    EXPECT_TRUE(server.controller.isRunning());
    EXPECT_TRUE(toggle.getToggleState());
    EXPECT_TRUE(appProperties.getUserSettings()->getBoolValue(synth::mcp::kAgentServerEnabledSettingKey, false));
    EXPECT_TRUE(rig.tab.agentServerStatusForTest().getText().contains(server.controller.getUrl()));
    // The key changes on either, so the row says both.
    EXPECT_TRUE(rig.tab.agentServerStatusForTest().getText().contains("restart or off and on"));
    auto& copy = rig.tab.agentServerCopyButtonForTest();
    EXPECT_TRUE(copy.isVisible());
    EXPECT_EQ(copy.getTitle(), "Copy connect command");
    EXPECT_TRUE(copy.getTooltip().isNotEmpty());

    juce::String copied;
    rig.tab.setClipboardWriterForTest([&copied](const juce::String& text) { copied = text; });
    clickThroughMouse(copy);
    drain();
    EXPECT_EQ(copied, server.controller.getConnectCommand());

    clickThroughMouse(toggle);
    drain();
    EXPECT_FALSE(server.controller.isRunning());
    EXPECT_FALSE(appProperties.getUserSettings()->getBoolValue(synth::mcp::kAgentServerEnabledSettingKey, true));
}

TEST_F(PreferencesSettingsTabTest, TheAgentSwitchTakesKeyboardFocusAndReturnTurnsItOn) {
    Server server;
    Rig rig(appProperties);
    auto& toggle = rig.tab.agentServerToggleForTest();
    EXPECT_TRUE(toggle.getWantsKeyboardFocus());
    EXPECT_TRUE(static_cast<juce::Component&>(toggle).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::waitUntil([&] { return server.controller.isRunning(); });
    EXPECT_TRUE(server.controller.isRunning());
    EXPECT_TRUE(rig.tab.agentServerCopyButtonForTest().getWantsKeyboardFocus());
}

TEST_F(PreferencesSettingsTabTest, TheAgentSwitchShowsTheServerAlreadyRunning) {
    Server server;
    juce::String error;
    ASSERT_TRUE(server.controller.setRunning(true, error));
    Rig rig(appProperties);
    EXPECT_TRUE(rig.tab.agentServerToggleForTest().getToggleState());
    EXPECT_TRUE(rig.tab.agentServerCopyButtonForTest().isVisible());
}
