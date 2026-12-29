// PreferencesSettingsTabAgentServerTests.cpp: the AI category's agent server switch -- absent where the app has no
// server (a plugin), off by default, a real click or Return turns the server on and saves the choice, the Copy button
// copies the connect command, and turning it off stops the server.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AI/Mcp/McpAgentAsk.h"
#include "AI/Mcp/McpServerController.h"
#include "PreferencesSettingsTabTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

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
    juce::File keyFile{juce::File::createTempFile(".agentkey")};
    synth::mcp::McpServerController controller{std::make_unique<NoTools>(), "1.0", keyFile};
    ~Server() { keyFile.deleteFile(); }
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
    EXPECT_EQ(toggle.getTitle(), "MCP server: let AI agents on this computer edit your patch");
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
    // The key lasts (30 days unless chosen), so the row says when it ends rather than asking for a re-paste.
    EXPECT_TRUE(rig.tab.agentServerStatusForTest().getText().contains("This key works until"));
    auto& copy = rig.tab.agentServerCopyButtonForTest();
    EXPECT_TRUE(copy.isVisible());
    EXPECT_EQ(copy.getTitle(), "Copy setup");
    EXPECT_TRUE(copy.getTooltip().isNotEmpty());

    juce::String copied;
    rig.tab.setClipboardWriterForTest([&copied](const juce::String& text) { copied = text; });
    clickThroughMouse(copy);
    drain();
    EXPECT_EQ(copied, server.controller.getConnectCommand());
    rig.tab.agentSetupComboForTest().setSelectedId(2, juce::sendNotificationSync); // Codex
    clickThroughMouse(copy);
    drain();
    EXPECT_TRUE(copied.contains("[mcp_servers.agent-synth]"));
    EXPECT_EQ(copied, server.controller.getSetupText(synth::mcp::AgentKind::codex));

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

TEST_F(PreferencesSettingsTabTest, TheKeyRowsAppearWithTheSwitchAndDefaultToThirtyDays) {
    Server server;
    Rig rig(appProperties);
    auto& combo = rig.tab.agentKeyLifetimeComboForTest();
    EXPECT_EQ(combo.getSelectedId(), 3); // 30 days
    EXPECT_FALSE(combo.isVisible());
    EXPECT_FALSE(rig.tab.agentKeyNewButtonForTest().isVisible());
    rig.tab.setAgentServerEnabled(true);
    drain();
    EXPECT_TRUE(combo.isVisible());
    EXPECT_TRUE(rig.tab.agentKeyNewButtonForTest().isVisible());
    EXPECT_FALSE(rig.tab.agentKeyDaysEditorForTest().isVisible()); // only for Custom days
    for (juce::Component* c :
         {static_cast<juce::Component*>(&combo), static_cast<juce::Component*>(&rig.tab.agentSetupComboForTest()),
          static_cast<juce::Component*>(&rig.tab.agentKeyNewButtonForTest()),
          static_cast<juce::Component*>(&rig.tab.agentServerCopyButtonForTest())}) {
        EXPECT_TRUE(c->getWantsKeyboardFocus());
        EXPECT_TRUE(c->getTitle().isNotEmpty());
        auto* tip = dynamic_cast<juce::SettableTooltipClient*>(c);
        ASSERT_NE(tip, nullptr);
        EXPECT_TRUE(tip->getTooltip().isNotEmpty());
    }
}

TEST_F(PreferencesSettingsTabTest, ChoosingHowLongTheKeyLastsIsSavedAndReachesTheServer) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setAgentServerEnabled(true);
    drain();
    auto& combo = rig.tab.agentKeyLifetimeComboForTest();
    combo.setSelectedId(2, juce::sendNotificationSync); // 7 days
    EXPECT_EQ(appProperties.getUserSettings()->getIntValue(synth::mcp::kAgentKeyDaysSettingKey, -9), 7);
    EXPECT_EQ(server.controller.getLifetimeDays(), 7);
    combo.setSelectedId(1, juce::sendNotificationSync); // every start
    EXPECT_EQ(server.controller.getLifetimeDays(), synth::mcp::kAgentKeyEveryStart);
    EXPECT_TRUE(rig.tab.agentServerStatusForTest().getText().contains("until Agent Synth closes"));
    combo.setSelectedId(5, juce::sendNotificationSync); // never, with its one-line warning
    EXPECT_EQ(server.controller.getLifetimeDays(), synth::mcp::kAgentKeyNever);
    EXPECT_TRUE(rig.tab.agentServerStatusForTest().getText().contains("never expires"));
    EXPECT_EQ(server.controller.getKeyExpiryMs(), 0);
}

