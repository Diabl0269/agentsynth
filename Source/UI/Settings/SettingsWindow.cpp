#include "SettingsWindow.h"
#include "AI/AIProviderRegistry.h"
#include "AI/LocalHistoryStore.h"
#include "AI/ServerUrlPolicy.h"
#include "AccountSettingsTab.h"
#include "AppearanceSettingsTab.h"
#include "AudioSettingsTab/AudioSettingsTab.h"
#include "Branding.h"
#include "FeedbackSettingsTab.h"
#include "ShortcutManager/ShortcutManager.h"
#include "ShortcutsSettingsTab.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PointerState.h"
#include "UI/Settings/PreferencesSettingsTab/PreferencesSettingsTab.h"
#include "UI/Settings/SoundPacks/SoundPacksSettingsTab.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

//==============================================================================
// AISettingsTab - AI configuration interface
//==============================================================================
class AISettingsTab : public juce::Component {
public:
    AISettingsTab(juce::ApplicationProperties& props, synth::AIIntegrationService& aiServ,
                  synth::AIChatComponent& aiChatComp, synth::AccountService* accountServiceIn)
        : appProperties(props)
        , aiService(aiServ)
        , aiChatComponent(aiChatComp)
        , accountService(accountServiceIn)
        , providerRegistry(synth::AIProviderRegistry::createDefault()) {
        addAndMakeVisible(providerLabel);
        providerLabel.setText("AI Provider:", juce::dontSendNotification);

        addAndMakeVisible(providerCombo);
        providerCombo.setTitle("AI provider");
        // Hosted mode sends the prompt and current patch off this machine to Agent Synth's
        // servers; local (Ollama) mode never leaves it. See also the same disclosure next to the
        // model picker in AIChatComponent, which most users see far more often than this dialog.
        providerCombo.setTooltip(juce::String("Local (Ollama) processing stays on this machine. Hosted mode "
                                              "sends your prompt and current patch to Agent Synth's servers "
                                              "for processing: see ") +
                                 juce::String(synth::branding::kWebsiteUrl) + "/privacy.");

        // Built once and reused by selectedDescriptor() below: populating the combo from a
        // filtered view but then indexing selectedDescriptor() into the UNFILTERED
        // providerRegistry.listAll() would desync the moment a hidden provider sits between two
        // visible ones (combo index N would no longer be listAll()[N]). visibleProviders is the
        // single source of truth for both.
        for (const auto& descriptor : providerRegistry.listAll())
            if (!descriptor.hidden)
                visibleProviders.push_back(&descriptor);

        juce::String savedProviderId = appProperties.getUserSettings()->getValue("aiProvider", "remote");
        int selectedItemId = 1;
        for (size_t i = 0; i < visibleProviders.size(); ++i) {
            int itemId = (int)i + 1;
            providerCombo.addItem(visibleProviders[i]->displayName, itemId);
            if (visibleProviders[i]->id == savedProviderId)
                selectedItemId = itemId;
        }
        providerCombo.setSelectedId(selectedItemId, juce::dontSendNotification);
        providerCombo.onChange = [this] {
            // Each provider persists its own host under its own key (see hostSettingsKeyFor()) —
            // swap the field to the NEWLY selected provider's own saved value BEFORE
            // updateSettings() persists anything, or the previous provider's host text gets
            // written under the new provider's key.
            const auto* descriptor = selectedDescriptor();
            customServerRevealed = remoteHostIsCustom();
            hostEditor.setText(
                appProperties.getUserSettings()->getValue(hostSettingsKeyFor(descriptor), defaultHostFor(descriptor)),
                juce::dontSendNotification);
            updateSettings();
        };

        addAndMakeVisible(hostLabel);
        addAndMakeVisible(hostEditor);
        // With the hosted server the address stays out of sight: the row reads "Official" instead (an empty saved
        // address means the default, so a later change of the default reaches everyone).
        addChildComponent(officialLabel);
        officialLabel.setText("Official", juce::dontSendNotification);
        officialLabel.setComponentID("aiHostOfficial");
        officialLabel.setTitle("Server address: Official");
        officialLabel.setTooltip("The official Agent Synth server. Choose Custom server address... to use another.");
        officialLabel.setInterceptsMouseClicks(false, true);
        hostEditor.setTitle("AI provider host");
        hostEditor.setTooltip("Address of the AI provider's server. Press Return to apply.");
        synth::ui::removeHiddenTabStops(hostEditor);
        synth::ui::bubbleEscapeToParents(hostEditor);
        {
            const auto* initialDescriptor = selectedDescriptor();
            hostEditor.setText(appProperties.getUserSettings()->getValue(hostSettingsKeyFor(initialDescriptor),
                                                                         defaultHostFor(initialDescriptor)));
        }
        // Return applies the address and, when it is refused, keeps the cursor in the field; leaving the field
        // applies it the same way but never pulls focus back.
        hostEditor.onReturnKey = [this] { updateSettings(/*keepFocusOnRefusal=*/true); };
        hostEditor.onFocusLost = [this] { updateSettings(); };

        // One line under the host field for a refused or doubtful address (same status-line pattern as the sound
        // pack rows): error-coloured text, never a popup, and read out when it appears.
        addChildComponent(hostMessage);
        hostMessage.setComponentID("aiHostMessage");
        hostMessage.setMinimumHorizontalScale(1.0f);
        hostMessage.setInterceptsMouseClicks(false, false);

        // The hosted server's address is baked into the app (synth::branding::kApiBaseUrl), so the
        // address box stays out of the way for "remote" unless the user asks for a custom server.
        addChildComponent(customServerButton);
        customServerButton.setButtonText("Custom server address...");
        customServerButton.setTitle("Use a custom server address");
        customServerButton.setTooltip("Point Remote at your own AgentSynth server instead of the hosted one.");
        customServerButton.onClick = [this] {
            customServerRevealed = true;
            updateHostFieldForSelectedProvider();
            hostEditor.grabKeyboardFocus();
        };
        addChildComponent(useHostedButton);
        useHostedButton.setButtonText("Use hosted server");
        useHostedButton.setTitle("Use the hosted AgentSynth server");
        useHostedButton.setTooltip("Switch back to the hosted AgentSynth server and forget any custom address.");
        useHostedButton.onClick = [this] { switchToHostedServer(); };

        customServerRevealed = remoteHostIsCustom();
        updateHostFieldForSelectedProvider();

        // Local chat-history retention. This is deliberately the only *local* retention
        // control — cloud retention stays the server's single global default
        // (see docs/ai/history.md#retention).
        // Added AFTER providerCombo/hostEditor above so existing tests that grab "the first
        // ComboBox"/"the first TextEditor" in this tab keep resolving to the provider controls.
        addAndMakeVisible(historyRetentionLabel);
        historyRetentionLabel.setText("Local History:", juce::dontSendNotification);

        addAndMakeVisible(historyRetentionCombo);
        historyRetentionCombo.setTitle("Local history retention");
        historyRetentionCombo.setTooltip("How long AI chat history stays on this device. Independent of "
                                         "cloud sync, which subscribers get automatically.");
        historyRetentionCombo.addItem("30 days", kRetention30Id);
        historyRetentionCombo.addItem("90 days", kRetention90Id);
        historyRetentionCombo.addItem("180 days", kRetention180Id);
        historyRetentionCombo.addItem("365 days", kRetention365Id);
        historyRetentionCombo.addItem("Keep forever", kRetentionForeverId);

        const int savedRetentionDays = appProperties.getUserSettings()->getIntValue(
            "historyRetentionDays", synth::LocalHistoryStore::kDefaultRetentionDays);
        historyRetentionCombo.setSelectedId(itemIdForRetentionDays(savedRetentionDays), juce::dontSendNotification);
        historyRetentionCombo.onChange = [this] {
            appProperties.getUserSettings()->setValue("historyRetentionDays",
                                                      retentionDaysForItemId(historyRetentionCombo.getSelectedId()));
            appProperties.saveIfNeeded();
        };

        // Request timeout: how long the UI watchdog waits before cancelling an in-flight request
        // and how long the active provider's own HTTP connection timeout is set to — the SAME
        // value for both, by construction, so the two mechanisms can't drift apart the way the
        // old hardcoded 120s (UI)/240s (provider) pair did. See
        // docs/ai/chat-component.md#request-timeout.
        addAndMakeVisible(requestTimeoutLabel);
        requestTimeoutLabel.setText("Request Timeout:", juce::dontSendNotification);

        addAndMakeVisible(requestTimeoutCombo);
        requestTimeoutCombo.setTitle("Request timeout");
        requestTimeoutCombo.setTooltip("How long to wait for an AI response before cancelling it. Local "
                                       "(Ollama) models on modest hardware can legitimately take several "
                                       "minutes.");
        requestTimeoutCombo.addItem("2 minutes", kRequestTimeout2MinId);
        requestTimeoutCombo.addItem("4 minutes (default)", kRequestTimeout4MinId);
        requestTimeoutCombo.addItem("6 minutes", kRequestTimeout6MinId);
        requestTimeoutCombo.addItem("10 minutes", kRequestTimeout10MinId);

        const int savedRequestTimeoutMs =
            appProperties.getUserSettings()->getIntValue("aiRequestTimeoutMs", kDefaultRequestTimeoutMs);
        requestTimeoutCombo.setSelectedId(itemIdForRequestTimeoutMs(savedRequestTimeoutMs), juce::dontSendNotification);
        requestTimeoutCombo.onChange = [this] {
            const int timeoutMs = requestTimeoutMsForItemId(requestTimeoutCombo.getSelectedId());
            appProperties.getUserSettings()->setValue("aiRequestTimeoutMs", timeoutMs);
            appProperties.saveIfNeeded();
            aiChatComponent.setRequestTimeoutMs(timeoutMs);
            aiService.setRequestTimeoutMs(timeoutMs);
        };

        // Opt-in prompt collection for product learning. Human review only — never used to
        // train/fine-tune models (see docs/ai/feedback.md#opt-in-prompt-collection, and the
        // "we do not use your prompts to
        // train AI models" promise in the privacy policy this deliberately doesn't touch).
        // Disabled + "sign in required" tooltip when signed out, same gating precedent as
        // AccountSignIn reading AccountService's published state.
        addAndMakeVisible(promptLearningToggle);
        promptLearningToggle.setButtonText(
            juce::String::fromUTF8("Help improve AgentSynth - share my hosted-mode prompts for product learning"));
        promptLearningToggle.onClick = [this] {
            if (accountService != nullptr)
                accountService->setPromptLearningOptIn(promptLearningToggle.getToggleState());
        };

        if (accountService != nullptr) {
            // Its own listener on AccountService's state signal, removed in the destructor; the
            // SafePointer covers a notification already queued when the dialog closes.
            juce::Component::SafePointer<AISettingsTab> safeThis(this);
            stateListenerId = accountService->addStateListener([safeThis] {
                if (auto* self = safeThis.getComponent())
                    self->refreshPromptLearningFromAccountService();
            });

            // Reflect the last-known snapshot immediately (synchronous, matches
            // AccountSignIn::setAccountService()'s contract), then kick a fresh fetch so the checkbox
            // shows the server's actual current value rather than a possibly-stale cached one.
            refreshPromptLearningFromAccountService();
            if (accountService->getSnapshot().state == synth::AccountState::SignedIn)
                accountService->refreshPromptLearningOptIn();
        } else {
            refreshPromptLearningFromAccountService();
        }
    }

