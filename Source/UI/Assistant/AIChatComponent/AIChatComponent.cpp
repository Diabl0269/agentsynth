#include "AIChatComponent.h"
#include "AI/UpgradeUrl.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentKnowledgeParts.h"
#include "AIChatComponentPlanRetry.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "AIChatTitleBar.h"
#include "AddContextButton.h"
#include "Branding.h"
#include "ChatAtNames.h"
#include "ChatEmptyState.h"
#include "FollowUpRow.h"
#include "SpinnerDot.h"
#include "StudioGlow.h"
#include "ThinkingDots.h"
#include "UI/Assistant/AccountSignIn.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Layout/FocusRegionOutlineFade.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Theme/PanelEdge.h"
#include <cmath>

namespace synth {

// Concern: construction/destruction, the request cancel/timeout watchdog, the panel's own
// paint()/paintOverChildren(), and the small testing-hook formatters that don't warrant their
// own unit -- everything left over once the concerns below have their own files.

juce::Component* AIChatComponent::getWaitingSpinnerForTesting() const { return waitingSpinner; }

double AIChatComponent::waitingDotHalfCycleMs() { return SpinnerDot::halfCycleMs(); }

AIChatComponent::AIChatComponent(AIIntegrationService& service, juce::ApplicationProperties& props)
    : aiService(service)
    , appProperties(props) {
    outline_ = std::make_unique<synth::ui::FocusRegionOutlineFade>(*this);
    // Made before anything that lays the panel out.
    upsellButton = std::make_unique<synth::ui::TextLinkButton>("Upgrade to Pro", juce::Justification::centredLeft,
                                                               synth::ui::TextLinkRole::Link);
    upsellFade_ =
        std::make_unique<synth::ui::FadeVisibility>(std::initializer_list<juce::Component*>{upsellButton.get()});
    accountSignIn_ = std::make_unique<AccountSignIn>();
    setUpFollowUps(); // first: every redraw and layout below places the row
    cardReply_ = std::make_unique<CardReply>(*this);
    wordReplies_ = std::make_unique<WordReplies>(*this);
    selection_ = std::make_unique<SelectionChips>(*this);
    editVersions_ = std::make_unique<EditVersions>(*this);
    planRetry_ = std::make_unique<PlanRetry>(*this);
    agentAsks_ = std::make_unique<AgentAsks>(*this);
    knowledge_ = makeKnowledgeParts(*this);
    // Makes grabKeyboardFocus() on THIS component (the "aiPanel" focus region's root) succeed
    // deterministically rather than depending on JUCE's position-ordered descent into children
    // finding a focus-wanting one (see the identical comment in ModuleLibraryComponent's ctor).
    setWantsKeyboardFocus(true);

#ifdef NDEBUG
    juce::Logger::writeToLog("AIChatComponent initialized (Release)");
#else
    juce::Logger::writeToLog("AIChatComponent initialized (Debug)");

    // Add debug components first so tests that iterate children find main components last
    debugConsole.setMultiLine(true);
    debugConsole.setReadOnly(true);
    debugConsole.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain));
    debugConsole.setTitle("Debug log");
    debugConsole.setVisible(false);
    addChildComponent(debugConsole);

    toggleDebugButton.setButtonText("Debug");
    toggleDebugButton.setTooltip("Show or hide the debug log");
    toggleDebugButton.onClick = [this]() {
        debugConsoleVisible = !debugConsoleVisible;
        debugConsole.setVisible(debugConsoleVisible);
        resized();
    };
    addAndMakeVisible(toggleDebugButton);
    juce::Logger::setCurrentLogger(this);
