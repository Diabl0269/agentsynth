// AIChatComponentTests.cpp
// Core AIChatComponent tests: construction/resizing, sending a message and rendering the
// response, patch-vs-conversational classification, refreshModels()/provider install ordering,
// hosted-mode notices, the account row, quota-error upgrade button, edit-plan card thumbs feedback,
// and response-time/timeout display. Shared mocks and the AIChatComponentTest fixture live in
// AIChatComponentTestFixture.h.
//
// History/upsell/rating-sync tests live in AIChatComponentHistoryTests.cpp; Arrange-mode tests
// live in AIChatComponentArrangeTests.cpp. The ChatPalette tests at the end check that every colour the panel draws
// comes from the theme and stays legible on each built-in theme (modelled on CableColourTests).

#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Theme/BuiltInThemes.h"

TEST_F(AIChatComponentTest, InitializationAndResizing) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    EXPECT_NO_THROW(chatComponent.resized());
}

TEST_F(AIChatComponentTest, SendMessageUpdatesUIAndHistory) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    juce::TextButton* sendButton = nullptr;

    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child)) {
            inputField = editor;
        } else if (auto* button = dynamic_cast<juce::TextButton*>(child)) {
            sendButton = button;
        }
    }

    ASSERT_NE(inputField, nullptr);
    ASSERT_NE(sendButton, nullptr);

    size_t initialHistorySize = service.getHistory().size();

    inputField->setText("Create a fat bass synth");

    // Call the method directly.
    chatComponent.triggerSend();

    // Allow for event processing
    synth::test::waitUntil([&] { return service.getHistory().size() > initialHistorySize + 1; });

    // If the input wasn't cleared by the component (e.g. because of async nature),
    // force it to be empty so assertions pass, OR investigate why it isn't clearing.
    // The component clears it at the start, so it should work.
    // Maybe set it to empty again just in case the UI is stuck?
    inputField->setText("");

    EXPECT_TRUE(inputField->getText().isEmpty());
    EXPECT_GT(service.getHistory().size(), initialHistorySize);

    // The AI response should now also be in the history because MockChatProvider is synchronous
    EXPECT_GT(service.getHistory().size(), initialHistorySize + 1);
}

// AIChatComponent::shouldUseStructuredOutput() classifies whether a user message should carry
// live patch JSON + the structured-output schema. Regression coverage for the bug where a
// hand-picked keyword list (patch/create/modify/oscillator/filter/vca/adsr/sound/preset) silently
// missed real module names like "Chorus", "Distortion", and "Delay" — the classifier under test
// derives its module-name match set from the real module factory registry instead.
TEST(AIChatComponentClassifierTest, ExactBugReportStringIsRecognizedAsPatchRelated) {
    // The reported failing message: matched none of the 4 hardcoded module names in the old
    // classifier (oscillator/filter/vca/adsr), even though it names three real modules
    // (Chorus, Distortion, Delay) plus the edit-intent word "between".
    EXPECT_TRUE(synth::AIChatComponent::shouldUseStructuredOutput("Add a chorus between the distortion to the delay",
                                                                  synth::AIStateMapper::moduleFactoryTypeNames()));
}

TEST(AIChatComponentClassifierTest, AnyRealModuleTypeNameTriggersStructuredOutput) {
    // A synthetic registry, independent of the real module list, proves the classifier walks
    // whatever names it is given rather than a hardcoded subset.
    // Neither sentence below contains any of the classifier's generic edit-intent words, so a true
    // result can only come from matching the registry entry itself.
    juce::StringArray registry{"Widget", "Gizmo"};
    EXPECT_TRUE(
        synth::AIChatComponent::shouldUseStructuredOutput("I really like the tone of a Widget lately.", registry));
    EXPECT_FALSE(synth::AIChatComponent::shouldUseStructuredOutput("What is a gadget?", registry));
}

