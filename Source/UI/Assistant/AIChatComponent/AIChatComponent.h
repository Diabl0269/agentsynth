#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/AccountService.h"
#include "AI/ChatTranscript.h"
#include "AI/ConversationHistorySource.h"
#include "AI/LocalHistoryStore.h"
#include "AI/PatchDiff.h"
#include "AI/PatchFeedbackStore.h"
#include "ChatMessageViewport.h"
#include "SongSession.h"
#include "UI/Assistant/AccountRow.h"
#include "UI/Assistant/EntitlementWatcher.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <atomic>
#include <juce_animation/juce_animation.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <optional>

class ShortcutManager;

namespace synth::ui {
class PaneKeys;
class IconButton;
class PopoverSlot;
class KnowledgeCard;
class KnowledgeSwitch;
} // namespace synth::ui

namespace synth {
namespace planrevert {
struct Conflict;
}
struct CardUndoState;
struct CardUndoHooks;
enum class CardPhase : int;

class AIChatTitleBar;
class AIChatNotice;
struct ChatNotice;
class KnowledgeStore;

class SpinnerDot;
class ThinkingDots;
class ChatEmptyState;
class FollowUpRow;

/**
 * @class AIChatComponent
 * @brief Enhanced chat interface with collapsible patch cards and loading indicators.
 *
 * Phase 5 additions:
 *  - Cancel button: visible only while waiting; aborts in-flight request.
 *  - Animated pulse indicator: a small dot that throbs while waiting, stops on
 *    completion or cancel.  Confined to the input row — no per-tick global repaint.
 *  - Tooltips on all interactive controls.
 */
class AIChatComponent
    : public juce::Component
    , private juce::TextEditor::Listener
    , public juce::Timer
#ifndef NDEBUG
    , private juce::Logger
#endif
{
public:
    AIChatComponent(AIIntegrationService& service, juce::ApplicationProperties& props);
    /** The waiting dot's pulse half-cycle in ms: 600 at full speed, 600 / loopRate() under Reduced. */
    static double waitingDotHalfCycleMs();
    ~AIChatComponent() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    /** Where the glow line under the title bar is drawn (a test reads the pixels there). */
    juce::Rectangle<int> titleLineBounds() const;
    /** The new-chat greeting (null before the panel is built), for tests. */
    juce::Component* getEmptyStateForTesting() const;
    bool emptyStateShownForTesting() const;
    void pressStarterForTesting(int i);
    /** Shows (or ends) the thinking row as a request in flight does, with no request behind it. */
    void setThinkingForTesting(bool thinking);
    void lookAndFeelChanged() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override { applyChatColours(); }
    // Focus-region outline (Source/UI/Layout/FocusRegion.h), drawn OVER children -- the message view
    // and input field tile wall-to-wall against this panel's own edge, so an outline painted at the
    // end of paint() would sit UNDER them and never show.
    void paintOverChildren(juce::Graphics& g) override;

    // Escape cancels an in-flight request. Reached by bubbling: while waiting, the read-only
    // inputField holds focus and does not consume Escape, so the press walks up to us.
    bool keyPressed(const juce::KeyPress& key) override;

    // The title bar and its three keys (New chat, History, Export chat: ShortcutCategory::AIChat). The keys act while
    // keyboard focus is anywhere in this panel; MainComponent hands over its manager so rebinding reaches the tooltips.
    void setShortcutManager(ShortcutManager* shortcuts);
    AIChatTitleBar& getTitleBar() { return *titleBar; }
    // Starts a new conversation (the New chat button and its key): clears the chat and starts a fresh saved record.
    void startNewChat();
    // Runs the title-bar action `key` is bound to. False when it is none of them.
    bool handleTitleBarShortcut(const juce::KeyPress& key);

    void refreshModels();
    void sendButtonClicked();
    void triggerSend() { sendButtonClicked(); }
    /** A project is opening: Send is disabled (and says why) and Enter does not send until it has finished loading. */
    void setProjectLoading(bool loading);
    bool isProjectLoading() const noexcept { return projectLoading_; }

    // Testing hooks: the edit-plan card of the most recent assistant message. The preview is its
    // body text, one line per phase, or the reason a rejected plan cannot apply ("" with no plan);
    // the JSON is the plan the card's Apply hands to AIIntegrationService::applyProjectEdit.
    juce::String getLastPlanPreviewForTesting() const {
        for (auto it = messages.rbegin(); it != messages.rend(); ++it)
            if (it->role == "assistant")
                return it->planPreviewLines.joinIntoString("\n");
        return {};
    }
    juce::String getLastPlanJsonForTesting() const {
        for (auto it = messages.rbegin(); it != messages.rend(); ++it)
            if (it->role == "assistant")
                return it->planJson;
        return {};
    }

    // Decides whether an outgoing message asks for an edit plan (structured output: the live patch,
    // and with a timeline the arrangement, plus the schema) rather than a free-text answer. Pure and
    // free-standing (no UI state) so it can be unit-tested directly: any message naming a real
    // module/effect type, or using a generic edit or arrangement word, is treated as an edit request. `moduleTypeNames`
    // is normally AIStateMapper::moduleFactoryTypeNames() — passed in explicitly so a test can supply a synthetic
    // registry without touching the real module factory.
    static bool shouldUseStructuredOutput(const juce::String& text, const juce::StringArray& moduleTypeNames);

    // Whether a message asks for a whole new song (the hosted song plan and steps, docs/ai/song-steps.md) rather than
    // an edit: a song word, or a genre name with no edit verb and no module type. Pure, like the check above.
    /** True when an edit plan builds two or more tracks: the answer is a song, whatever route asked for it. */
    static bool isSongShapedPlan(const juce::var& plan);
    static bool shouldPlanSong(const juce::String& text, const juce::StringArray& moduleTypeNames);

    // The follow-up suggestions a reply's `suggestions` list offers (cleaned, at most three, none that would start a
    // song), removed from `envelope` so it is never applied or saved.
    static std::vector<juce::String> takeFollowUps(juce::var& envelope);

    // Testing hooks for the song cards: the session of the newest message that has one (null when none), and the
    // message count.
    std::shared_ptr<SongSession> getLastSongSessionForTesting() const {
        for (auto it = messages.rbegin(); it != messages.rend(); ++it)
            if (it->song)
                return it->song;
        return nullptr;
    }
    int getInputRowHeightForTesting() const { return currentInputRowHeight(); }
    juce::TextEditor& getInputFieldForTesting() { return inputField; }
    juce::String getInputHintForTesting() const { return inputField.getTextToShowWhenEmpty(); }
    // How many times a starter moved keyboard focus to the input (a headless window cannot hold focus to read back).
    int getInputFocusRequestsForTesting() const { return inputFocusRequests_; }
    // The follow-up suggestions row (FollowUpRow.h), whether or not it shows.
    FollowUpRow& followUpRowForTesting() { return *followUps_; }
    // The "Show follow-up suggestions" preference changed: the owner of the settings listener calls this.
    void applyFollowUpPreference();
    /** Delivers a key to the request field the way a focused press reaches it: the panel's key listener first, then
     *  the editor. Returns whether either used it. */
    bool pressKeyInInputForTesting(const juce::KeyPress& key) {
        return inputKeys_.keyPressed(key, &inputField) || inputField.keyPressed(key);
    }
    /** Advances the row's running height ease to `ms` after its first frame (no VBlank reaches an off-screen panel). */
    void stepInputRowEaseForTesting(double ms) { inputGrowAnim_.stepForTest(ms); }
    size_t getMessageCountForTesting() const { return messages.size(); }
    // The message bubbles that exist (a long chat builds only its newest), the oldest message among them, and a scroll
    // of the message list to `y` as the user's wheel or scroll bar would make.
    int getBuiltBubbleCountForTesting() const;
    size_t getFirstBuiltMessageForTesting() const { return firstBuiltMessage_; }
    void scrollMessagesToForTesting(int y) { viewport.setViewPosition(0, y); }
    int getMessageViewTopForTesting() const { return viewport.getViewPositionY(); }
    juce::String getMessageTextForTesting(size_t index) const {
        return index < messages.size() ? messages[index].text : juce::String();
    }
    // The card of message `index`, as a component; null when that message has none showing.
    juce::Component* getSongCardForTesting(size_t index) const;
    bool hasEditPlanCardForTesting(size_t index) const;

    /**
     * @brief Attaches (or detaches, with nullptr) the account UI to `service`.
     *
     * Non-owning, nullable — mirrors AIIntegrationService::setUndoManager()'s precedent
     * ("constructing without one keeps the old ... behaviour"). Forwards to
     * accountRow.setAccountService() and registers this component as a listener of
     * AccountService's state and access-token signals (deregistered on re-attach and in the
     * destructor). AccountRow and SignInDialog never subscribe themselves; they are notified by
     * AccountRow::refresh() (called from the state listener registered here), which forwards on
     * to any open SignInDialog. Only MainComponent calls this, exactly once, after construction.
     */
    void setAccountService(AccountService* service);

    // Public so a composing owner (MainComponent) can pass it as the fallback default when
    // re-reading the persisted "aiRequestTimeoutMs" setting itself — see the ORDERING CONTRACT
    // comment on kDefaultRequestTimeoutMs's declaration below for why that re-read exists.
    static constexpr int kDefaultRequestTimeoutMs = 240000;

    /**
     * @brief Sets the request timeout, in milliseconds, used both by this component's own
     *        in-flight-request watchdog (timerCallback()) and forwarded to aiService so the
     *        active provider's connection timeout matches. Called from Settings (AISettingsTab)
     *        when the user changes the "Request Timeout" preset; the constructor also calls this
     *        indirectly by assigning requestTimeoutMs from the persisted setting and pushing it
     *        to aiService directly.
     */
    void setRequestTimeoutMs(int timeoutMs) {
        requestTimeoutMs = timeoutMs;
        aiService.setRequestTimeoutMs(timeoutMs);
    }

    // Testing hook: directly invokes the cancel action synchronously (mirrors triggerSend).
    // Use in headless tests instead of cancelButton->triggerClick(), which posts async.
    void simulateCancelClick() { handleUserCancel(); }

    synth::ui::PaneKeys& getPaneKeysForTest() noexcept;
    // Testing hook: the Escape-key path, without needing real keyboard focus.
    void simulateEscapeKey() { keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); }