#endif

    addAndMakeVisible(viewport);
    viewport.setScrollBarsShown(true, false);
    viewport.setViewedComponent(&messageList);
    viewport.onViewMoved = [this] { maybeLoadOlderMessages(); };

    addAndMakeVisible(inputField);
    inputField.setMultiLine(true, true);
    inputField.setReturnKeyStartsNewLine(false); // Enter sends; Shift+Enter is a new line (InputKeys)
    inputField.setScrollbarsShown(true);
    applyInputIndents();
    inputField.onReturnKey = [this]() { sendButtonClicked(); };
    // Belt and braces for Escape: keyPressed() catches the bubbled press, but a TextEditor with an
    // onEscapeKey handler consumes it before it can bubble, so the two must agree.
    // Escape cancels a request in flight, otherwise it is how focus leaves the box.
    inputField.onEscapeKey = [this]() {
        if (wordReplies_->closeBox() || cardReply_->drop()) // the box or a quote showing: this Escape is theirs
            return;
        isWaitingForResponse ? handleUserCancel() : grabKeyboardFocus();
    };
    inputField.addListener(this);
    inputField.setTitle("Message to the AI assistant");
    inputField.setTooltip("Type a message and press Enter or Send (Shift+Enter for a new line, @ for a name)");

    addAndMakeVisible(sendButton);
    sendButton.setButtonText("Send");
    sendButton.onClick = [this]() { sendButtonClicked(); };
    sendButton.setTooltip("Send your message (Enter)");

    // Cancel button — hidden until a request is in flight.
    cancelButton.setButtonText("Cancel");
    cancelButton.onClick = [this]() { handleUserCancel(); };
    cancelButton.setTooltip("Stop waiting for the answer");
    cancelButton.setVisible(false);
    addChildComponent(cancelButton);

    // Tab order: the input, Send (or Cancel, in the same slot), then the message list and the
    // cards inside it in message order; the rest of the chrome follows by position. Explicit
    // orders sort ahead of position, so the input row comes first although it sits at the bottom.
    selection_->addContext->setExplicitFocusOrder(1);
    inputField.setExplicitFocusOrder(2);
    sendButton.setExplicitFocusOrder(3);
    cancelButton.setExplicitFocusOrder(4);
    viewport.setExplicitFocusOrder(5);

    // Spinner dot — 8×8 ellipse, hidden (a new component is not visible) until waiting.
    spinnerDot = std::make_unique<SpinnerDot>();
    spinnerFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{spinnerDot.get()});
    spinnerDot->setSize(8, 8);
    addChildComponent(*spinnerDot);

    setUpTitleBar();
    setUpEmptyState();
    setUpKnowledge();

    addAndMakeVisible(modelPicker);
    modelPicker.setTitle("AI model");
    modelPicker.setTooltip("Pick which AI model answers");
    modelPicker.onChange = [this]() {
        juce::String model = modelPicker.getText();
        aiService.setModel(model);
        appProperties.getUserSettings()->setValue("aiModel", model);
        appProperties.getUserSettings()->saveIfNeeded();
    };

    // Starts visible: "not Pro" is already true with no account. updateUpsellStrip() sets the real state.
    addChildComponent(*upsellButton);
    upsellButton->setComponentID("aiUpgradeLink");
    upsellButton->useUpgradeHue();
    upsellButton->setTitle("Upgrade to Pro");
    upsellButton->setWantsKeyboardFocus(true);
    upsellButton->setTooltip(
        "See the Pro plan: more hosted AI requests and cloud backup of your chat history. Hosted AI is in early "
        "access and improves with every update.");
    applyChatColours();
    upsellButton->onClick = [this] { openUpgradePage(); };

    // A fade frame changes a row's height, so the stack lays out again; the spinner keeps pulsing until
    // its fade-out has ended.
    for (auto* fade : {&modelFade_, upsellFade_.get(), &downgradeFade_})
        fade->onFrame = [this] { resized(); };
    spinnerFade_->onHidden = [this] { spinnerDot->stopPulse(vblankUpdater); };

    // Downgrade notice — invisible until historyButtonClicked() learns a real grace-period
    // deletion date (see lastDeletionScheduledAt's doc comment); never shown speculatively.
    addChildComponent(downgradeStripLabel);
    downgradeStripLabel.setJustificationType(juce::Justification::centredLeft);
    downgradeStripLabel.setMinimumHorizontalScale(1.0f);
    downgradeStripLabel.setFont(juce::Font(11.0f));

    // Restore the persisted request timeout (falls back to kDefaultRequestTimeoutMs when unset)
    // and push it into aiService immediately, so the active provider is in sync from app startup
    // rather than only once Settings is opened — see AIProvider::setRequestTimeoutMs()'s and
    // AIIntegrationService::setProvider()'s doc comments for why a value has to be pushed even
    // when nothing has changed it yet.
    // getUserSettings() can be null here: a composing owner (MainComponent) constructs this as a
    // member before calling appProperties.setStorageParameters() in its own constructor body (see
    // that class's ORDERING CONTRACT comment on aiChatComponent's declaration) — in that case this
    // falls back to the default, and MainComponent re-reads the real value once its properties file
    // is actually open.
    if (auto* settings = appProperties.getUserSettings())
        requestTimeoutMs = settings->getIntValue("aiRequestTimeoutMs", kDefaultRequestTimeoutMs);
    aiService.setRequestTimeoutMs(requestTimeoutMs);

    refreshModels();
    updateUpsellStrip();

    // Populate history from aiService's own in-memory record (its lifetime spans app restarts
    // within the same session but not across them — see replayMessagesFrom()'s doc comment for why
    // this is shared with restoreConversation()'s history-panel replay).
    {
        std::vector<std::pair<juce::String, juce::String>> pairs;
        for (const auto& msg : aiService.getHistory())
            pairs.push_back({msg.role, msg.content});
        replayMessagesFrom(pairs);
    }

    updateChatDisplay();
    attachPaneKeys();
}