TEST_F(PreferencesSettingsTabTest, AnyNumberOfDaysCanBeTypedAndIsKeptBetweenOneAndThirtySixFifty) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setAgentServerEnabled(true);
    rig.tab.agentKeyLifetimeComboForTest().setSelectedId(6, juce::sendNotificationSync); // Custom days
    drain();
    auto& editor = rig.tab.agentKeyDaysEditorForTest();
    EXPECT_TRUE(editor.isVisible());
    const auto commit = [&](const juce::String& text) {
        editor.setText(text, juce::dontSendNotification);
        editor.onReturnKey();
    };
    commit("45");
    EXPECT_EQ(server.controller.getLifetimeDays(), 45);
    commit("9999");
    EXPECT_EQ(server.controller.getLifetimeDays(), 3650);
    EXPECT_EQ(editor.getText(), "3650");
    commit("0"); // zero is not "never": that has its own choice
    EXPECT_EQ(server.controller.getLifetimeDays(), 1);
    commit("");
    EXPECT_EQ(server.controller.getLifetimeDays(), 1);
    EXPECT_EQ(appProperties.getUserSettings()->getIntValue(synth::mcp::kAgentKeyDaysSettingKey, -9), 1);
}

TEST_F(PreferencesSettingsTabTest, ASavedCustomLifetimeIsShownWhenTheTabOpens) {
    appProperties.getUserSettings()->setValue(synth::mcp::kAgentKeyDaysSettingKey, 45);
    Server server;
    Rig rig(appProperties);
    EXPECT_EQ(rig.tab.agentKeyLifetimeComboForTest().getSelectedId(), 6);
    EXPECT_EQ(rig.tab.agentKeyDaysEditorForTest().getText(), "45");
    EXPECT_EQ(server.controller.getLifetimeDays(), 45);
    appProperties.getUserSettings()->removeValue(synth::mcp::kAgentKeyDaysSettingKey);
}

TEST_F(PreferencesSettingsTabTest, NewKeyRevokesTheOldSetupAndKeepsTheAddress) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setAgentServerEnabled(true);
    drain();
    const auto before = server.controller.getConnectCommand();
    const auto url = server.controller.getUrl();
    clickThroughMouse(rig.tab.agentKeyNewButtonForTest());
    drain();
    EXPECT_NE(server.controller.getConnectCommand(), before);
    EXPECT_EQ(server.controller.getUrl(), url);
    EXPECT_TRUE(server.controller.isRunning());
}