    // Testing hook: returns true if the cancel button is currently visible.
    bool isCancelVisible() const { return cancelFade_.isShown(); }

    // Testing hook: returns the current isWaitingForResponse flag.
    bool isWaiting() const { return isWaitingForResponse; }

    // Called on the message thread with true when a request goes out and false when it ends (a reply,
    // a failure, a timeout or a cancel). The host shows "the assistant is working" from it.
    std::function<void(bool)> onWaitingChanged;
    // Called on the message thread when a message is actually sent to the assistant.
    std::function<void()> onMessageSent;
    // Called on the message thread with the plan's title when a whole-song build lands. The host uses it as a
    // suggested name for a project that has none yet; it never renames a named one.
    std::function<void(const juce::String& title)> onSongBuilt;
    // The saved project the chat is working in: its file or bundle folder, or an invalid File when it has never been
    // saved. Asked when a song build lands, to record where the song went (chat export and History row).
    std::function<juce::File()> currentProjectFile;
    // The open project's name; asked after onSongBuilt, so a project that song just named reports that name.
    std::function<juce::String()> currentProjectName;
    // The finished song card's Play button: the host plays the project from the start.
    std::function<void()> onPlaySong;
    // The built song card's Show clip: the host scrolls the timeline to this clip, the melody the song was built
    // around, and selects it. Only asked while the clip is in the open project.
    std::function<void(synth::ClipId)> onShowMelodyClip;

    // Save as preset on the edit-plan card (docs/ai/plan-preset.md). `presetFolder` is the folder the preset goes to
    // (the host passes its patch folder; unset, the shared Patches folder), `onPresetSaved` hears the saved file's
    // name, and `presetNamePrompt` asks for the name and calls back with it (unset, the app's Save preset window;
    // a test supplies the name without a window).
    std::function<juce::File()> presetFolder;
    std::function<void(const juce::String& name)> onPresetSaved;
    std::function<void(std::function<void(const juce::String&)>)> presetNamePrompt;

    // Test mode: shows `content` as one assistant answer, read and previewed as a provider's reply would be.
    // A `tookMs` of 0 or more is the answer's time, and the conversation is saved as after a real reply.
    /** Test mode: publishes `snapshot` as the account's state (signed out, a plan and a use count) through the account
     *  service's test gate; false outside a test-mode launch or with no account service. */
    bool setAccountSnapshotForTesting(const AccountSnapshot& snapshot) {
        return accountServicePtr != nullptr && accountServicePtr->setSnapshotForTesting(snapshot);
    }
    void showAssistantAnswerForTesting(const juce::String& content, int tookMs = -1);
    // Test mode: shows a song card as the chat would at `phase` ("plan", "building" or "built") for the plan in
    // `planDataJson` (the data of a plan reply), with `stepCount` generated steps of which `stepsDone` are finished.
    // `sentMelodyName` is the melody the request carried, for the plan card's melody line, and `melodyClip` the
    // timeline clip id it came from (0: unknown), for the built card's Show clip.
    // False, with nothing shown, when the plan or the phase is not usable.
    bool showSongCardForTesting(const juce::String& planDataJson, const juce::String& phase, int stepCount,
                                int stepsDone, const juce::String& sentMelodyName = {},
                                const juce::String& envelopeJson = {}, std::int64_t melodyClip = 0);

    // Testing hook: returns the currently configured request timeout, in milliseconds.
    int getRequestTimeoutMsForTesting() const { return requestTimeoutMs; }

    // Testing hook: responseMs of the most recent assistant message, or -1 if none / unmarked.
    int getLastAssistantResponseMs() const;

    // Compact wait-time label for the AI role row ("340ms", "1.2s", "1m 5s").
    static juce::String formatResponseTime(int ms);