bool AIChatComponent::useScriptedProviderForTesting(std::unique_ptr<AIProvider> provider) {
    if (!AccountService::isTestAccountAllowed())
        return false;
    aiService.setProvider(std::move(provider));
    signInStarter = [] {};
    refreshModels();
    return true;
}

synth::ui::PaneKeys& AIChatComponent::getPaneKeysForTest() noexcept { return *paneKeys_; }

// Opens the Pro checkout (via urlOpener) with the signed-in account's email prefilled, so the Polar
// purchase matches the account that should become Pro. Shared by both Upgrade to Pro buttons.
void AIChatComponent::openUpgradePage() {
    // No AccountService (tests, or before MainComponent attaches one) or a signed-out/emailless
    // snapshot gives an empty email, which buildUpgradeUrl() turns into the bare checkout link.
    const juce::String email = accountServicePtr != nullptr ? accountServicePtr->getSnapshot().email : juce::String();
    urlOpener(buildUpgradeUrl(email));
    // The purchase happens in the browser; pick the new plan up as soon as the webhook lands.
    entitlementWatcher.startWatchingForUpgrade();
}

AIChatComponent::~AIChatComponent() {
    knowledge_->slot.close();
    knowledge_->store.removeChangeListener(knowledge_->listener.get());
    aiService.setKnowledgeSource({}); // the source reads this component's store
    inputField.removeKeyListener(&inputKeys_);
    // Deregister from the AccountService (it may outlive this component), so a later notification
    // can't copy a callback that captures this half-destroyed object. The SafePointer inside each
    // lambda is what makes a call already queued at teardown safe.
    if (accountServicePtr != nullptr) {
        accountServicePtr->removeStateListener(stateListenerId);
        accountServicePtr->removeAccessTokenListener(tokenListenerId);
        aiService.setAuthRefresher({}); // the refresher holds the raw AccountService pointer
    }

    stopTimer();
    // Stop any running pulse animation before members are destroyed.
    spinnerDot->stopPulse(vblankUpdater);
    inputGrowAnim_.stop(vblankUpdater);

    // Free the conversation's bubbles. `messageList` is a plain juce::Component, and both kinds of
    // child it holds are raw-`new`ed by updateChatDisplay() — the MessageBubbles and, while a request
    // is in flight, waitingStatusLabel. addAndMakeVisible does NOT take ownership, and
    // juce::Component's destructor only *removes* its children, it never deletes them, so the ONE
    // thing that frees them is updateChatDisplay()'s own deleteAllChildren() on the next redraw.
    // Without this, the last batch — whatever was on screen at teardown — outlived the component, in
    // the app as well as in tests. Same two lines updateChatDisplay() opens with, in the same order:
    // the non-owning waitingStatusLabel pointer has to be dropped BEFORE the object behind it goes.
    dropWaitingRow();
    messageList.removeChildComponent(followUps_.get()); // owned by followUps_, not the list
    messageList.deleteAllChildren();

#ifndef NDEBUG
    juce::Logger::setCurrentLogger(nullptr);
#endif
}