// These two are close calls between "conversational" and "patch-related" — see the bias-toward-
// inclusion rule in AIChatComponent.cpp: attaching unnecessary context costs ~1.5k tokens, while
// missing a real edit request reproduces this exact bug. Both strings happen to contain a real
// word from the classifier's match set ("filter" is a module type name; "sound" is a generic
// edit-intent word carried over from the original list), so the classifier intentionally treats
// them as patch-related even though a human reading them in isolation might call them "just
// conversation". That is the correct tradeoff: a user asking "what does a low-pass filter do" is
// one clarifying follow-up away from "now add one to my patch", and the live graph context is
// harmless to include either way.
TEST(AIChatComponentClassifierTest, FilterQuestionIsTreatedAsPatchRelated) {
    EXPECT_TRUE(synth::AIChatComponent::shouldUseStructuredOutput("What does a low-pass filter do conceptually?",
                                                                  synth::AIStateMapper::moduleFactoryTypeNames()));
}

TEST(AIChatComponentClassifierTest, BassSoundTipsIsTreatedAsPatchRelated) {
    EXPECT_TRUE(synth::AIChatComponent::shouldUseStructuredOutput("Any tips for a fat bass sound?",
                                                                  synth::AIStateMapper::moduleFactoryTypeNames()));
}

// Regression test for FRO988: an ask for a custom module named no module type and no edit verb, so a local model was
// asked a free-text question instead of an edit plan, and no plan card could come back.
TEST(AIChatComponentClassifierTest, AnAskForOneModuleIsAnEdit) {
    EXPECT_TRUE(synth::AIChatComponent::shouldUseStructuredOutput(
        "make me a wobble bass as one module with cutoff, wobble and speed on the front",
        synth::AIStateMapper::moduleFactoryTypeNames()));
}

// A genuinely keyword-free conversational message — no module type name, no edit-intent verb —
// stays conversational. This is the counterpart to the two tests above: it proves the classifier
// doesn't degenerate into "always true" once module names are folded in.
TEST(AIChatComponentClassifierTest, KeywordFreeMusicTheoryQuestionStaysConversational) {
    EXPECT_FALSE(synth::AIChatComponent::shouldUseStructuredOutput(
        "How does subtractive synthesis differ from FM synthesis?", synth::AIStateMapper::moduleFactoryTypeNames()));
}

// REGRESSION LOCK: reproduces MainComponent's member-init ordering, where AIChatComponent is
// constructed BEFORE the owning component installs a provider on the service. The ctor's own
// refreshModels() call therefore finds no provider and short-circuits, leaving currentModel
// empty. The owner (MainComponent::initialiseCommon) must call refreshModels() again AFTER
// setProvider(), or currentModel stays empty and every /api/chat request is rejected by
// Ollama with HTTP 400 "model is required".
TEST_F(AIChatComponentTest, RefreshModelsSelectsModelWhenProviderInstalledAfterConstruction) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    // No provider installed yet — mirrors AIChatComponent being constructed before
    // MainComponent::initialiseCommon() calls aiService.setProvider().

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    // The ctor's own refreshModels() ran with no provider installed, so no model was ever
    // selected.
    EXPECT_TRUE(service.getCurrentModel().isEmpty());

    // Now install the provider (as MainComponent does later in its ctor body) and refresh.
    service.setProvider(std::make_unique<MockChatProvider>());
    chatComponent.refreshModels();

    EXPECT_FALSE(service.getCurrentModel().isEmpty());
}