    // Height (in px) needed to render `text` word-wrapped at `width` using `font`, measured with
    // a juce::GlyphArrangement (the same wrapping primitive drawFittedText()/drawLabel() use
    // under the hood), rounded up so a bounding box that lands exactly on a line boundary still
    // gets the extra line rather than one short. Never less than one line's height. Shared by
    // every element in this panel whose text length varies at runtime — EditPlanCard's preview
    // text, hostedModeNotice, downgradeStripLabel — so none of them estimate their own height from
    // a fixed single-line constant or a naive line count (the bug that clipped the "Preview
    // unavailable..." status line and truncated the downgrade notice). Public + static, mirroring
    // formatResponseTime()'s testable-helper precedent above.
    static int computeWrappedTextHeight(const juce::Font& font, const juce::String& text, int width);

    // Testing hook: text of the in-flight "AI is thinking..." status label, or empty when not waiting.
    juce::String getWaitingStatusText() const;
    // The dot and the line of the thinking row in the message list, or null when no request is out.
    juce::Component* getWaitingSpinnerForTesting() const;
    juce::Component* getWaitingLabelForTesting() const { return waitingStatusLabel; }

    // Testing hook: replaces the real "open in default browser" action a Quota error's Upgrade
    // button invokes, so tests can assert on the URL without ever launching a real browser.
    void setUrlOpenerForTesting(std::function<void(const juce::URL&)> opener) { urlOpener = std::move(opener); }

    void openUpgradePage();

    // The Pro limit notice's Leave feedback: the host opens Settings on its Feedback tab.
    std::function<void()> onLeaveFeedback;
    // Opens the sign-in; unset, the account row's own sign-in window. A test, or test mode, replaces it.
    std::function<void()> signInStarter;
    // The notice of message `index` (null when it has none showing).
    AIChatNotice* noticeViewForTesting(size_t index) const;
    // Test mode: installs `provider` as the AI service's and keeps sign-in presses from opening a window. False outside
    // a test-mode launch.
    bool useScriptedProviderForTesting(std::unique_ptr<AIProvider> provider);

    // Testing hook: redirects the local feedback log to a caller-supplied file so tests never
    // touch the real per-user app-data location. Mirrors setUrlOpenerForTesting.
    void setPatchFeedbackFileForTesting(const juce::File& file) { patchFeedbackStore = PatchFeedbackStore(file); }

    // Testing hook: redirects local chat-history persistence (LocalHistoryStore) to a
    // caller-supplied directory so tests never touch the real per-user app-data location. Mirrors
    // setPatchFeedbackFileForTesting.
    void setLocalHistoryDirectoryForTesting(const juce::File& dir) { localHistoryDirOverride = dir; }
    // The open chat's record fields, as the next save writes them.
    const juce::String& currentTitleForTesting() const { return currentTitle; }
    const juce::String& currentTitleSourceForTesting() const { return currentTitleSource; }
    // Test mode and tests: a song plan with this title exists / a song with this title was built (the chat is saved).
    void notePlanForTesting(const juce::String& planTitle) { noteSongPlanTitle(planTitle); }
    void noteBuiltForTesting(const juce::String& planTitle) {
        noteSongPlanTitle(planTitle);
        noteSongBuilt(planTitle);
        saveCurrentConversationLocally();
    }
    void simulateNewChatForTesting() { startNewChat(); }
    // The History row actions, as the row menu runs them.
    void renameHistoryForTesting(const juce::String& id, const juce::String& title) {
        renameHistoryConversation(id, title);
    }

    // Testing hook: installs a fake AuthClient::HttpPerformer for the rating callback's
    // feedback-sync POST, so a test can assert on the request the detached background thread sends
    // without ever opening a real socket. Mirrors setHistorySourcesForTesting's fake-transport
    // idiom, but at the HttpPerformer layer rather than ConversationHistorySource, since this call
    // constructs its own AuthClient directly.
    void setFeedbackHttpPerformerForTesting(synth::AuthClient::HttpPerformer performer) {
        testFeedbackHttpPerformer = std::move(performer);
    }

    // Testing hook: replaces the real local/cloud history backends (historyButtonClicked() would
    // otherwise construct a LocalHistorySource against the real directory, and a CloudHistorySource
    // that makes a real HTTP call) with fakes, so tests can assert which backend a given
    // AccountSnapshot routes to without touching disk or the network. Either may be null; a null
    // cloud source means historyButtonClicked() falls back to a no-op stand-in that reports
    // ok=false (mirrors "signed in but the request failed" rather than crashing).
    void setHistorySourcesForTesting(std::unique_ptr<ConversationHistorySource> local,
                                     std::unique_ptr<ConversationHistorySource> cloud) {
        testLocalHistorySource = std::move(local);
        testCloudHistorySource = std::move(cloud);
    }

    // Test mode: a scripted server history behind the real History list. False outside a test-account launch.
    bool useScriptedCloudHistoryForTesting(std::unique_ptr<ConversationHistorySource> cloud) {
        if (AccountService::isTestAccountAllowed())
            scriptedCloudHistory_ = std::move(cloud);
        return scriptedCloudHistory_ != nullptr;
    }

    // Testing hook: the History button's click handler, exposed synchronously (mirrors
    // simulateCancelClick()/triggerSend()) so tests can drive the real list/restore/downgrade-date
    // path without a real click event.
    void simulateHistoryButtonClick() { historyButtonClicked(); }

    // Testing hook: true once historyButtonClicked() has shown the list (no window opens in headless tests, but the
    // list is built and kept: historyListForTesting()), which proves the list/backend-selection logic ran.
    bool didShowHistoryPopupForTesting() const { return lastHistoryPopupShown; }
    bool lastHistoryPopupWasCloudForTesting() const { return lastHistoryPopupWasCloud; }
    const std::vector<LocalConversationSummary>& lastHistoryListForTesting() const { return lastHistoryList; }
    // The history list the last History click built under test: read its rows and drive its keys and clicks through
    // the helpers in ChatHistoryPicker.h. Null before a click.
    juce::Component* historyListForTesting() const { return testHistoryList.get(); }

    // Testing hooks for Export chat: the button, the document it would write, and writing it to `file` without a
    // dialog.
    synth::ui::IconButton& getExportButtonForTesting();
    juce::var buildChatExportForTesting() const { return buildChatExport(); }
    bool writeChatExportForTesting(const juce::File& file) const { return writeChatExport(file); }

    // Testing hook: historyButton's tooltip, which carries the upsell strip's explanatory text
    // whenever !isProPlan(snapshot) — see updateUpsellStrip()'s doc comment. Not const: JUCE's
    // Button::getTooltip() (via SettableTooltipClient) isn't a const member function.
    juce::String getHistoryButtonTooltipForTesting();