void AIChatComponent::setAccountService(AccountService* service) {
    if (accountServicePtr != nullptr) {
        accountServicePtr->removeStateListener(stateListenerId);
        accountServicePtr->removeAccessTokenListener(tokenListenerId);
        aiService.setAuthRefresher({});
    }
    accountServicePtr = service;
    accountSignIn_->setAccountService(service);
    lastAuthState_ = service != nullptr ? service->getSnapshot().state : AccountState::SignedOut;
    pushUsageToTitleBar();
    updateUpsellStrip();
    updateDowngradeStrip();

    if (service == nullptr)
        return;

    // SafePointer guard: AccountService::publishSnapshot()/setAccessTokenFromWorker() copy the
    // std::function out before dispatching it via MessageManager::callAsync(), so deregistering
    // in ~AIChatComponent() alone cannot stop a call already queued at teardown time —
    // this is what actually makes such a call safe.
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    stateListenerId = service->addStateListener([safeThis] {
        if (auto* self = safeThis.getComponent()) {
            self->accountSignIn_->refresh();
            self->pushUsageToTitleBar();
            self->accountChanged();
            self->updateUpsellStrip();
            // NOT self->updateDowngradeStrip() here — the date it renders is only ever learned
            // from an explicit History-button click (see lastDeletionScheduledAt's doc comment),
            // so a plan/sign-in change alone must not resurrect a stale one. updateDowngradeStrip()
            // is still worth calling: if the account just signed out or went Pro again, its own
            // gate (signedIn && !pro) already hides the strip even with a stale cached date.
            self->updateDowngradeStrip();
            // A cloud list belongs to the account that fetched it: a sign-out or a switch drops it.
            if (self->accountServicePtr == nullptr ||
                self->accountServicePtr->getSnapshot().state != AccountState::SignedIn) {
                self->hasCachedCloudHistory = false;
                self->cachedCloudHistory.clear();
            }
        }
    });
    // A request answered 401 asks the account for a new token (one refresh shared by every request that fails together,
    // docs/ai/accounts.md#expiry-and-refresh). `service` outlives this component (declared before it in MainComponent)
    // and the refresher is cleared above before the pointer changes or the component goes.
    aiService.setAuthRefresher([service](const juce::String& rejected) {
        const auto refreshed = service->refreshAccessToken(rejected);
        return refreshed.outcome == AccountService::RefreshOutcome::Refreshed ? refreshed.accessToken : juce::String();
    });
    tokenListenerId = service->addAccessTokenListener([safeThis](juce::String token) {
        if (auto* self = safeThis.getComponent())
            self->aiService.setAuthToken(token);
    });
}

void AIChatComponent::timerCallback() {
    if (!isWaitingForResponse)
        return;

    // A song build shows its own card and clock and runs as long as the server keeps it alive (its pings); the
    // one-answer timeout below does not apply to it.
    if (songBuildIndex >= 0) {
        refreshSongBubble((size_t)songBuildIndex);
        return;
    }

    const int elapsed = (int)(juce::Time::getMillisecondCounter() - requestStartMs);
    if (elapsed < requestTimeoutMs) {
        refreshWaitingStatusLabel();
        return;
    }

    // Request has timed out.
    cancelRequest();
    agentAsks_->failed("No answer from Agent Synth's AI after " + juce::String(requestTimeoutMs / 1000) + " s.");
    recordFailure(activeTurn_, "The request timed out.");
    takeRetriedNotice();
    AIProvider::AIError error;
    error.kind = AIProvider::AIErrorKind::Timeout;
    auto notice = noticeFor(error); // never null for a timeout, whatever the provider
    notice->reason = "No answer after " + juce::String(requestTimeoutMs / 1000) + " s";
    notice->resendText = lastRequestText_;
    notice->resendReplyId = cardReply_->anchorId();
    notice->resendWords = wordReplies_->snapshot();
    notice->resendSelection = selection_->snapshot();
    pushNotice(std::move(notice), elapsed);
    updateChatDisplay();
    inputField.grabKeyboardFocus();
    focusNewestRetry();
}