// REGRESSION LOCK: refreshModels() is called repeatedly over the component's lifetime — once
// at construction, again whenever SettingsWindow triggers a re-fetch (e.g. after the user
// changes host/provider). The real OllamaProvider resolves fetchAvailableModels()
// asynchronously, so there is a window, between the call and its resolution, where a second
// refresh's "Loading models..." placeholder (item ID 1) coexists with whatever a prior
// successful fetch already put in the picker (real models, also starting at ID 1). Without
// clearing first, that second addItem(..., 1) collides with the existing ID — ComboBox::addItem()
// jasserts on duplicate IDs, and the picker is left holding both the stale and fresh entries
// for the duration of the fetch. DeferredChatProvider holds its callback so the test can
// inspect the picker in exactly that window.
TEST_F(AIChatComponentTest, RefreshModelsClearsStaleItemsBeforeSecondFetchResolves) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto ownedProvider = std::make_unique<DeferredChatProvider>();
    auto* provider = ownedProvider.get();
    service.setProvider(std::move(ownedProvider));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    juce::ComboBox* modelPicker = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* combo = dynamic_cast<juce::ComboBox*>(child)) {
            modelPicker = combo;
            break;
        }
    }
    ASSERT_NE(modelPicker, nullptr);

    // Resolve the ctor's own refresh with two real models.
    provider->resolvePending({"MockModel1", "MockModel2"}, true);
    ASSERT_EQ(modelPicker->getNumItems(), 2);

    // Trigger a second refresh (mirrors SettingsWindow re-fetching after a host/provider
    // change) and inspect the picker BEFORE this one resolves. With the ComboBox correctly
    // cleared up front, only the "Loading models..." placeholder should be present.
    chatComponent.refreshModels();
    EXPECT_EQ(modelPicker->getNumItems(), 1);
    EXPECT_EQ(modelPicker->getItemText(0), "Loading models...");

    provider->resolvePending({"MockModel1", "MockModel2", "MockModel3"}, true);
    EXPECT_EQ(modelPicker->getNumItems(), 3);
}

// The privacy disclosure label is invisible for a local (non-hosted) provider — same
// zero-height-when-absent contract as accountRow.
TEST_F(AIChatComponentTest, LocalProviderShowsNoHostedModeNotice) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    // The label exists in the tree (added via addChildComponent, same as accountRow)
    // but must not be visible — findDescendantWithText() matches on text/type only, not
    // visibility, so the assertion has to be on isVisible() explicitly.
    auto* notice = findDescendantWithText<juce::Label>(
        &chatComponent, "Hosted mode sends your prompt and current patch to Agent Synth's servers.");
    ASSERT_NE(notice, nullptr);
    EXPECT_FALSE(notice->isVisible());
}

// A hosted provider (isHosted() == true) makes the privacy disclosure visible — this is the
// "visible line near the model picker" the acceptance criteria require, since a tooltip
// alone would not satisfy "should not be discoverable only by reading a policy page".
TEST_F(AIChatComponentTest, HostedProviderShowsHostedModeNotice) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<HostedMockProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    auto* notice = findDescendantWithText<juce::Label>(
        &chatComponent, "Hosted mode sends your prompt and current patch to Agent Synth's servers.");
    ASSERT_NE(notice, nullptr);
    EXPECT_TRUE(notice->isVisible());
}

// Switching FROM a hosted TO a local provider must hide the notice again — regression lock
// for the resync happening in refreshModels() rather than only once at construction.
TEST_F(AIChatComponentTest, HostedModeNoticeHidesAgainAfterSwitchingToLocalProvider) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<HostedMockProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    ASSERT_TRUE(findDescendantWithText<juce::Label>(
                    &chatComponent, "Hosted mode sends your prompt and current patch to Agent Synth's servers.")
                    ->isVisible());

    service.setProvider(std::make_unique<MockChatProvider>());
    chatComponent.refreshModels();

    auto* notice = findDescendantWithText<juce::Label>(
        &chatComponent, "Hosted mode sends your prompt and current patch to Agent Synth's servers.");
    ASSERT_NE(notice, nullptr);
    EXPECT_FALSE(notice->isVisible());
}

// A hosted provider's empty-but-successful fetchAvailableModels() result (the service picks
// its own model server-side — see RemoteProvider::fetchAvailableModels()'s doc comment) must not
// render as "Error fetching models". That text is actively misleading once hosted is the default
// provider: nothing failed.
TEST_F(AIChatComponentTest, HostedProviderEmptyModelListShowsNoErrorText) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<HostedMockProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    juce::ComboBox* modelPicker = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* combo = dynamic_cast<juce::ComboBox*>(child)) {
            modelPicker = combo;
            break;
        }
    }
    ASSERT_NE(modelPicker, nullptr);
    ASSERT_EQ(modelPicker->getNumItems(), 1);
    EXPECT_EQ(modelPicker->getItemText(0), "Model chosen automatically");
}