    // The notes the assistant reads with each request (docs/ai/knowledge.md). The app reads and saves the global ones
    // under the user settings folder; a test points setGlobalFile at a temporary file first.
    KnowledgeStore& getKnowledgeStore() noexcept;
    /** Flips "Use Knowledge" for the open song (the rebindable shortcut and the panel's switch). */
    void toggleKnowledgeForSong();
    /** Opens the Knowledge card out of its button; a second call closes it. */
    void showKnowledgeCard();
    bool isKnowledgeCardOpen() const;
    /** The words the "Use Knowledge" switch shows on hover, with its shortcut. */
    void setKnowledgeSwitchTooltip(const juce::String& text);
    synth::ui::IconButton& getKnowledgeButtonForTesting();
    synth::ui::KnowledgeSwitch& getSongKnowledgeSwitchForTesting();
    synth::ui::KnowledgeCard* getKnowledgeCardForTesting() const;

    // Testing hook: the "Clear my history" confirmation-menu-item handler, exposed synchronously.
    void simulateClearHistoryConfirmed() { performClearHistory(); }

    // Testing hook: restoring a specific history entry, exposed synchronously. A test of the row click or the Return
    // key goes through historyListForTesting() instead, which reaches restoreConversation() the way a real pick does.
    void simulateRestoreConversationForTesting(const juce::String& id, bool isCloud) {
        restoreConversation(id, isCloud);
    }

private:
    void layoutMessageList(int listWidth);
    void timerCallback() override;
    void applyFetchedModels(const juce::StringArray& models, bool success); // message thread

    // Refreshes the in-flight thinking label with the current elapsed wait (no full redraw).
    void refreshWaitingStatusLabel();
    // Re-applies the theme-derived colours of the chat's own buttons, console and placeholder (ChatPalette.h).
    void applyChatColours();

    // Stops the in-flight request and resets all waiting state.
    // Called both by the cancel button and by the timeout path.
    void cancelRequest();

    // The user-initiated cancel: cancelRequest() plus the "Cancelled." bubble and focus restore.
    // Shared by the Cancel button and the Escape key so the two cannot drift.
    void handleUserCancel();

    class MessageBubble;
    // The one card an answer that changes the project renders (AIChatComponentEditPlanCard.h).
    class EditPlanCard;

    // The busy dot (SpinnerDot.h): pulses in the input row while a request waits.
    using SpinnerDot = synth::SpinnerDot;

    AIIntegrationService& aiService;
    juce::ApplicationProperties& appProperties;
    bool isWaitingForResponse = false;
    void setWaiting(bool waiting);

    // Wall-clock start of the in-flight wait (juce::Time::getMillisecondCounter).
    // Meaningful only while isWaitingForResponse is true.
    uint32_t requestStartMs = 0;

    // Non-owning pointer to the "AI is thinking..." label in messageList (owned by messageList).
    // Null whenever not waiting. Cleared before messageList.deleteAllChildren().
    juce::Label* waitingStatusLabel = nullptr;
    // The pulsing dot beside that label, inside the message list (the one in the input row stays). Same lifetime and
    // null rules as the label; waitingFade_ eases both in the first time a wait starts, and is dropped before they go.
    ThinkingDots* waitingSpinner = nullptr;
    std::unique_ptr<synth::ui::FadeVisibility> waitingFade_;
    bool waitingRowShown_ = false;
    void dropWaitingRow();

    // Instance value actually compared against in timerCallback(); defaults to
    // kDefaultRequestTimeoutMs (declared above, public) and is overridden by the persisted
    // "aiRequestTimeoutMs" setting (read in the constructor) and/or setRequestTimeoutMs() (called
    // from Settings, or from MainComponent's ORDERING CONTRACT re-sync). Kept in sync with
    // AIIntegrationService's own copy so the UI watchdog and the active provider's connection
    // timeout can never drift apart.
    int requestTimeoutMs = kDefaultRequestTimeoutMs;
    // Tick rate for the live thinking timer — updates the status label only (not a full-panel
    // repaint). Matches the AI-thinking spinner exception in the UI perf contract.
    static constexpr int kWaitingStatusIntervalMs = 500;
    static constexpr int kWaitingDotGutter = 36; // the dot's column left of the thinking line

    // Non-owning; set (once, by MainComponent) via setAccountService(). Held only so the
    // destructor can clear the two callback slots it installs on the service — see
    // setAccountService()'s comment for the single-owner contract those slots are under.
    AccountService* accountServicePtr = nullptr;
    AccountService::ListenerId stateListenerId = 0;
    AccountService::ListenerId tokenListenerId = 0;
    AccountRow accountRow;

    // Handle for the request currently in flight, so cancelRequest() can tell the provider to
    // actually abandon it. Default (value 0) whenever nothing is outstanding — cleared by the
    // response handler before teardown so a completed request is never "cancelled".
    AIProvider::RequestId activeRequestId{};

    ChatMessageViewport viewport;
    juce::Component messageList;
    std::unique_ptr<synth::ui::PaneKeys> paneKeys_; // Up/Down/Escape between the controls (FocusStepWithin.h)
    /** While the message box holds one line, Up and Down have no other use there: they step like the other controls.
     * Its Escape stays with onEscapeKey (cancel while a request is in flight). */
    struct InputKeys final : juce::KeyListener {
        explicit InputKeys(AIChatComponent& o)
            : owner(o) {}
        bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override;
        AIChatComponent& owner;
    };
    InputKeys inputKeys_{*this};
    void attachPaneKeys();
    juce::TextEditor inputField;
    int inputFocusRequests_ = 0;
    // The request field wraps and the input row follows its text (AIChatComponentInputRow.cpp).
    static constexpr int kInputRowMinHeight = 40;
    static constexpr int kInputRowMaxLines = 5;
    float inputRowHeight_ = static_cast<float>(kInputRowMinHeight); // what resized() lays the row out at
    int inputRowTarget_ = kInputRowMinHeight;                       // the whole-line height the row eases to
    int currentInputRowHeight() const;
    int inputRowHeightForText() const;
    void applyInputIndents();
    void updateInputRowHeight(bool fromLayout);
    void textEditorTextChanged(juce::TextEditor& editor) override;
    juce::TextButton sendButton;
    bool projectLoading_ = false;  // set while a project opens; Send stays disabled
    juce::TextButton cancelButton; // Visible ONLY while waiting
    // The title bar: New chat, History (opens the history list) and Export chat (saves the conversation as a JSON
    // file, AIChatComponentExport.cpp), wired in AIChatComponentTitleBar.cpp.
    std::unique_ptr<AIChatTitleBar> titleBar;
    // The greeting a new chat shows while it has no message (ChatEmptyState.h); built with the panel.
    std::unique_ptr<ChatEmptyState> emptyState;
    std::unique_ptr<synth::ui::FadeVisibility> emptyFade_;
    // The history list while it is open; the History button stays lit for as long as it is.
    std::unique_ptr<synth::ui::PopoverSlot> historySlot_;
    // The usage card while it is open, opened from the title bar's usage widget (AIChatComponentUsage.cpp).
    std::unique_ptr<synth::ui::PopoverSlot> usageSlot_;
    // The store, the per-song switch and the card's popover slot (AIChatComponentKnowledgeParts.h).
    struct KnowledgeParts;
    static std::unique_ptr<KnowledgeParts> makeKnowledgeParts(AIChatComponent& owner);
    // Filled in the constructor (AIChatComponent.cpp), where KnowledgeParts is complete: a default member initializer
    // here would make GCC build the unique_ptr's destructor in this header, against the incomplete type.
    std::unique_ptr<KnowledgeParts> knowledge_;
    void setUpKnowledge();
    void syncSongKnowledgeSwitch(bool animate);
    juce::ComboBox modelPicker;