void AIChatComponent::dropWaitingRow() {
    waitingFade_.reset();
    if (waitingSpinner != nullptr)
        waitingSpinner->stopPulse(vblankUpdater);
    waitingSpinner = nullptr;
    waitingStatusLabel = nullptr;
}

void AIChatComponent::refreshWaitingStatusLabel() {
    if (waitingStatusLabel == nullptr || !isWaitingForResponse)
        return;

    const int elapsed = (int)(juce::Time::getMillisecondCounter() - requestStartMs);
    const auto line = juce::String(planRetry_->isRetry() ? "Trying again with the reason... " : "AI is thinking... ") +
                      formatResponseTime(elapsed);
    waitingStatusLabel->setText(line, juce::dontSendNotification);
    // A label's own text is not its accessible name: without a title a screen reader (and the test mode's control
    // list) never meets the line. The title follows the text so the elapsed time reads too.
    waitingStatusLabel->setTitle(line);
}

void AIChatComponent::attachPaneKeys() {
    sendButton.setComponentID("aiSendButton");
    cancelButton.setComponentID("aiCancelButton");
    knowledge_->songSwitch.setComponentID("aiKnowledgeSongSwitch");
    paneKeys_ = std::make_unique<synth::ui::PaneKeys>(*this);
    // Up and Down follow child order, so put the children in reading order (top to bottom, then left to right): none of
    // them overlaps another, so the order they are drawn in does not show.
    // One exception: a new chat's starters follow the message box, so Down from it reaches them and then Send.
    for (juce::Component* child : std::initializer_list<juce::Component*>{
             &titleBar->newChatButton(), &titleBar->historyButton(), &titleBar->knowledgeButton(),
             &titleBar->exportButton(), upsellButton.get(), &knowledge_->songSwitch, &viewport, &modelPicker,
             selection_->chipRow.get(), selection_->addContext.get(), &inputField, emptyState.get(), &sendButton})
        child->toFront(false);
    // Up/Down step through the controls and Escape returns to the panel. The message box has its own listener so its
    // Escape keeps cancelling a request. A reply's Upgrade to Pro shows later; their keys bubble to
    // keyPressed().
    inputField.addKeyListener(&inputKeys_);
    // The reply strip's x is left out: its Escape drops the quote (AIChatComponent::keyPressed), not the pane's.
    for (auto* stop : synth::ui::focusableDescendants(*this))
        if (stop != &inputField && !cardReply_->strip->isParentOf(stop))
            paneKeys_->attach(*stop);
    paneKeys_->attach(*upsellButton);
    paneKeys_->attach(cancelButton);
}

bool AIChatComponent::InputKeys::keyPressed(const juce::KeyPress& key, juce::Component*) {
    if (owner.selection_->atNames->handleKey(key)) // the @ list, when it shows, has the keys first
        return true;
    // The title bar's keys work from the message box too (a text field would otherwise take the chord).
    if (owner.handleTitleBarShortcut(key))
        return true;
    // Up in an empty box edits the last message sent (a rebindable key); with text in it Up steps as below.
    if (owner.inputField.isEmpty() && !owner.inputField.isReadOnly() &&
        owner.titleBar->keyMatches(AIChatTitleBar::kEditLastAction, key) && owner.editVersions_->beginEditLast())
        return true;
    // Shift+Enter is a new line; plain Enter stays "send" (the editor's onReturnKey).
    if (key.isKeyCode(juce::KeyPress::returnKey) && key.getModifiers().isShiftDown() &&
        !key.getModifiers().isCommandDown() && !key.getModifiers().isAltDown()) {
        if (owner.inputField.isReadOnly())
            return true;
        owner.inputField.insertTextAtCaret("\n");
        return true;
    }
    if (const int step = synth::ui::optionStepDirection(key, &owner.inputField); step != 0)
        return synth::ui::stepFocusWithin(owner, step, &owner.inputField);
    // Shift+Tab goes to the chips while there are any; the app would otherwise take it to the next panel over.
    if (key == juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0) &&
        owner.selection_->chipRow->focusChip(0))
        return true;
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    // Once the text spans several lines, Up and Down move the caret between them instead.
    if (owner.inputRowHeightForText() > kInputRowMinHeight)
        return false;
    if (key.isKeyCode(juce::KeyPress::downKey))
        return synth::ui::stepFocusWithin(owner, +1, &owner.inputField);
    if (key.isKeyCode(juce::KeyPress::upKey))
        return synth::ui::stepFocusWithin(owner, -1, &owner.inputField);
    return false;
}