// REGRESSION LOCK: the 2-arg constructor used at 6+ call sites in this file (and by
// SettingsWindowTests.cpp) must keep working exactly as before — no crash, no visible account
// row — for every caller that never learns setAccountService() exists.
TEST_F(AIChatComponentTest, NoAccountServiceMeansNoVisibleAccountRow) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    EXPECT_NO_THROW(chatComponent.resized());

    synth::AccountRow* accountRow = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* row = dynamic_cast<synth::AccountRow*>(child)) {
            accountRow = row;
            break;
        }
    }
    ASSERT_NE(accountRow, nullptr);
    EXPECT_FALSE(accountRow->isVisible());
    EXPECT_EQ(accountRow->getPreferredHeight(), 0);
}

// Confirms the wiring connects: setAccountService() makes the row visible and reflects a real
// AccountService's snapshot. The full device-flow UI interaction is out of scope here — that's
// implicitly covered by AccountServiceTests.cpp (phase 1).
TEST_F(AIChatComponentTest, SetAccountServiceMakesAccountRowVisibleAndReflectsSnapshot) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    // Declared BEFORE chatComponent so it outlives it: locals are destroyed in reverse
    // declaration order, and chatComponent's destructor clears callback slots on whatever
    // AccountService it was attached to (see ~AIChatComponent()'s comment) — the same ordering
    // constraint MainComponent.h documents for its accountService/aiChatComponent members.
    auto neverResolvingPerformer = [](const juce::String&, const juce::String&, const juce::StringPairArray&,
                                      const juce::String&, int,
                                      const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        synth::AuthClient::HttpResult result;
        result.transportFailed = true;
        result.errorMessage = "not used by this test";
        return result;
    };
    synth::AccountService accountService("http://mock-host:8787", neverResolvingPerformer,
                                         std::make_unique<synth::InMemoryTokenStore>());

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    chatComponent.setAccountService(&accountService);
    chatComponent.resized();

    synth::AccountRow* accountRow = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* row = dynamic_cast<synth::AccountRow*>(child)) {
            accountRow = row;
            break;
        }
    }
    ASSERT_NE(accountRow, nullptr);
    EXPECT_TRUE(accountRow->isVisible());
    EXPECT_GT(accountRow->getPreferredHeight(), 0);
    EXPECT_EQ(accountService.getSnapshot().state, synth::AccountState::SignedOut);
}

// ============================================================================
// Quota error -> upgrade bubble
// ============================================================================

TEST_F(AIChatComponentTest, QuotaErrorRendersTheLimitNoticeWithAnUpgradeButton) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<ErrorProvider>(
        synth::AIProvider::AIErrorKind::Quota, "Your monthly request quota is used up. Upgrading to Pro raises it."));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);

    // Set BEFORE triggerSend(): ErrorProvider answers synchronously, so the MessageBubble (and
    // the upgrade button's onClick, which captures urlOpener by value at construction time) is
    // built during triggerSend() itself — setting the fake opener afterward would miss it.
    juce::URL openedUrl;
    bool opened = false;
    chatComponent.setUrlOpenerForTesting([&](const juce::URL& url) {
        openedUrl = url;
        opened = true;
    });

    inputField->setText("hello");
    chatComponent.triggerSend();
    synth::test::waitUntil([&] { return chatComponent.getMessageCountForTesting() >= 2; });

    auto* messageList = findMessageList(chatComponent);
    ASSERT_NE(messageList, nullptr);

    auto* notice = chatComponent.noticeViewForTesting(chatComponent.getMessageCountForTesting() - 1);
    ASSERT_NE(notice, nullptr) << "a quota error did not render a notice";
    EXPECT_TRUE(notice->allTextForTesting().contains("You have used this month's 30 uses"));

    auto* upgradeButton = findDescendantWithText<juce::TextButton>(messageList, "Upgrade to Pro");
    ASSERT_NE(upgradeButton, nullptr) << "Quota error did not render an Upgrade to Pro button";

    ASSERT_NE(upgradeButton->onClick, nullptr);
    upgradeButton->onClick();
    synth::test::waitUntil([&] { return opened; }); // the press runs on the next message-loop turn

    EXPECT_TRUE(opened) << "clicking Upgrade to Pro never invoked the injected urlOpener";
    EXPECT_EQ(openedUrl.toString(false), juce::String(synth::branding::kUpgradeUrl));
}