    // Privacy disclosure: visible only while the active provider is hosted (RemoteProvider).
    // Zero-height/invisible otherwise, same contract as accountRow below it in the
    // bottom-chrome stack — see updateHostedModeNotice() and resized().
    juce::Label hostedModeNotice;

    // Upsell strip: an "Upgrade to Pro" button, shown whenever !isProPlan(snapshot) —
    // including with NO AccountService attached at all, which deliberately diverges from
    // accountRow/hostedModeNotice's "invisible until a service says otherwise"
    // convention: those default to invisible because they have nothing true to say yet, but "not
    // Pro" is already true before any AccountService is ever attached (every caller starts on the
    // free tier, signed out). The explanatory text ("Your history is saved on this computer only.
    // subscribers get automatic cloud backup across devices.") lives on historyButton's tooltip
    // instead of a separate label, so it doesn't compete for space in the bottom-chrome stack —
    // see updateUpsellStrip().
    juce::TextButton upsellButton;

    // Downgrade notice: "Your subscription has lapsed, so your saved history will be deleted on
    // {date}." Shown only once signed in, !isProPlan(snapshot), AND a grace-period deletion date is
    // known — which is learned ONLY from an explicit History-button click (listConversations()
    // writes on read, docs/ai/history.md#server-side-conversation-history — must not be polled). See
    // historyButtonClicked()/updateDowngradeStrip().
    juce::Label downgradeStripLabel;
    juce::String lastDeletionScheduledAt; // "" = none known/pending

    // Pulse animation for the "AI is thinking" state indicator.
    // VBlankAnimatorUpdater is attached to this Component.
    juce::VBlankAnimatorUpdater vblankUpdater{this};
    std::unique_ptr<SpinnerDot> spinnerDot;
    synth::ui::AnimationDriver inputGrowAnim_; // the row's height ease

    // Keeps the plan badge and requests counter current: refreshes when the app regains focus and
    // polls after Upgrade until the plan is Pro (see EntitlementWatcher).
    EntitlementWatcher entitlementWatcher{
        [this] {
            if (accountServicePtr != nullptr)
                accountServicePtr->refreshEntitlement();
        },
        [this] { return accountServicePtr != nullptr && isProPlan(accountServicePtr->getSnapshot()); }};

    // Cancel, the spinner and the three bottom banners fade in and out (160 ms in, 110 ms out, 80 ms under
    // Reduce Motion) instead of popping. A banner's strip height follows its fade through progress(), so
    // the rows around it slide; headless and off-screen they land at once. Declared after the components
    // they wrap.
    synth::ui::FadeVisibility cancelFade_{&cancelButton};
    std::unique_ptr<synth::ui::FadeVisibility> spinnerFade_;
    synth::ui::FadeVisibility hostedNoticeFade_{&hostedModeNotice};
    synth::ui::FadeVisibility upsellFade_{&upsellButton};
    synth::ui::FadeVisibility downgradeFade_{&downgradeStripLabel};

    // Opens a Quota error's "Upgrade to Pro" button target. Real default; overridden in tests via
    // setUrlOpenerForTesting() so no test ever launches a real browser.
    std::function<void(const juce::URL&)> urlOpener = [](const juce::URL& u) { u.launchInDefaultBrowser(); };

    // Local, append-only feedback log. Always written unconditionally (offline, signed-out,
    // and free-tier fallback); the rating callback below additionally syncs to the server
    // when a server message id is available and the account is signed-in Pro — see
    // PatchFeedbackStore::record()'s doc comment for the local log's own shape.
    PatchFeedbackStore patchFeedbackStore;

    // Test injection for the feedback-sync POST the rating callback fires on a detached
    // background thread (mirrors CloudHistorySource's HTTP-transport shape, but this call goes
    // straight through a locally-constructed AuthClient rather than a ConversationHistorySource,
    // since it isn't a history operation). Empty (falsy) in production, where a real AuthClient
    // with the default libcurl-backed performer is used instead.
    synth::AuthClient::HttpPerformer testFeedbackHttpPerformer;

    void updateChatDisplay();

    // A long chat builds bubbles for its newest messages only, so opening a saved chat of hundreds of turns is as quick
    // as a short one. `firstBuiltMessage_` is the index of the oldest message that has a bubble (0 = all of them);
    // scrolling to the top builds the next older chunk above (loadOlderMessages) and keeps the view where it was. The
    // data (`messages`, the export, the model's history) always holds every turn.
    static constexpr size_t kTailBubbles = 40;
    static constexpr size_t kOlderChunk = 40;
    size_t firstBuiltMessage_ = 0;
    MessageBubble* makeBubbleAt(size_t index);
    void showOnlyNewestMessages(); // restore: start the window at the newest kTailBubbles
    void loadOlderMessages();
    void maybeLoadOlderMessages(); // the view reached the top: loadOlderMessages, once the move has settled
    MessageBubble* bubbleForMessage(size_t index) const;
    void scrollToBottom();

    // Syncs hostedModeNotice's visibility to aiService.isCurrentProviderHosted(). Called
    // synchronously (provider identity is known immediately after setProvider(), no need to wait
    // for the async model fetch) from refreshModels() — the same post-setProvider() resync point
    // documented for model discovery (see CLAUDE.md "AI model discovery ordering").
    void updateHostedModeNotice();

    // Thumbs up/down on a patch card. `None` is the UI's un-rated default and is never
    // itself written to PatchFeedbackStore — only Up/Down get persisted.
    enum class PatchRatingUiState { None, Up, Down };

    struct MessageData {
        juce::String role;
        juce::String text;
        // The edit plan this answer carries, as JSON: a patch, a sibling "timelineOps" list, or both
        // (AIIntegrationService::previewProjectEdit). Empty for a plain-text answer. Saved into
        // history re-fenced as a ```json block, and recorded with a rating.
        juce::String planJson;
        bool isExpanded = false;
        // Session-scoped UI rating state, not reconstructed on replay — the durable record lives in patchFeedbackStore,
        // not here.
        PatchRatingUiState ratingState = PatchRatingUiState::None;
        juce::String ratingComment;

        // Server-assigned id for this assistant message, from AIResponse::messageId
        // (x-message-id header — Pro plan + persistence succeeded only). Only ever set for a live,
        // same-session assistant message, NOT reconstructed by the history-replay loop, same
        // "session-scoped" precedent as ratingState above. A rating on a restored
        // conversation therefore stays local-only; this is a deliberate scope limit, not a bug.
        juce::String serverMessageId;