bool AIChatComponent::keyPressed(const juce::KeyPress& key) {
    if (handleTitleBarShortcut(key))
        return true;
    if (key == juce::KeyPress::escapeKey && editVersions_->cancel()) // an open editor or question closes first
        return true;
    // With a reply quote showing, Escape drops it first: it neither cancels the request nor leaves the panel.
    if (key == juce::KeyPress::escapeKey && (wordReplies_->closeBox() || cardReply_->drop()))
        return true;

    // Escape only means "cancel" while something is actually in flight; otherwise let it through
    // so it keeps whatever meaning the enclosing window gives it (closing a panel).
    if (key == juce::KeyPress::escapeKey && isWaitingForResponse) {
        handleUserCancel();
        return true;
    }

    if (synth::ui::optionStepPane(*this, key))
        return true;
    // Up and Down step through the panel's controls (FocusStepWithin.h). Controls that exist only sometimes (the
    // reply's Upgrade to Pro) are not attached to paneKeys_, so their keys bubble here.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const bool inside = focused != nullptr && focused != this && isParentOf(focused);
    if (!key.getModifiers().isAnyModifierKeyDown()) {
        if (key.isKeyCode(juce::KeyPress::downKey))
            return synth::ui::stepFocusWithin(*this, +1, inside ? focused : nullptr);
        if (key.isKeyCode(juce::KeyPress::upKey))
            return synth::ui::stepFocusWithin(*this, -1, inside ? focused : nullptr);
        if (key == juce::KeyPress::escapeKey && inside) {
            grabKeyboardFocus();
            return true;
        }
    }

    return juce::Component::keyPressed(key);
}

void AIChatComponent::handleUserCancel() {
    agentAsks_->cancelled();
    if (songBuildIndex >= 0) {
        cancelSongBuild();
        return;
    }
    const int elapsed = (int)(juce::Time::getMillisecondCounter() - requestStartMs);
    cancelRequest();
    for (auto& m : messages)
        if (m.notice)
            m.notice->busy = false;
    recordFailure(activeTurn_, "Cancelled.");
    messages.push_back({"assistant", "Cancelled.", ""});
    messages.back().responseMs = elapsed;
    updateChatDisplay();
    inputField.grabKeyboardFocus();
}

void AIChatComponent::cancelRequest() {
    // Actually abandon the request rather than just hiding the UI for it. Until this call existed
    // the HTTP request ran to completion — billed on a metered backend, and (because
    // OllamaProvider drains its queue serially) blocking the next message the user sent. Cleared
    // first so a provider that completes the cancellation synchronously and re-enters here cannot
    // cancel the same id twice.
    const auto cancelling = activeRequestId;
    activeRequestId = {};
    songBuildIndex = -1;
    if (cancelling.value != 0)
        aiService.cancelRequest(cancelling);

    // Stop the live thinking-status / timeout timer.
    stopTimer();

    // Fade the spinner out (it pulses until it has gone) and hide the cancel button; a fade that
    // lands at once (off screen) stops the pulse here.
    spinnerFade_->setShown(false);
    if (!spinnerFade_->isFading())
        spinnerDot->stopPulse(vblankUpdater);

    // Restore normal input state.
    cancelFade_.setShown(false);
    sendButton.setVisible(true);
    sendButton.setEnabled(!projectLoading_);
    inputField.setReadOnly(false);
    dropWaitingRow();
    setWaiting(false);
}