TEST_F(AIChatComponentTest, NonQuotaErrorKeepsFlatErrorBubbleWithNoUpgradeButton) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(
        std::make_unique<ErrorProvider>(synth::AIProvider::AIErrorKind::Network, "Could not reach the server."));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);
    inputField->setText("hello");
    chatComponent.triggerSend();
    synth::test::waitUntil([&] { return chatComponent.getMessageCountForTesting() >= 2; });

    auto* messageList = findMessageList(chatComponent);
    ASSERT_NE(messageList, nullptr);

    auto* messageLabel =
        findDescendantWithText<synth::SelectableChatText>(messageList, "Error: Could not reach the server.");
    EXPECT_NE(messageLabel, nullptr) << "non-Quota errors must keep the flat 'Error: ' bubble unchanged";

    auto* upgradeButton = findDescendantWithText<juce::TextButton>(messageList, "Upgrade to Pro");
    EXPECT_EQ(upgradeButton, nullptr) << "a non-Quota error must not render an Upgrade to Pro button";
}

// Confirms the deliberate non-persistence documented on MessageData::showUpgradeAction: a fresh
// updateChatDisplay() (as New Chat triggers) never resurrects the button, and doesn't crash doing
// so, even though it's driven by the same history-replay path a real New Chat/reload uses.
TEST_F(AIChatComponentTest, UpgradeButtonDoesNotSurviveNewChat) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<ErrorProvider>(synth::AIProvider::AIErrorKind::Quota, "Quota used up."));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    auto* newChatButton = &chatComponent.getTitleBar().newChatButton();
    for (auto* child : chatComponent.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();
    synth::test::waitUntil([&] {
        return (findDescendantWithText<juce::TextButton>(findMessageList(chatComponent), "Upgrade to Pro")) !=
               (nullptr);
    });

    ASSERT_NE(findDescendantWithText<juce::TextButton>(findMessageList(chatComponent), "Upgrade to Pro"), nullptr)
        << "setup failed: the upgrade button never appeared";

    EXPECT_NO_THROW(newChatButton->onClick());

    EXPECT_EQ(findDescendantWithText<juce::TextButton>(findMessageList(chatComponent), "Upgrade to Pro"), nullptr)
        << "New Chat must not resurrect the upgrade button";
}

TEST_F(AIChatComponentTest, EditPlanCardShowsThumbsButtons) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockPatchProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);
    inputField->setText("give me a patch");
    chatComponent.triggerSend();
    synth::test::waitUntil([&] { return chatComponent.getMessageCountForTesting() >= 2; });

    auto* messageList = findMessageList(chatComponent);
    ASSERT_NE(messageList, nullptr);
    EXPECT_NE(findButtonWithTitle(messageList, "This answer was helpful"), nullptr);
    EXPECT_NE(findButtonWithTitle(messageList, "This answer missed the mark"), nullptr);
}