        // The plan's preview, computed ONCE (attachPlanPreview()) when this message is created, not
        // on every updateChatDisplay() re-render: a snapshot of what the plan would do to the
        // project as it was then. planOk false means the engine refused it, and planPreviewLines
        // then holds the one line saying why (the card offers no Apply). planDetails is the
        // per-change list behind the card's details toggle (PatchDiff.h: a merge diffs, a replace
        // summarises the new patch).
        bool planOk = false;
        juce::StringArray planPreviewLines;
        juce::String planDetails;
        // Small mistakes the engine repaired around (ProjectEditResult::notes), plain words; the card shows one
        // line for them. planSkippedCount of them dropped something, the rest adjusted a value.
        juce::StringArray planNotes;
        int planSkippedCount = 0;

        // Elapsed wait ms for bubbles that ended an in-flight request; -1 = no marker
        // (history restore, apply-failure messages).
        int responseMs = -1;

        // True once the card's Apply succeeded; saved with the history (kPlanAppliedMarker).
        bool planApplied = false;
        bool planPresetSaved = false; // the card's Save as preset ran; kept for this session only, not in history
        // The patch phase as rows, and how many leading previewLines they replace; the live project around the apply
        // (null for a restored chat), for the card's Undo. Session-only.
        std::vector<PlanChangeRow> planRows;
        int planPatchLines = 0;
        std::shared_ptr<CardUndoState> cardUndo;

        // The follow-up suggestions this reply carries; session-only like the rating state.
        std::vector<juce::String> followUps;

        // Long message unfolded by the reader; kept across rebuilds, never saved to history.
        bool textUnfolded = false;

        // The song plan and build this message shows (AIChatComponentSong.cpp); session-scoped like the rating state,
        // so a restored conversation shows the applied edit-plan card only.
        std::shared_ptr<SongSession> song;

        // The notice this message shows instead of text (AIChatNotice.h); session-scoped, never saved or exported.
        std::shared_ptr<ChatNotice> notice;

        // The ChatTranscript turn this message belongs to; -1 for a message restored from history or added by the chat.
        int turnIndex = -1;
    };
    static inline const juce::String kPlanAppliedMarker = "\n<!-- edit-plan-applied -->";
    // Saved after an answer's content so a reopened chat still knows how long the answer took ("\n<!-- took-ms:21100
    // -->").
    static inline const juce::String kDurationMarkerStart = "\n<!-- took-ms:";
    std::vector<MessageData> messages;

    // -- Export chat (AIChatComponentExport.cpp)
    static constexpr size_t kNoTurn = (size_t)-1;
    ChatTranscript transcript;    // the raw data of this conversation's live turns, in memory only
    size_t activeTurn_ = kNoTurn; // the turn whose answer is awaited
    std::unique_ptr<juce::FileChooser> exportChooser;
    // Starts a transcript turn for the user message just added; becomes activeTurn_.
    size_t beginTurn(const juce::String& text, ChatTurn::Kind kind);
    void recordAnswer(size_t turn, const juce::String& content, const juce::var& plan, const MessageData& answer);
    void recordFailure(size_t turn, const juce::String& message);
    void recordApplied(const MessageData& data, const ProjectEditResult& result);
    void recordSongPlan(const std::shared_ptr<SongSession>& session, const songsteps::PlanReply& reply);
    void recordSongEvent(const SongSession& session, const songsteps::StreamEvent& event);
    void recordSongOutcome(const SongSession& session, const AIIntegrationService::SongBuildOutcome& outcome);
    std::vector<ChatTurn> collectExportTurns() const;
    juce::var buildChatExport() const;
    bool writeChatExport(const juce::File& file) const;
    void exportChatClicked();
    void setUpTitleBar();
    // The usage widget in the title bar: shows the account's UsageSummary (AIChatComponentUsage.cpp); a press opens the
    // details card, or the sign-in while signed out.
    void pushUsageToTitleBar();
    void usageWidgetClicked();
    void setUpEmptyState();
    void updateEmptyState();
    // Export is disabled, with a tooltip saying why, while the conversation has no message.
    void updateExportButton();

    // -- Song steps (AIChatComponentSong.cpp)
    // -------------------------------------------------------------------------- Sends `text` as a hosted song plan;
    // the user bubble and waiting state are already set up by the caller.
    void startSongPlan(const juce::String& text, size_t pendingPlanIndex);
    void handleSongPlan(const juce::String& text, size_t pendingPlanIndex,
                        const AIIntegrationService::SongPlanOutcome& outcome);
    void replanSong(size_t index, int lengthIndex, int detailIndex, const juce::String& changeText,
                    const juce::String& noticeAfter);
    void buildSongAt(size_t index);
    void handleSongEvent(const std::shared_ptr<SongSession>& session, const songsteps::StreamEvent& event);
    void handleSongFinished(size_t index, const std::shared_ptr<SongSession>& session,
                            const AIIntegrationService::SongBuildOutcome& outcome);
    void dismissSong(size_t index);
    // Saving a built song with the chat and putting it in again (AIChatComponentSongReapply.cpp).
    // The marker saved after a built song's plan, so a reopened chat shows its song card; "" for anything else.
    static juce::String songMarkerFor(const MessageData& data);
    // Removes the marker from `content`; the saved song as JSON, or void.
    static juce::var takeSongMarker(juce::String& content);
    // Turns a replayed message back into its built song card; leaves it alone when `saved` holds no readable song.
    static void restoreBuiltSong(MessageData& data, const juce::var& saved);
    // "Apply again": the built song goes into the project once more, as one undo step, with no request.
    void applySongAgain(size_t index);
    void undoSong(size_t index, bool keepMine);
    void cancelSongBuild();
    // Index of the newest message whose song card is waiting to be built; -1 when none.
    int pendingSongPlanIndex() const;
    bool refreshSongBubble(size_t index);
    // What the song cards ask of the chat, bound to one message's index (makeSongHooks, beside MessageBubble). Each
    // runs on a later message-loop turn, because the redraw it causes deletes the card that called it.
    struct SongHooks {
        std::function<void()> onBuild, onCancelPlan, onCancelBuild, onPlay, onApplyAgain;
        std::function<std::vector<planrevert::Conflict>()> probeUndo;
        std::function<void(bool keepMine)> onUndo;
        std::function<void(int lengthIndex, int detailIndex)> onReplan;
        std::function<std::optional<juce::Colour>(const juce::String&)> trackColour; // the dots
        std::function<bool()> melodyClipPresent;                                     // the Details' Show clip
        std::function<bool()> onShowMelodyClip;
    };
    // The melody clip of a built song when it is still in the open project, else an invalid id (SongSession).
    synth::ClipId songMelodyClip(const SongSession& session) const;
    SongHooks makeSongHooks(size_t i);
    // Follow-up suggestions (AIChatComponentFollowUps.cpp). The row is one component the message list keeps across
    // redraws; syncFollowUps() decides whether it shows, and resetFollowUps() starts it over for another chat.
    std::unique_ptr<FollowUpRow> followUps_;
    bool followUpsHidden_ = false; // for the open chat
    void setUpFollowUps();
    void syncFollowUps();
    bool followUpsEnabled() const;
    void sendFollowUp(const juce::String& text);
    void hideFollowUps();
    void neverShowFollowUps();
    void resetFollowUps(const juce::String& conversationId);
    // A starter was pressed: its text goes in the input box, the box takes keyboard focus with the caret at the end,
    // and nothing is sent (a request costs a use).
    void prefillInput(const juce::String& text);
    // The input's hint: the usual one, or an invitation to follow up while the latest message is a built song.
    juce::String inputHint() const;
    void refreshInputHint();
    // Notices (AIChatComponentNotices.cpp). accountChanged is the state listener's part.
    void accountChanged();
    bool needsSignIn() const;
    void startSignIn();
    bool askToSignInForSong(const juce::String& text);
    bool holdBuildForSignIn(const std::shared_ptr<SongSession>& session);
    void resumeAfterSignIn();
    std::shared_ptr<ChatNotice> noticeFor(const AIProvider::AIError& error) const;
    std::shared_ptr<ChatNotice> makeLimitNotice() const;
    void pushNotice(std::shared_ptr<ChatNotice> notice, int elapsedMs = -1);
    void removeNotices(const std::function<bool(const ChatNotice&)>& which);
    void noticePressed(const std::shared_ptr<ChatNotice>& notice, bool primary);
    void resendNotice(const std::shared_ptr<ChatNotice>& notice);
    juce::Image takeRetriedNotice();
    void crossFadeTo(size_t index, const juce::Image& was);
    void focusNewestRetry();
    juce::Component* bubbleComponent(size_t index) const;
    AccountState lastAuthState_ = AccountState::SignedOut;
    // Sends `text` as typing it and pressing Send does; `addBubble` false when the chat already shows it.
    void sendRequest(const juce::String& text, bool addBubble);
    juce::String lastRequestText_;
    void dispatchRequest(const juce::String& text, bool projectPlan, bool editRequest);
    // The song build in flight (an index into messages), or -1; its card replaces the waiting label and the timeout.
    int songBuildIndex = -1;