// The second switch, "Let agents use Agent Synth's AI": hidden while the server is off, shown under the key rows while
// it is on, off by default, and a click saves it and reaches the running controller at once.
TEST_F(PreferencesSettingsTabTest, TheAgentAiSwitchShowsOnlyWithTheServerAndSavesItsChoice) {
    Server server;
    Rig rig(appProperties);
    auto& toggle = rig.tab.agentAiToggleForTest();
    EXPECT_FALSE(toggle.isVisible()) << "hidden while the server switch is off";
    EXPECT_FALSE(rig.tab.agentAiPlainLineForTest().isVisible());

    rig.tab.setAgentServerEnabled(true);
    drain();
    ASSERT_TRUE(toggle.isVisible());
    EXPECT_TRUE(rig.tab.agentAiPlainLineForTest().isVisible());
    EXPECT_EQ(toggle.getTitle(), "Let agents use Agent Synth's AI (counts against your AI uses)");
    EXPECT_EQ(toggle.getComponentID(), "agentAiToggle");
    EXPECT_TRUE(toggle.getTooltip().isNotEmpty());
    EXPECT_TRUE(toggle.getWantsKeyboardFocus());
    EXPECT_TRUE(rig.tab.agentAiPlainLineForTest().getText().startsWith("Your agent can ask our AI"));
    EXPECT_GT(toggle.getY(), rig.tab.agentKeyNewButtonForTest().getY()) << "under the key rows";
    EXPECT_FALSE(toggle.getToggleState()) << "off by default";
    EXPECT_FALSE(server.controller.isAgentAiAllowed());

    clickThroughMouse(toggle);
    drain();
    EXPECT_TRUE(toggle.getToggleState());
    EXPECT_TRUE(server.controller.isAgentAiAllowed());
    EXPECT_TRUE(appProperties.getUserSettings()->getBoolValue(synth::mcp::kAgentAiEnabledSettingKey, false));

    // The keyboard flips it as it does the server switch (Return reaches Button::keyPressed; Space is JUCE's own).
    EXPECT_TRUE(static_cast<juce::Component&>(toggle).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::waitUntil([&] { return !server.controller.isAgentAiAllowed(); });
    EXPECT_FALSE(server.controller.isAgentAiAllowed()) << "the keyboard flips it back";
    EXPECT_FALSE(appProperties.getUserSettings()->getBoolValue(synth::mcp::kAgentAiEnabledSettingKey, true));

    rig.tab.setAgentServerEnabled(false);
    drain();
    EXPECT_FALSE(toggle.isVisible()) << "it goes with the server switch";
    appProperties.getUserSettings()->removeValue(synth::mcp::kAgentAiEnabledSettingKey);
}

namespace {
// The light lines between the groups of the AI page: each sits in the gap between two rows, never across one.
void expectLinesBetweenRows(PreferencesSettingsTab& tab, size_t count) {
    const auto& lines = tab.getDividerBoundsForTest();
    ASSERT_EQ(lines.size(), count);
    for (const auto& line : lines) {
        EXPECT_EQ(line.getX(), synth::ui::kSwitchToggleTextX) << "starts at the text column";
        for (auto* child : tab.getContentHostForTest().getChildren())
            if (child->isVisible())
                EXPECT_FALSE(child->getBounds().intersects(line)) << "across " << child->getTitle();
    }
}
} // namespace

TEST_F(PreferencesSettingsTabTest, LightLinesSplitTheAiPageIntoItsGroups) {
    Server server;
    Rig rig(appProperties);
    {
        SCOPED_TRACE("server off: chat switches | server");
        expectLinesBetweenRows(rig.tab, 1);
    }
    EXPECT_LT(rig.tab.getDividerBoundsForTest()[0].getY(), rig.tab.agentServerToggleForTest().getY());

    rig.tab.setAgentServerEnabled(true);
    drain();
    SCOPED_TRACE("server on: chat | server | key rows | agent AI");
    expectLinesBetweenRows(rig.tab, 3);
    const auto& lines = rig.tab.getDividerBoundsForTest();
    EXPECT_GT(lines[1].getY(), rig.tab.agentServerStatusForTest().getBottom() - 1);
    EXPECT_LT(lines[1].getY(), rig.tab.agentKeyLifetimeComboForTest().getY());
    EXPECT_GT(lines[2].getY(), rig.tab.agentKeyNewButtonForTest().getBottom() - 1);
    EXPECT_LT(lines[2].getY(), rig.tab.agentAiToggleForTest().getY());
}

TEST_F(PreferencesSettingsTabTest, ASearchThatHidesTheChatSwitchesLeavesNoLineAboveTheServer) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setSearchFilterForTest("MCP");
    drain();
    ASSERT_TRUE(rig.tab.agentServerToggleForTest().isVisible());
    ASSERT_FALSE(rig.tab.applyPlansToggleForTesting().isVisible());
    for (const auto& line : rig.tab.getDividerBoundsForTest())
        EXPECT_GT(line.getY(), rig.tab.agentServerToggleForTest().getY()) << "no line with nothing above it";
}

TEST_F(PreferencesSettingsTabTest, ASearchThatHidesTheServerLeavesNoLineBelowTheChatSwitches) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setSearchFilterForTest("follow-up suggestions");
    drain();
    ASSERT_TRUE(rig.tab.applyPlansToggleForTesting().isVisible()) << "the chat switches are one group";
    ASSERT_FALSE(rig.tab.agentServerToggleForTest().isVisible());
    EXPECT_TRUE(rig.tab.getDividerBoundsForTest().empty());
}