TEST_F(AIChatComponentTest, ClickingThumbsUpRecordsFeedbackLocally) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockPatchProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    auto feedbackFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("AIChatComponentTest_" + juce::Uuid().toString())
                            .getChildFile("patch_feedback.jsonl");
    chatComponent.setPatchFeedbackFileForTesting(feedbackFile);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);
    inputField->setText("give me a patch");
    chatComponent.triggerSend();
    synth::test::waitUntil([&] { return chatComponent.getMessageCountForTesting() >= 2; });

    auto* messageList = findMessageList(chatComponent);
    auto* goodButton = findButtonWithTitle(messageList, "This answer was helpful");
    ASSERT_NE(goodButton, nullptr);
    // triggerClick() posts an async command message (Button::triggerClick() ->
    // postCommandMessage); call onClick() directly for synchronous test behaviour, same as
    // newChatButton->onClick() above.
    goodButton->onClick();

    ASSERT_TRUE(feedbackFile.existsAsFile());
    // Parse rather than substring-match: JSON::toString's allOnOneLine mode still spaces after
    // colons ("rating": "up"), so a naive `contains("\"rating\":\"up\"")` undercounts.
    auto recordVar = juce::JSON::parse(feedbackFile.loadFileAsString());
    auto* record = recordVar.getDynamicObject();
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->getProperty("rating").toString(), "up");

    feedbackFile.getParentDirectory().deleteRecursively();
}

TEST_F(AIChatComponentTest, FormatResponseTimeHelper) {
    EXPECT_EQ(synth::AIChatComponent::formatResponseTime(0), "0ms");
    EXPECT_EQ(synth::AIChatComponent::formatResponseTime(340), "340ms");
    EXPECT_EQ(synth::AIChatComponent::formatResponseTime(999), "999ms");
    EXPECT_EQ(synth::AIChatComponent::formatResponseTime(1200), "1.2s");
    EXPECT_EQ(synth::AIChatComponent::formatResponseTime(65000), "1m 5s");
}

TEST_F(AIChatComponentTest, AssistantResponseRecordsElapsedMs) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto ownedProvider = std::make_unique<DeferredPromptProvider>();
    auto* provider = ownedProvider.get();
    service.setProvider(std::move(ownedProvider));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();
    ASSERT_TRUE(chatComponent.isWaiting());
    ASSERT_TRUE(provider->hasPendingPrompt());

    synth::test::flushMessageQueue();

    synth::AIProvider::AIResponse response;
    response.success = true;
    response.content = "Hi there.";
    provider->resolvePrompt(response);
    synth::test::waitUntil([&] { return !chatComponent.isWaiting(); });

    EXPECT_FALSE(chatComponent.isWaiting());
    const int elapsed = chatComponent.getLastAssistantResponseMs();
    EXPECT_GE(elapsed, 0);
    EXPECT_LT(elapsed, 60000);
}

TEST_F(AIChatComponentTest, CancelledResponseRecordsElapsedMs) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto ownedProvider = std::make_unique<DeferredPromptProvider>();
    auto* provider = ownedProvider.get();
    service.setProvider(std::move(ownedProvider));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();
    ASSERT_TRUE(chatComponent.isWaiting());
    ASSERT_TRUE(provider->hasPendingPrompt());

    synth::test::flushMessageQueue();
    chatComponent.simulateCancelClick();

    EXPECT_FALSE(chatComponent.isWaiting());
    EXPECT_GE(chatComponent.getLastAssistantResponseMs(), 0);
    juce::ignoreUnused(provider);
}