    ~AISettingsTab() override {
        if (accountService != nullptr)
            accountService->removeStateListener(stateListenerId);
    }

    void paint(juce::Graphics& g) override { g.fillAll(findColour(juce::ResizableWindow::backgroundColourId)); }

    void lookAndFeelChanged() override { applyHostMessageColour(); }

    // The provider is already shown in the combo one row up, so the address label is one fixed phrase for every
    // provider: a label built from a provider name ("Remote (hosted) Host:") was wider than its column and elided.
    static constexpr const char* kHostLabelText = "Server address:";

    // One label column for the whole tab, never narrower than 100 px and wide enough for the address label in the
    // current font and theme, so no label is ever cut and the fields stay aligned.
    int labelColumnWidth() const {
        const auto textWidth =
            static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(hostLabel.getFont(), kHostLabelText)));
        return juce::jmax(100, textWidth + 14);
    }

    void resized() override {
        auto bounds = getLocalBounds().reduced(10);
        const int labelWidth = labelColumnWidth();

        auto providerRow = bounds.removeFromTop(25);
        providerLabel.setBounds(providerRow.removeFromLeft(labelWidth));
        providerCombo.setBounds(providerRow);

        bounds.removeFromTop(30);
        auto hostRow = bounds.removeFromTop(25);
        hostLabel.setBounds(hostRow.removeFromLeft(labelWidth));
        hostEditor.setBounds(hostRow);
        officialLabel.setBounds(hostRow);

        auto hostedRow = bounds.removeFromTop(28).withTrimmedTop(3);
        useHostedButton.setBounds(hostedRow.removeFromLeft(150));
        hostedRow.removeFromLeft(8);
        customServerButton.setBounds(hostedRow.removeFromLeft(190));

        // The gap above the history row carries the host field's message, so no row below moves.
        hostMessage.setBounds(bounds.removeFromTop(30).withTrimmedTop(4));
        auto historyRow = bounds.removeFromTop(25);
        historyRetentionLabel.setBounds(historyRow.removeFromLeft(labelWidth));
        historyRetentionCombo.setBounds(historyRow.removeFromLeft(150));

        bounds.removeFromTop(30);
        auto requestTimeoutRow = bounds.removeFromTop(25);
        requestTimeoutLabel.setBounds(requestTimeoutRow.removeFromLeft(labelWidth));
        requestTimeoutCombo.setBounds(requestTimeoutRow.removeFromLeft(150));

        bounds.removeFromTop(30);
        promptLearningToggle.setBounds(bounds.removeFromTop(40));
    }

    void updateSettings(bool keepFocusOnRefusal = false) {
        const auto* descriptor = selectedDescriptor();
        juce::String providerId = descriptor != nullptr ? descriptor->id : juce::String("ollama");
        juce::String hostKey = hostSettingsKeyFor(descriptor);
        juce::String newHost = hostEditor.getText().trim();

        if (!validateHost(providerId == "remote", newHost, keepFocusOnRefusal))
            return; // refused: the saved address and the live provider stay as they were

        // Typing the official address is the same as choosing Official: store empty (the default), so it follows
        // the app's default from then on.
        if (providerId == "remote" && newHost.isNotEmpty() && isOfficialAddress(newHost)) {
            newHost = {};
            hostEditor.setText({}, juce::dontSendNotification);
            customServerRevealed = false;
        }

        // The live provider was built from the saved values, and replacing it cancels the answer it is waiting for:
        // keep it when nothing changed (leaving the field lands here too).
        auto* settings = appProperties.getUserSettings();
        const bool unchanged = aiService.hasProvider() &&
                               aiService.isCurrentProviderHosted() == (providerId == "remote") &&
                               settings->getValue("aiProvider") == providerId &&
                               settings->getValue(hostKey, defaultHostFor(descriptor)) == newHost;

        settings->setValue("aiProvider", providerId);
        settings->setValue(hostKey, newHost);
        appProperties.saveIfNeeded();

        updateHostFieldForSelectedProvider();

        if (!unchanged)
            aiService.setProvider(providerRegistry.create(providerId, {newHost, {}}));
        aiChatComponent.refreshModels();
    }