    // The answer to a sent message, on the message thread: one bubble, plus the edit-plan card when
    // the answer carries a plan. `wantsPlan` says the request asked for structured output, so a
    // response that is all JSON is read as a plan rather than shown as text.
    void handleResponse(const AIProvider::AIResponse& response, bool wantsPlan);

    // Previews `plan` (the parsed planJson) through AIIntegrationService::previewProjectEdit ONCE,
    // when a message carrying a plan is created (a live answer or a history replay), and caches the
    // card's text in data. NOT in updateChatDisplay(), which reruns on every redraw and would build a
    // scratch graph and doc per plan each time. No-op when data.planJson is empty.
    void attachPlanPreview(MessageData& data, const juce::var& plan);

    // The card's Apply for messages[index]; false when nothing was applied.
    bool applyEditPlan(size_t index);

    // Card Undo / Apply again (AIChatComponentCardUndo.cpp): one new undo step, a three-way revert of the live project.
    CardUndoHooks cardUndoHooks(size_t index);
    void rememberApplied(MessageData& data, const ProjectEditResult& result);
    void refreshCardPhases(); // follows Cmd+Z / Shift+Cmd+Z, so a card reads what the project holds
    void dropCardSnapshots(); // a project was opened: the snapshots belong to the one they were taken in
    bool restoreCard(size_t index, bool putBack, bool keepMine);
    bool applyEditPlanAgain(size_t index); // no snapshots (a restored chat): the plan again, on top, renamed tracks
    void setPlanCardPhase(size_t index, std::optional<CardPhase> phase);
    std::shared_ptr<void> undoSettledHook_;

    // The card's Save as preset (AIChatComponentPresetSave.cpp): asks for a name, then writes the plan's patch part
    // as a preset file without touching the project. `done` gets the saved preset's name, or "" when the name was
    // cancelled or the save failed (a failure is also said in the chat).
    void savePlanAsPreset(const juce::String& planJson, std::function<void(const juce::String&)> done);

    // The edit plan a response carries, or a void var. A fenced ```json block is read first; with
    // no fence, the whole response when `wholeResponseIsJson` (a structured request). A JSON object
    // counts as a plan only when it carries a patch key or "timelineOps"; anything else stays text.
    // `prose` receives what the bubble should say: the response minus the plan's block.
    static juce::var extractEditPlan(const juce::String& response, bool wholeResponseIsJson, juce::String& prose);

    // This session's local conversation identity — minted lazily on the first successful
    // exchange (saveCurrentConversationLocally()), not at construction, so a session that never
    // sends a message never creates an empty history file. Also adopted by restoreConversation()
    // so that restoring an earlier conversation makes subsequent local (and, for a Pro restore,
    // cloud) saves continue appending to THAT conversation rather than starting a new one.
    juce::String currentLocalConversationId;
    juce::String currentLocalConversationCreatedAt;
    // What the open chat's saved record says beyond its messages, kept so every save writes it back: the title and who
    // chose it ("user" is never replaced by a derived name), the pin, and the project its song built.
    juce::String currentTitleSource = "auto";
    juce::String currentTitle; // empty = not named yet: the title then comes from the first request
    bool currentPinned = false;
    juce::String savedProjectName;
    juce::String savedProjectPath;

    // Testing hook storage for setLocalHistoryDirectoryForTesting()/setHistorySourcesForTesting().
    juce::File localHistoryDirOverride; // invalid File() = use LocalHistoryStore::getDefaultHistoryDirectory()
    std::unique_ptr<ConversationHistorySource> testLocalHistorySource;
    std::unique_ptr<ConversationHistorySource> testCloudHistorySource;
    std::unique_ptr<ConversationHistorySource> scriptedCloudHistory_;
    // A server list with this computer's song chats and the row overlay laid over it.
    std::vector<LocalConversationSummary> mergedCloudList(std::vector<LocalConversationSummary> list);
    // The row `id` of the list last shown; default-constructed when it has none.
    LocalConversationSummary listedRow(const juce::String& id) const;
    bool isOpenChat(const juce::String& rowId, const LocalConversationSummary& row) const;

    // Testing observation hooks for historyButtonClicked() — see didShowHistoryPopupForTesting().
    bool lastHistoryPopupShown = false;
    // Which backend the rows now in the list came from; read when a row is chosen, so a list that switches from local
    // to cloud rows (a Pro account's answer arriving) opens each chat from the right place.
    bool lastHistoryPopupWasCloud = false;
    std::vector<LocalConversationSummary> lastHistoryList;
    // The History list while it is open (null once it closes): a late cloud answer replaces its rows in place.
    juce::Component::SafePointer<juce::Component> openHistoryPicker;
    // The last cloud list a Pro account got: the next History click shows it at once while a fresh one loads.
    std::vector<LocalConversationSummary> cachedCloudHistory;
    bool hasCachedCloudHistory = false;
    // The list the History click built under test (no window opens there); null otherwise.
    std::unique_ptr<juce::Component> testHistoryList;

    // Syncs upsellButton's visibility, and historyButton's tooltip, to !isProPlan(snapshot)
    // (true whenever there is no AccountService at all — see upsellButton's member doc comment).
    // Called from setAccountService()'s onStateChanged handler and once at construction.
    void updateUpsellStrip();