TEST_F(PreferencesSettingsTabTest, WithNoServerTheAiPageHasNoGroupLine) {
    Rig rig(appProperties);
    EXPECT_TRUE(rig.tab.getDividerBoundsForTest().empty());
}

TEST_F(PreferencesSettingsTabTest, TheGroupLinesFadeWithTheRowsUnderThem) {
    Server server;
    Rig rig(appProperties);
    const FadeAnimateGuard guard;
    rig.tab.setAgentServerEnabled(true);
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    rig.tab.flushLayoutForTest();
    const auto alphas = rig.tab.getDividerAlphasForTest();
    ASSERT_EQ(alphas.size(), 3u);
    EXPECT_EQ(alphas[0], 1.0f) << "the chat line stays";
    EXPECT_LT(alphas[1], 1.0f);
    EXPECT_LT(alphas[2], 1.0f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    rig.tab.flushLayoutForTest();
    for (float alpha : rig.tab.getDividerAlphasForTest())
        EXPECT_EQ(alpha, 1.0f);
}

TEST_F(PreferencesSettingsTabTest, ASearchWithRowsFromAnEarlierCategoryGivesTheServerOneFullWidthLine) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setSearchFilterForTest("patch");
    drain();
    auto& toggle = rig.tab.agentServerToggleForTest();
    ASSERT_TRUE(toggle.isVisible());
    ASSERT_FALSE(rig.tab.applyPlansToggleForTesting().isVisible());
    ASSERT_GT(toggle.getY(), 0) << "rows from another category sit above";
    std::vector<juce::Rectangle<int>> above;
    for (const auto& line : rig.tab.getDividerBoundsForTest())
        if (line.getBottom() <= toggle.getY() && line.getY() >= toggle.getY() - 12)
            above.push_back(line);
    ASSERT_EQ(above.size(), 1u);
    EXPECT_EQ(above[0].getX(), 0);
}

TEST_F(PreferencesSettingsTabTest, FoldingTheAiSectionTakesItsGroupLinesWithIt) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setAgentServerEnabled(true);
    rig.tab.setSelectedCategory(Category::All);
    rig.tab.setSectionCollapsed(Category::AI, false);
    drain();
    const auto innerLines = [&rig] {
        int count = 0;
        for (const auto& line : rig.tab.getDividerBoundsForTest())
            count += line.getX() == synth::ui::kSwitchToggleTextX ? 1 : 0;
        return count;
    };
    EXPECT_EQ(innerLines(), 3);
    rig.tab.setSectionCollapsed(Category::AI, true);
    drain();
    ASSERT_FALSE(rig.tab.agentServerToggleForTest().isVisible());
    EXPECT_EQ(innerLines(), 0);
    rig.tab.setSectionCollapsed(Category::AI, false);
}

TEST_F(PreferencesSettingsTabTest, TheGroupLinesFadeOutWithTheRowsUnderThem) {
    Server server;
    Rig rig(appProperties);
    rig.tab.setAgentServerEnabled(true);
    drain();
    const FadeAnimateGuard guard;
    rig.tab.setAgentServerEnabled(false);
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    rig.tab.flushLayoutForTest();
    const auto alphas = rig.tab.getDividerAlphasForTest();
    ASSERT_EQ(alphas.size(), 3u) << "the lines stay while their rows fade";
    EXPECT_EQ(alphas[0], 1.0f);
    EXPECT_LT(alphas[2], 1.0f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    rig.tab.flushLayoutForTest();
    EXPECT_EQ(rig.tab.getDividerBoundsForTest().size(), 1u);
}

TEST_F(PreferencesSettingsTabTest, TheMutedHintsTakeTheNewThemesTextColour) {
    Server server;
    Rig rig(appProperties);
    juce::LookAndFeel_V4 theme;
    theme.setColour(juce::Label::textColourId, juce::Colours::red);
    rig.tab.setLookAndFeel(&theme);
    const auto expected = juce::Colours::red.withAlpha(0.65f);
    EXPECT_EQ(rig.tab.agentServerPlainLineForTest().findColour(juce::Label::textColourId), expected);
    EXPECT_EQ(rig.tab.agentAiPlainLineForTest().findColour(juce::Label::textColourId), expected);
    rig.tab.setLookAndFeel(nullptr);
}