private:
    // An empty remote address means the hosted server. A custom one must be https (http only for localhost): it is
    // refused otherwise. An Ollama address is only warned about when it is not on this machine, since a LAN Ollama
    // is legitimate; the warning does not stop it from being saved.
    bool validateHost(bool isRemote, const juce::String& host, bool keepFocus) {
        using namespace synth::serverurl;
        if (host.isEmpty()) {
            setHostMessage({}, false);
            return true;
        }
        if (isRemote) {
            if (isAcceptableServerUrl(host)) {
                setHostMessage({}, false);
                return true;
            }
            setHostMessage("Use an https:// address (http:// only for localhost). Not saved.", true);
            if (keepFocus)
                hostEditor.grabKeyboardFocus();
            return false;
        }
        const auto hostName = hostOf(host);
        const bool offMachine = hostName.isNotEmpty() && !isLoopbackHost(hostName);
        setHostMessage(offMachine ? "This address is not on this machine: your prompts will leave it." : juce::String(),
                       false);
        return true;
    }

    void setHostMessage(const juce::String& text, bool isError) {
        hostMessageIsError = isError;
        hostMessage.setText(text, juce::dontSendNotification);
        hostMessage.setVisible(text.isNotEmpty());
        hostMessage.setTitle(text);
        hostEditor.setDescription(text);
        applyHostMessageColour();
        if (text.isNotEmpty())
            juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::high);
    }

    void applyHostMessageColour() {
        const auto& theme = synth::theme::themeOf(*this);
        hostMessage.setColour(juce::Label::textColourId,
                              hostMessageIsError ? theme.colors.error : theme.colors.warning);
    }

    // Reflects AccountService's current published snapshot onto promptLearningToggle: enabled +
    // checked-per-server when signed in, disabled + unchecked + "sign in required" tooltip
    // otherwise (a signed-out snapshot's promptLearningOptIn is always false anyway — see
    // AccountSnapshot's doc comment — but the explicit unchecked-when-disabled below doesn't rely
    // on that, since accountService itself may be null in tests).
    void refreshPromptLearningFromAccountService() {
        const bool signedIn =
            accountService != nullptr && accountService->getSnapshot().state == synth::AccountState::SignedIn;
        promptLearningToggle.setEnabled(signedIn);
        promptLearningToggle.setTooltip(signedIn
                                            ? juce::String("Share your hosted-mode prompts with us for product "
                                                           "learning. Human review only; never used to train models.")
                                            : juce::String("Sign in required"));
        promptLearningToggle.setToggleState(signedIn && accountService->getSnapshot().promptLearningOptIn,
                                            juce::dontSendNotification);
    }

    // ComboBox item ids for the retention control. Deliberately NOT the raw day counts (a
    // ComboBox item id of 0 is reserved by JUCE for "no selection"), so kRetentionForeverId maps
    // to LocalHistoryStore::kRetainForever (-1) via retentionDaysForItemId() below rather than
    // being stored directly.
    static constexpr int kRetention30Id = 1;
    static constexpr int kRetention90Id = 2;
    static constexpr int kRetention180Id = 3;
    static constexpr int kRetention365Id = 4;
    static constexpr int kRetentionForeverId = 5;

    static int retentionDaysForItemId(int itemId) {
        switch (itemId) {
        case kRetention30Id:
            return 30;
        case kRetention90Id:
            return 90;
        case kRetention365Id:
            return 365;
        case kRetentionForeverId:
            return synth::LocalHistoryStore::kRetainForever;
        case kRetention180Id:
        default:
            return 180;
        }
    }

    static int itemIdForRetentionDays(int days) {
        switch (days) {
        case 30:
            return kRetention30Id;
        case 90:
            return kRetention90Id;
        case 365:
            return kRetention365Id;
        case synth::LocalHistoryStore::kRetainForever:
            return kRetentionForeverId;
        case 180:
        default:
            return kRetention180Id; // out-of-range persisted value falls back to the 180-day default
        }
    }

    // ComboBox item ids for the request-timeout control. Same "not the raw value" rationale as
    // the retention ids above (item id 0 is reserved by JUCE for "no selection").
    static constexpr int kRequestTimeout2MinId = 1;
    static constexpr int kRequestTimeout4MinId = 2;
    static constexpr int kRequestTimeout6MinId = 3;
    static constexpr int kRequestTimeout10MinId = 4;
    // Mirrors AIChatComponent::kDefaultRequestTimeoutMs / AIIntegrationService's own default.
    static constexpr int kDefaultRequestTimeoutMs = 240000;

    static int requestTimeoutMsForItemId(int itemId) {
        switch (itemId) {
        case kRequestTimeout2MinId:
            return 120000;
        case kRequestTimeout6MinId:
            return 360000;
        case kRequestTimeout10MinId:
            return 600000;
        case kRequestTimeout4MinId:
        default:
            return kDefaultRequestTimeoutMs;
        }
    }

    static int itemIdForRequestTimeoutMs(int timeoutMs) {
        switch (timeoutMs) {
        case 120000:
            return kRequestTimeout2MinId;
        case 360000:
            return kRequestTimeout6MinId;
        case 600000:
            return kRequestTimeout10MinId;
        case kDefaultRequestTimeoutMs:
        default:
            return kRequestTimeout4MinId; // out-of-range persisted value falls back to the 4-minute default
        }
    }

    const synth::ProviderDescriptor* selectedDescriptor() const {
        int selectedIndex = providerCombo.getSelectedItemIndex();
        if (selectedIndex >= 0 && (size_t)selectedIndex < visibleProviders.size())
            return visibleProviders[(size_t)selectedIndex];
        return nullptr;
    }

    // Each provider persists its own host under its own settings key — sharing one key
    // would mean switching providers silently pointed the new one at whatever host
    // string the previous provider had left behind (e.g. RemoteProvider constructed against
    // Ollama's port). Mirrors MainComponent::initialiseCommon()'s equivalent lookup.
    static juce::String hostSettingsKeyFor(const synth::ProviderDescriptor* descriptor) {
        return (descriptor != nullptr && descriptor->id == "remote") ? "remoteHost" : "ollamaHost";
    }

    // Empty for "remote" so an unset value falls through to AIProviderRegistry::createDefault()'s
    // synth::branding::kApiBaseUrl fallback, rather than duplicating that URL here.
    static juce::String defaultHostFor(const synth::ProviderDescriptor* descriptor) {
        return (descriptor != nullptr && descriptor->id == "remote") ? juce::String()
                                                                     : juce::String("http://localhost:11434");
    }

    static bool isOfficialAddress(const juce::String& address) {
        const auto strip = [](juce::String a) { return a.trim().trimCharactersAtEnd("/").toLowerCase(); };
        return strip(address) == strip(synth::branding::kApiBaseUrl);
    }

    bool remoteHostIsCustom() const {
        return appProperties.getUserSettings()->getValue("remoteHost").trim().isNotEmpty();
    }

    // Back to the baked-in hosted server: provider "remote", no custom address.
    void switchToHostedServer() {
        for (size_t i = 0; i < visibleProviders.size(); ++i)
            if (visibleProviders[i]->id == "remote")
                providerCombo.setSelectedId((int)i + 1, juce::dontSendNotification);
        customServerRevealed = false;
        hostEditor.setText({}, juce::dontSendNotification);
        updateSettings();
    }

    void updateHostFieldForSelectedProvider() {
        const auto* descriptor = selectedDescriptor();
        const bool isRemote = descriptor != nullptr && descriptor->id == "remote";
        bool showHost = descriptor == nullptr || (descriptor->needsHost && (!isRemote || customServerRevealed));
        // The host row's controls fade in and out where they stand (the rows around them never move); what is
        // there when the tab is built does not fade.
        const auto fadeTo = [this](synth::ui::FadeVisibility& fade, bool shown) {
            if (hostRowSettled)
                fade.setShown(shown);
            else
                fade.snapTo(shown);
        };
        fadeTo(hostFade, showHost);
        fadeTo(officialFade, isRemote && !customServerRevealed);
        fadeTo(customServerFade, isRemote && !customServerRevealed);
        // Shown as soon as the address box is open, not only once an address is saved: a choice that cannot be
        // undone in place is a trap.
        fadeTo(useHostedFade, !isRemote || remoteHostIsCustom() || customServerRevealed);
        hostRowSettled = true;
        hostLabel.setText(kHostLabelText, juce::dontSendNotification);
    }

    juce::ApplicationProperties& appProperties;
    synth::AIIntegrationService& aiService;
    synth::AIChatComponent& aiChatComponent;
    // Nullable: nullptr in every context that doesn't wire an account (e.g. most existing tests),
    // in which case promptLearningToggle just stays permanently disabled — see
    // refreshPromptLearningFromAccountService().
    synth::AccountService* accountService = nullptr;
    // Registered on accountService's state signal in the constructor, removed in the destructor.
    synth::AccountService::ListenerId stateListenerId = 0;
    synth::AIProviderRegistry providerRegistry;
    // Non-owning pointers into providerRegistry's storage — valid for the AISettingsTab's
    // lifetime because providerRegistry is a fellow member and outlives this vector. See the
    // constructor for why this must be the ONLY thing the combo population and
    // selectedDescriptor() index into.
    std::vector<const synth::ProviderDescriptor*> visibleProviders;

    juce::Label providerLabel;
    juce::ComboBox providerCombo;
    juce::Label hostLabel;
    juce::TextEditor hostEditor;
    juce::Label hostMessage;
    bool hostMessageIsError = false;
    juce::TextButton customServerButton;
    juce::TextButton useHostedButton;
    juce::Label officialLabel;
    synth::ui::FadeVisibility hostFade{&hostEditor};
    synth::ui::FadeVisibility officialFade{&officialLabel};
    synth::ui::FadeVisibility customServerFade{&customServerButton};
    synth::ui::FadeVisibility useHostedFade{&useHostedButton};
    bool hostRowSettled = false;
    bool customServerRevealed = false;
    juce::Label historyRetentionLabel;
    juce::ComboBox historyRetentionCombo;
    juce::Label requestTimeoutLabel;
    juce::ComboBox requestTimeoutCombo;
    juce::ToggleButton promptLearningToggle;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AISettingsTab)
};