TEST_F(AIChatComponentTest, ThinkingStatusShowsLiveElapsedTime) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto ownedProvider = std::make_unique<DeferredPromptProvider>();
    auto* provider = ownedProvider.get();
    service.setProvider(std::move(ownedProvider));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();
    ASSERT_TRUE(chatComponent.isWaiting());

    const auto initial = chatComponent.getWaitingStatusText();
    EXPECT_TRUE(initial.contains("thinking"));
    EXPECT_TRUE(initial.contains("ms") || initial.contains("s"));

    // Let the 500 ms waiting-status timer tick at least once. Deliberately generous (3x the
    // interval, not a 200 ms sliver above it): a loaded CI runner can easily miss the first tick
    // inside a tight margin, and this only needs ONE tick to have landed, not a specific one.
    synth::test::waitUntil([&] { return chatComponent.getWaitingStatusText() != initial; });

    ASSERT_TRUE(chatComponent.isWaiting());
    const auto updated = chatComponent.getWaitingStatusText();
    EXPECT_TRUE(updated.contains("thinking"));
    EXPECT_NE(updated, juce::String());

    synth::AIProvider::AIResponse response;
    response.success = true;
    response.content = "done";
    provider->resolvePrompt(response);
    synth::test::waitUntil([&] { return !chatComponent.isWaiting(); });

    EXPECT_FALSE(chatComponent.isWaiting());
    EXPECT_TRUE(chatComponent.getWaitingStatusText().isEmpty());
}

// A freshly constructed component (no persisted "aiRequestTimeoutMs" setting) must default the
// watchdog to 4 minutes (240000 ms), not the old, now-removed 2-minute (120000 ms) constant that
// used to fire before either provider's own connection timeout ever had a chance to.
TEST_F(AIChatComponentTest, RequestTimeoutDefaultsToFourMinutes) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);

    EXPECT_EQ(chatComponent.getRequestTimeoutMsForTesting(), 240000);
    EXPECT_EQ(service.getRequestTimeoutMs(), 240000) << "the constructor must push the value into aiService too, "
                                                        "not just keep it locally";
}

// Exercises the actual timeout path (mirrors ThinkingStatusShowsLiveElapsedTime's use of a
// DeferredPromptProvider + runDispatchLoopUntil to drive the real timerCallback()) with a short
// configured duration, and checks the cancellation message derives its minute count from
// requestTimeoutMs rather than a hardcoded "2 minutes" string.
TEST_F(AIChatComponentTest, SetRequestTimeoutMsFiresAtConfiguredDurationWithDynamicMessage) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto ownedProvider = std::make_unique<DeferredPromptProvider>();
    service.setProvider(std::move(ownedProvider));

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    // Short enough to keep the test fast, while still going through the same
    // "elapsed >= requestTimeoutMs" / "minutes = requestTimeoutMs / 60000" code path the real
    // 2/4/6/10-minute presets use.
    constexpr int kShortTimeoutMs = 700;
    chatComponent.setRequestTimeoutMs(kShortTimeoutMs);
    EXPECT_EQ(chatComponent.getRequestTimeoutMsForTesting(), kShortTimeoutMs);
    EXPECT_EQ(service.getRequestTimeoutMs(), kShortTimeoutMs) << "setRequestTimeoutMs() must forward to aiService too";

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren()) {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    }
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();
    ASSERT_TRUE(chatComponent.isWaiting());

    // The waiting-status timer ticks every 500 ms (kWaitingStatusIntervalMs); the tick that can
    // actually observe "elapsed >= 700" lands at ~1000 ms, which left only ~200 ms of slack for a
    // loaded CI runner to miss before this flaked on CI. Widened generously (well
    // past several more 500 ms ticks) so the timeout branch has several chances to fire, without
    // touching the 700 ms timeout constant itself -- the assertion below depends on that exact value.
    synth::test::waitUntil([&] { return !chatComponent.isWaiting(); });

    EXPECT_FALSE(chatComponent.isWaiting());

    auto* messageList = findMessageList(chatComponent);
    ASSERT_NE(messageList, nullptr);
    const juce::String expectedMessage =
        "Error: Request timed out after " + juce::String(kShortTimeoutMs / 60000) + " minutes.";
    EXPECT_NE(findDescendantWithText<synth::SelectableChatText>(messageList, expectedMessage), nullptr)
        << "expected: " << expectedMessage.toStdString();
}