void AIChatComponent::setWaiting(bool waiting) {
    const bool changed = isWaitingForResponse != waiting;
    isWaitingForResponse = waiting;
    if (!waiting)
        waitingRowShown_ = false;
    if (changed && onWaitingChanged)
        onWaitingChanged(waiting);
}

// What a request in flight shows: the busy state, Cancel in Send's place, a read-only field and the status timer (which
// also enforces the request timeout).
void AIChatComponent::beginWaiting() {
    setWaiting(true);
    requestStartMs = juce::Time::getMillisecondCounter();
    updateChatDisplay();
    sendButton.setEnabled(false);
    inputField.setReadOnly(true);
    sendButton.setVisible(false);
    cancelFade_.setShown(true);
    spinnerFade_->setShown(true);
    spinnerDot->startPulse(vblankUpdater);
    startTimer(kWaitingStatusIntervalMs);
}

void AIChatComponent::applyChatColours() {
    const auto p = synth::ui::chatPaletteFor(*this);
    inputField.setTextToShowWhenEmpty(inputHint(), p.mutedText);
    // Text already typed keeps the colour it was typed in unless told. false: true would pin that colour on the
    // field, and it would stop following the theme.
    inputField.applyColourToAllText(inputField.findColour(juce::TextEditor::textColourId), false);
    cancelButton.setColour(juce::TextButton::buttonColourId, p.cancelFill);
    cancelButton.setColour(juce::TextButton::textColourOffId, p.cancelText);
#ifndef NDEBUG
    debugConsole.setColour(juce::TextEditor::backgroundColourId, p.debugBackground);
    debugConsole.setColour(juce::TextEditor::textColourId, p.debugText);
#endif
    if (waitingStatusLabel != nullptr)
        waitingStatusLabel->setColour(juce::Label::textColourId, p.mutedText);
    repaint();
}

// A theme switch swaps the look and feel; the colours set on the panel's own controls follow it (the bubbles read
// the palette each paint, and re-skin their Upgrade button themselves).
void AIChatComponent::lookAndFeelChanged() { applyChatColours(); }

void AIChatComponent::paint(juce::Graphics& g) {
    g.fillAll(synth::ui::chatPaletteFor(*this).panelFill);
    // The Studio glow's line under the title bar, in the gap between it and the first message.
    if (titleBar != nullptr)
        synth::ui::studioglow::paintTitleLine(g, titleLineBounds().toFloat(), synth::theme::themeOf(*this));
}

juce::Rectangle<int> AIChatComponent::titleLineBounds() const {
    const int y = titleBar != nullptr ? titleBar->getBottom() + 2 : 0;
    return {10, y, juce::jmax(0, getWidth() - 20), 2};
}

// Focus-region outline (Source/UI/Layout/FocusRegion.h) -- see the paintOverChildren declaration's
// comment in the header for why this can't just be tacked onto the end of paint() above.
void AIChatComponent::paintOverChildren(juce::Graphics& g) {
    // The edge shared with the canvas and the bottom panel, over the children so no row covers it.
    g.setColour(synth::theme::panelEdgeColour(synth::theme::themeOf(*this).colors));
    g.fillRect(0, 0, 1, getHeight());
    outline_->paint(g);
}

juce::String AIChatComponent::formatResponseTime(int ms) {
    if (ms < 0)
        ms = 0;

    if (ms < 1000)
        return juce::String(ms) + "ms";

    if (ms < 60000) {
        const double seconds = (double)ms / 1000.0;
        return juce::String(seconds, 1) + "s";
    }

    const int totalSeconds = ms / 1000;
    const int minutes = totalSeconds / 60;
    const int seconds = totalSeconds % 60;
    return juce::String(minutes) + "m " + juce::String(seconds) + "s";
}