//==============================================================================
// SettingsWindow - Consolidated tabbed settings interface
//==============================================================================
namespace {
// The remembered tab is saved by name: the Audio tab exists in the app and not in the plugin, so a
// saved index would open a different tab in the other build. The older index key is read only when no
// name was ever saved.
constexpr const char* kSettingsTabNameKey = "settingsTabName";
constexpr const char* kSettingsTabIndexKey = "settingsTab";
// The main window samples its hints on a 10 Hz timer too (MainComponent::timerCallback).
constexpr int kHintPollHz = 10;

int rememberedTabIndex(juce::PropertiesFile& settings, const juce::StringArray& tabNames) {
    const auto name = settings.getValue(kSettingsTabNameKey);
    if (name.isNotEmpty())
        return juce::jmax(0, tabNames.indexOf(name)); // a tab this build lacks opens the first one
    return settings.getIntValue(kSettingsTabIndexKey, 0);
}
} // namespace

SettingsWindow::SettingsWindow(juce::AudioDeviceManager& deviceManager, juce::ApplicationProperties& appProperties,
                               synth::AIIntegrationService& aiService, synth::AIChatComponent& aiChatComponent,
                               ShortcutManager& shortcutManager, synth::theme::ThemeManager& themeManager,
                               GraphEditor* graphEditor, synth::AccountService* accountService, bool showAudioTab,
                               juce::String initialTabName, std::vector<juce::String> midiRemoteDeviceNames,
                               synth::soundpacks::SoundPackInstaller* soundPacks,
                               synth::soundbrowser::SoundFolderBook* soundFolders, AudioSettingsSource* audioSource)
    : appProperties(appProperties)
    , shortcutManager(shortcutManager)
    , themeManager(themeManager) {
    if (showAudioTab) {
        tabs.addTab("Audio", juce::Colours::transparentBlack,
                    new AudioSettingsTab(deviceManager, midiRemoteDeviceNames, audioSource, &appProperties), true);
    }

    auto* aiSettingsTab = new AISettingsTab(appProperties, aiService, aiChatComponent, accountService);
    tabs.addTab("AI", juce::Colours::transparentBlack, aiSettingsTab, true);

    // Plan, usage, subscription and account deletion. Only meaningful with an account service, and left out
    // without one so a build with no accounts keeps its tab order.
    if (accountService != nullptr)
        tabs.addTab("Account", juce::Colours::transparentBlack, new AccountSettingsTab(accountService), true);

    auto* shortcutsSettingsTab = new ShortcutsSettingsTab(shortcutManager, &appProperties);
    tabs.addTab("Keyboard Shortcuts", juce::Colours::transparentBlack, shortcutsSettingsTab, true);

    auto* preferencesSettingsTab = new PreferencesSettingsTab(appProperties);
    preferencesSettingsTab->setGraphEditor(graphEditor);
    preferencesSettingsTab->setKnowledge(&aiChatComponent.getKnowledgeStore());
    preferencesTab = preferencesSettingsTab;
    tabs.addTab("Preferences", juce::Colours::transparentBlack, preferencesSettingsTab, true);

    auto* appearanceSettingsTab = new AppearanceSettingsTab(themeManager, appProperties);
    appearanceSettingsTab->setGraphEditor(graphEditor); // wire the tab to graph editor
    tabs.addTab("Appearance", juce::Colours::transparentBlack, appearanceSettingsTab, true);

    // General feedback entry point, not tied to any one AI-generated patch. Added last so
    // it doesn't shift the tab indices every other test in SettingsWindowTests.cpp hardcodes.
    auto* feedbackSettingsTab = new FeedbackSettingsTab(accountService);
    tabs.addTab("Feedback", juce::Colours::transparentBlack, feedbackSettingsTab, true);

    // Optional instrument downloads, each row opening to its credit. After Feedback for the same reason Feedback is
    // last.
    if (soundPacks != nullptr)
        tabs.addTab("Sound packs", juce::Colours::transparentBlack,
                    new SoundPacksSettingsTab(*soundPacks, soundFolders, &appProperties), true);

    addAndMakeVisible(tabs);
    // The strip is one Tab stop (SettingsTabs::getStripFocus), ahead of the open tab's controls; its
    // buttons are not stops of their own.
    for (int i = 0; i < tabs.getNumTabs(); ++i) {
        // A tab's content is not a Tab stop of its own: its controls are, and an unnamed stop between
        // the tab button and the first control is one key press nobody can explain.
        if (auto* content = tabs.getTabContentComponent(i)) {
            content->setWantsKeyboardFocus(false);
            // Up/Down walk the tab's controls, Left/Right tick a check box or fold a section.
            arrowKeys.push_back(std::make_unique<synth::ui::ArrowKeyNavigation>(*content));
            arrowKeys.back()->watchViewportsInScope();
            // A text field types Cmd+1 before the window's own keyPressed runs, so each one offers the
            // tab keys to the window first.
            tabSwitchKeys.attachToTextEditorsIn(*content);
            // The Inputs table makes name fields as the layout changes; each is offered the same keys.
            if (auto* audioTab = dynamic_cast<AudioSettingsTab*>(content))
                audioTab->setEditorHook([this](juce::TextEditor& editor) { tabSwitchKeys.attachTo(editor); });
        }
        if (auto* tabButton = tabs.getTabbedButtonBar().getTabButton(i)) {
            tabButton->setComponentID("settingsTab:" + tabs.getTabNames()[i]);
            tabButton->setTooltip(
                "Show the " + tabs.getTabNames()[i] + " settings" +
                (i < 9 ? " (" + platformCommandKeyName() + "+" + juce::String(i + 1) + ")" : juce::String()));
        }
    }

    // Restore last selected tab — unless the caller asked for a specific tab by name (e.g. the
    // toolbar's feedback button opening Settings pre-selected to "Feedback"), in which case that
    // wins over the persisted preference.
    int initialIndex = -1;
    if (initialTabName.isNotEmpty())
        for (int i = 0; i < tabs.getNumTabs(); ++i)
            if (tabs.getTabNames()[i] == initialTabName) {
                initialIndex = i;
                break;
            }
    if (initialIndex < 0)
        initialIndex = rememberedTabIndex(*appProperties.getUserSettings(), tabs.getTabNames());
    tabs.setCurrentTabIndex(initialIndex, false);

    attachShortcutHints();
    startTimerHz(kHintPollHz);

    themeManager.addChangeListener(this);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

// Holding Cmd names each tab's positional key on its button, the way the main window names its buttons'.
void SettingsWindow::attachShortcutHints() {
    shortcutHints = std::make_unique<synth::ui::ShortcutHintOverlay>(*this, shortcutManager);
    for (int i = 0; i < tabs.getNumTabs() && i < 9; ++i)
        if (auto* tabButton = tabs.getTabbedButtonBar().getTabButton(i))
            shortcutHints->addFixedKeyTarget(*tabButton,
                                             juce::KeyPress('1' + i, juce::ModifierKeys::commandModifier, '1' + i));
}

void SettingsWindow::modifierKeysChanged(const juce::ModifierKeys& modifiers) {
    if (shortcutHints != nullptr)
        shortcutHints->sample(modifiers);
}

// JUCE sends modifierKeysChanged only to the component under the mouse, so with the pointer outside
// this window a held Cmd would never reach the hints. Poll the live modifiers instead, as the main
// window's timer does, and only while this window holds keyboard focus (a Cmd held in another window
// is not for these tabs).
void SettingsWindow::timerCallback() {
    if (shortcutHints != nullptr)
        shortcutHints->sample(hasKeyboardFocus(true) ? synth::ui::currentModifiers() : juce::ModifierKeys());
}

void SettingsWindow::setUrlOpener(std::function<void(const juce::URL&)> opener) {
    if (preferencesTab != nullptr)
        preferencesTab->setUrlOpener(std::move(opener));
}

void SettingsWindow::setUsageStatsCardAllowed(bool allowed) {
    if (preferencesTab != nullptr)
        preferencesTab->setUsageStatsCardAllowed(allowed);
}

void SettingsWindow::setKnowledgeUndo(std::function<void()> undo) {
    if (preferencesTab != nullptr)
        preferencesTab->setKnowledgeUndo(std::move(undo));
}

SettingsWindow::~SettingsWindow() {
    stopTimer();
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    themeManager.removeChangeListener(this);
    appProperties.getUserSettings()->setValue(kSettingsTabNameKey, tabs.getTabNames()[tabs.getCurrentTabIndex()]);
    appProperties.saveIfNeeded();
}

void SettingsWindow::resized() { tabs.setBounds(getLocalBounds()); }

bool SettingsWindow::handleTabKey(const juce::KeyPress& key) {
    const int count = tabs.getNumTabs();
    if (count == 0)
        return false;
    // Cmd+<digit> is positional and fixed. A digit past the last tab is consumed too, so a text field
    // does not type it.
    const int position = synth::ui::TabSwitchKeys::positionalTabIndex(key);
    if (position >= 0) {
        if (position < count)
            tabs.setCurrentTabIndex(position);
        return true;
    }
    return false;
}

bool SettingsWindow::keyPressed(const juce::KeyPress& key) {
    if (handleTabKey(key))
        return true;
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (onRequestClose)
        onRequestClose();
    else
        synth::ui::closeHostingWindow(*this);
    return true;
}

bool SettingsWindow::redirectWindowFocusToTabStrip(juce::Component* focused) {
    auto* window = getTopLevelComponent();
    if (focused == nullptr || focused != window || window == this || !window->isVisible())
        return false;
    focusCurrentTab();
    return true;
}

void SettingsWindow::changeListenerCallback(juce::ChangeBroadcaster* /*source*/) {
    sendLookAndFeelChange();
    repaint();
}