    // Syncs downgradeStripLabel visibility/text to (signed in && !isProPlan &&
    // lastDeletionScheduledAt.isNotEmpty()). Called from historyButtonClicked()'s cloud callback —
    // NOT from onStateChanged, since the date it renders is only ever learned from an explicit
    // History click (see lastDeletionScheduledAt's doc comment).
    void updateDowngradeStrip();

    // Rebuilds `messages` from a flat (role, content) sequence — content still carries any
    // fenced ```json block unsplit, exactly like AIProvider::Message::content / a stored
    // LocalConversationMessage/AuthClient::ConversationMessage. Shared by the constructor's
    // aiService.getHistory() replay and restoreConversation()'s history-panel replay, so the two
    // can never drift.
    void replayMessagesFrom(const std::vector<std::pair<juce::String, juce::String>>& roleContentPairs);

    // Reconstructs `content` for one MessageData the same way replayMessagesFrom() expects to
    // consume it back (text, plus a re-fenced ```json block when planJson is non-empty).
    static juce::String reconstructMessageContent(const MessageData& data);

    // Removes the duration marker from `content` and returns the milliseconds it held, or -1 when it has none.
    static int takeDurationMarker(juce::String& content);

    // Builds this session's LocalConversation snapshot from `messages` and writes it via
    // LocalHistoryStore::save(), minting currentLocalConversationId/CreatedAt on first call. Called
    // once per successful exchange, right after the assistant turn is appended to `messages` (see
    // sendButtonClicked()) — deliberately NOT from AIIntegrationService::sendMessage()'s own
    // callback, which can run on a provider worker thread and doesn't have `messages` (the UI's
    // own copy, split into text/planJson) to hand.
    void saveCurrentConversationLocally();

    // First user message's text, trimmed/truncated — the title stored alongside a locally
    // saved conversation. Empty `messages` (shouldn't happen when this is called, but defensively)
    // yields "New Conversation" rather than an empty title, which would render as a blank row in
    // the history popup.
    juce::String deriveConversationTitle() const;

    // Naming and organising saved chats (AIChatComponentHistoryEdit.cpp).
    // A new, empty chat: auto name, unpinned, no project.
    void resetConversationMetadata();
    // Adopts a restored record's title, its source, pin and project, so the next save writes them back unchanged.
    void adoptConversationMetadata(const LocalConversation& conversation);
    // A song plan exists: it names the chat, unless the person already did.
    void noteSongPlanTitle(const juce::String& planTitle);
    // A song was built: records the open project's name (the plan's title when it has none) and its file, if saved.
    void noteSongBuilt(const juce::String& planTitle);
    // The History list's row menu. A Pro cloud row is changed in the local overlay only, never on the server. The open
    // chat's own record is updated too, so its next save keeps the change.
    void renameHistoryConversation(const juce::String& id, const juce::String& title);
    void pinHistoryConversation(const juce::String& id, bool pinned);
    void deleteHistoryConversation(const juce::String& id);
    // Shows the stored (or overlaid) list again in the open History list after one of the above.
    void reloadHistoryList();
    // A restored cloud chat takes the name and pin the person gave it here, when the overlay holds any.
    void adoptCloudOverlay(const juce::String& id);

    // The directory saveCurrentConversationLocally()/historyButtonClicked() read/write
    // through — localHistoryDirOverride when set (tests), else the real per-user location.
    juce::File resolveLocalHistoryDirectory() const;

    // History button handler. The list opens at once, never after a network wait: the LOCAL list when
    // !isProPlan(snapshot) or no AccountService/not signed in, and for a Pro account the last cloud list it got (else
    // the local one). When signed in, it ALSO fires a cloud listConversations() call in the background regardless of
    // plan — that call is the only source of a pending grace-period deletion date (see lastDeletionScheduledAt), and
    // when the plan IS Pro its result replaces the open list's rows when it lands. Never
    // called speculatively/on a timer — see ListConversationsResult's read-writes-on-read caveat in
    // docs/ai/history.md#server-side-conversation-history.
    void historyButtonClicked();

    // Builds a juce::PopupMenu from `list` (a "Clear my history" item plus one row per
    // conversation, titled with its readable updatedAt) and shows it. `isCloud` records which
    // backend to call get()/restore against when an item is picked.
    void showHistoryPopup(std::vector<LocalConversationSummary> list, bool isCloud);

    // Replaces the rows of the open History list with `list` (a Pro account's cloud answer arriving after the list
    // opened on local or cached rows). Does nothing once the list has closed.
    void refreshHistoryPopup(std::vector<LocalConversationSummary> list, bool isCloud);

    // Fetches the full conversation (from whichever backend showHistoryPopup() was built
    // against) and replays it into `messages` via replayMessagesFrom(). Also clears aiService's
    // own chatHistory (aiService.clearHistory()) and adopts `id` as currentLocalConversationId, so
    // subsequent exchanges in this session continue THIS conversation locally; for a cloud (Pro)
    // restore, also calls aiService.setConversationId(id) so the server continues the same thread.
    // Deliberately does NOT attempt to re-seed aiService's chatHistory with the restored turns
    // (there is no API for that — see docs/ai/history.md#restoring), so the
    // model has no memory of the restored conversation until new turns accumulate.
    void restoreConversation(const juce::String& id, bool isCloud);

    // "Clear my history" — shows an AlertWindow confirmation (mirrors ShortcutsSettingsTab's
    // "Reset to Defaults" pattern), then calls performClearHistory().
    void confirmAndClearHistory();

    // The actual delete, wired to the same backend historyButtonClicked() last populated the
    // popup from (local deleteAll() when !isProPlan, cloud deleteAllConversations() when Pro).
    void performClearHistory();

    // Returns the backend to use for this call — the test double from
    // setHistorySourcesForTesting() when one was installed, otherwise a freshly constructed real
    // implementation OWNED BY `fallbackStorage` (a unique_ptr living in the CALLER's stack frame).
    // Every ConversationHistorySource implementation here only touches its own state during the
    // synchronous portion of list()/get()/deleteAll() (CloudHistorySource copies what its
    // background thread needs before returning — see its class comment), so it's safe for
    // `fallbackStorage` to go out of scope immediately after that one call completes; nothing
    // holds onto the returned pointer past it.
    ConversationHistorySource* resolveLocalHistorySource(std::unique_ptr<ConversationHistorySource>& fallbackStorage);
    ConversationHistorySource* resolveCloudHistorySource(std::unique_ptr<ConversationHistorySource>& fallbackStorage);

#ifndef NDEBUG
    juce::TextEditor debugConsole;
    juce::TextButton toggleDebugButton;
    bool debugConsoleVisible = false;
    void logMessage(const juce::String& message) override;
    void flushDebugLog();

    juce::CriticalSection logLock;
    juce::StringArray pendingLogLines;
    std::atomic<bool> logFlushScheduled{false};

public:
    void appendDebugLog(const juce::String& msg);

private:
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AIChatComponent)
};

} // namespace synth