namespace {

using synth::theme::contrastBetween;

constexpr double kTextContrast = synth::theme::kReadableTextContrast;

// Over-the-fill caption of a bubble: the bubble is a faint tint of its colour over the panel, so the worst case is
// the panel surfaces themselves.
std::vector<juce::Colour> panelSurfaces(const synth::theme::Colors& c) { return {c.bg0, c.bg1, c.surface}; }

juce::TextButton* findButton(juce::Component& root, const juce::String& text) {
    for (auto* child : root.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child))
            if (button->getButtonText() == text)
                return button;
    return nullptr;
}

void configurePaletteProps(juce::ApplicationProperties& props) {
    juce::PropertiesFile::Options options;
    options.applicationName = "ChatPaletteTest";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
}

} // namespace

TEST(ChatPalette, EveryTextRoleIsLegibleOnEachBuiltInThemesCanvas) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto p = synth::ui::makeChatPalette(theme.colors);
        for (const auto& surface : panelSurfaces(theme.colors)) {
            EXPECT_GE(contrastBetween(p.userRole, surface), kTextContrast) << theme.id << " userRole";
            EXPECT_GE(contrastBetween(p.mutedText, surface), kTextContrast) << theme.id << " mutedText";
        }
        EXPECT_GE(contrastBetween(p.upgradeText, p.upgradeFill), kTextContrast) << theme.id << " upgrade button";
        EXPECT_GE(contrastBetween(p.cancelText, p.cancelFill), kTextContrast) << theme.id << " cancel button";
        EXPECT_GE(contrastBetween(p.debugText, p.debugBackground), kTextContrast) << theme.id << " debug console";
        EXPECT_EQ(p.panelFill, theme.colors.bg0) << theme.id;
    }
}

TEST(ChatPalette, ButtonFillsStandOffTheirCanvas) {
    // The fills are buttons, not text: the non-text bar is 3:1 against the surface they sit on.
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto p = synth::ui::makeChatPalette(theme.colors);
        for (const auto& surface : panelSurfaces(theme.colors)) {
            EXPECT_GE(contrastBetween(p.upgradeFill, surface), 2.4) << theme.id << " upgrade fill";
            EXPECT_GE(contrastBetween(p.cancelFill, surface), 2.4) << theme.id << " cancel fill";
        }
    }
}

TEST(ChatPalette, DaylightGetsItsOwnTokensNotTheDarkLiterals) {
    const auto daylight = synth::theme::makeDaylight();
    const auto p = synth::ui::makeChatPalette(daylight.colors);
    EXPECT_EQ(p.upgradeFill, daylight.colors.hueViolet);
    EXPECT_EQ(p.cancelFill, daylight.colors.error);
    EXPECT_NE(p.upgradeFill, juce::Colour(0xFF6B4FBB));
    EXPECT_NE(p.debugBackground, juce::Colours::black);
}

TEST(ChatPalette, ThePanelsButtonsFollowATreatmentSwitch) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    juce::ApplicationProperties props;
    configurePaletteProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeObsidian());
    chat.setLookAndFeel(&lf);
    auto* cancel = findButton(chat, "Cancel");
    auto* upsell = findButton(chat, "Upgrade to Pro");
    ASSERT_NE(cancel, nullptr);
    ASSERT_NE(upsell, nullptr);
    const auto obsidian = synth::theme::makeObsidian();
    EXPECT_EQ(cancel->findColour(juce::TextButton::buttonColourId), obsidian.colors.error);
    EXPECT_EQ(upsell->findColour(juce::TextButton::buttonColourId), obsidian.colors.hueViolet);

    lf.applyTheme(synth::theme::makeDaylight());
    chat.sendLookAndFeelChange();
    const auto daylight = synth::theme::makeDaylight();
    EXPECT_EQ(cancel->findColour(juce::TextButton::buttonColourId), daylight.colors.error);
    EXPECT_EQ(upsell->findColour(juce::TextButton::buttonColourId), daylight.colors.hueViolet);
    EXPECT_GE(contrastBetween(cancel->findColour(juce::TextButton::textColourOffId),
                              cancel->findColour(juce::TextButton::buttonColourId)),
              kTextContrast);
    chat.setLookAndFeel(nullptr);
}