// Measured with a juce::GlyphArrangement (the wrapping drawFittedText()/drawLabel() use) and rounded up, so a box that
// lands exactly on a line boundary gets the extra line rather than one short: a fixed single-line height clipped the
// "Preview unavailable..." status line and truncated the downgrade notice.
int AIChatComponent::computeWrappedTextHeight(const juce::Font& font, const juce::String& text, int width) {
    if (text.isEmpty())
        return (int)std::ceil(font.getHeight());

    juce::GlyphArrangement ga;
    ga.addJustifiedText(font, text, 0.0f, 0.0f, (float)juce::jmax(20, width), juce::Justification::left);
    const int wrapped = (int)std::ceil(ga.getBoundingBox(0, -1, true).getHeight());
    // +2px slack for the line-boundary rounding case described in the header doc comment.
    return juce::jmax((int)std::ceil(font.getHeight()), wrapped) + 2;
}

int AIChatComponent::getLastAssistantResponseMs() const {
    for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
        if (it->role == "assistant")
            return it->responseMs;
    }
    return -1;
}

juce::String AIChatComponent::getWaitingStatusText() const {
    return waitingStatusLabel != nullptr ? waitingStatusLabel->getText() : juce::String();
}

#ifndef NDEBUG
void AIChatComponent::appendDebugLog(const juce::String& msg) {
    {
        const juce::ScopedLock sl(logLock);
        pendingLogLines.add(msg);
    }
    bool expected = false;
    if (logFlushScheduled.compare_exchange_strong(expected, true)) {
        juce::Component::SafePointer<AIChatComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis]() {
            if (auto* self = safeThis.getComponent())
                self->flushDebugLog();
        });
    }
}

void AIChatComponent::flushDebugLog() {
    logFlushScheduled.store(false);

    juce::StringArray batch;
    {
        const juce::ScopedLock sl(logLock);
        batch.swapWith(pendingLogLines);
    }

    if (batch.isEmpty())
        return;

    debugConsole.moveCaretToEnd();
    debugConsole.insertTextAtCaret(batch.joinIntoString("\n") + "\n");

    const int maxChars = 8000;
    auto txt = debugConsole.getText();
    if (txt.length() > maxChars) {
        debugConsole.setText(txt.substring(txt.length() - maxChars), juce::dontSendNotification);
        debugConsole.moveCaretToEnd();
    }
}

void AIChatComponent::logMessage(const juce::String& message) { appendDebugLog(message); }
#endif

// The one retry of a refused hosted plan (AIChatComponentPlanRetry.h): asking again, with the reason.
void AIChatComponent::PlanRetry::beginRequest() {
    eligible_ = false;
    retrying_ = false;
    reason_ = {};
}

juce::String AIChatComponent::PlanRetry::modelText(const juce::String& text, bool projectPlan) {
    eligible_ = projectPlan && chat.aiService.isCurrentProviderHosted();
    if (!retrying_)
        return text;
    return text + "\n\n[Your previous plan could not be applied: " + reason_ +
           ". Send a corrected plan that applies to this project.]";
}

std::optional<juce::String> AIChatComponent::PlanRetry::reasonToRetry(const MessageData& answer,
                                                                      const juce::var& plan) const {
    if (!eligible_ || retrying_ || answer.planJson.isEmpty() || answer.planOk || isSongShapedPlan(plan))
        return std::nullopt;
    // attachPlanPreview already ran the preview: its first line carries the engine's reason after a fixed lead-in.
    const auto line = answer.planPreviewLines.isEmpty() ? juce::String() : answer.planPreviewLines[0];
    return line.fromFirstOccurrenceOf(": ", false, false);
}

void AIChatComponent::PlanRetry::retry(size_t turn, const juce::String& reason) {
    retrying_ = true;
    reason_ = reason.trim();
    while (reason_.endsWithChar('.'))
        reason_ = reason_.dropLastCharacters(1); // the sentence around it supplies the full stop
    chat.activeTurn_ = turn;
    chat.beginWaiting();
    chat.dispatchRequest(chat.lastRequestText_, true, true);
}

} // namespace synth
