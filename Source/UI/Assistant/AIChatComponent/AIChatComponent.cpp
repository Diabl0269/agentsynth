#include "AIChatComponent.h"
#include "AI/UpgradeUrl.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentKnowledgeParts.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "AIChatTitleBar.h"
#include "Branding.h"
#include "ChatEmptyState.h"
#include "FollowUpRow.h"
#include "SpinnerDot.h"
#include "StudioGlow.h"
#include "ThinkingDots.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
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
    setUpFollowUps(); // first: every redraw and layout below places the row
    cardReply_ = std::make_unique<CardReply>(*this);
    wordReplies_ = std::make_unique<WordReplies>(*this);
    selection_ = std::make_unique<SelectionChips>(*this);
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

    // addChildComponent (NOT addAndMakeVisible): AccountRow starts invisible and stays that way
    // until setAccountService() attaches a real AccountService — addAndMakeVisible would force
    // it visible here and immediately override that default. Visibility from then on is
    // controlled entirely by AccountRow's own internal state, not by this component hiding it,
    // so it plays correctly with AIChatComponent's own top-level setVisible() calls from
    // MainComponent.
    addChildComponent(accountRow);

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
    inputField.setTooltip("Type a message and press Enter or Send (Shift+Enter for a new line)");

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
    inputField.setExplicitFocusOrder(1);
    sendButton.setExplicitFocusOrder(2);
    cancelButton.setExplicitFocusOrder(3);
    viewport.setExplicitFocusOrder(4);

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

    // Starts invisible (same contract as accountRow) — updateHostedModeNotice(), called
    // from refreshModels() below, sets its real visibility once a provider is known.
    addChildComponent(hostedModeNotice);
    hostedModeNotice.setJustificationType(juce::Justification::centredLeft);
    hostedModeNotice.setMinimumHorizontalScale(1.0f);
    hostedModeNotice.setFont(juce::Font(11.0f));
    hostedModeNotice.setText("Hosted mode sends your prompt and current patch to Agent Synth's servers.",
                             juce::dontSendNotification);
    // Tooltip repeats the (possibly ellipsis-truncated) label text in full rather than describing
    // the other mode — hovering a cut-off label should always reveal what it already started
    // saying, never switch topic to something else.
    hostedModeNotice.setTooltip(
        "Hosted mode sends your prompt and current patch to Agent Synth's servers for processing. See " +
        juce::String(synth::branding::kWebsiteUrl) + "/privacy for details.");

    // Upsell strip. Starts visible (see the member doc comment for why this diverges from
    // accountRow/hostedModeNotice's invisible-until-known default) — updateUpsellStrip()
    // below sets its real state, and historyButton's tooltip, from whatever AccountSnapshot is
    // available at this point (none, at construction).
    addChildComponent(upsellButton);
    upsellButton.setButtonText("Upgrade to Pro");
    upsellButton.setTooltip(
        "See the Pro plan: more hosted AI requests and cloud backup of your chat history. Hosted AI is in early "
        "access and improves with every update.");
    applyChatColours();
    upsellButton.onClick = [this] { openUpgradePage(); };

    // A fade frame changes a banner's height, so the stack lays out again; the spinner keeps pulsing until
    // its fade-out has ended.
    for (auto* fade : {&hostedNoticeFade_, &upsellFade_, &downgradeFade_})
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
    lastAuthState_ = service != nullptr ? service->getSnapshot().state : AccountState::SignedOut;
    accountRow.setAccountService(service);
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
            self->accountRow.refresh();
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
    recordFailure(activeTurn_, "The request timed out.");
    takeRetriedNotice();
    AIProvider::AIError error;
    error.kind = AIProvider::AIErrorKind::Timeout;
    if (auto notice = noticeFor(error)) {
        notice->reason = "No answer after " + juce::String(requestTimeoutMs / 1000) + " s";
        notice->resendText = lastRequestText_;
        notice->resendReplyId = cardReply_->anchorId();
        notice->resendWords = wordReplies_->snapshot();
        notice->resendSelection = selection_->snapshot();
        pushNotice(std::move(notice), elapsed);
    } else {
        messages.push_back({"assistant",
                            "Error: Request timed out after " + juce::String(requestTimeoutMs / 60000) + " minutes.",
                            ""});
        messages.back().responseMs = elapsed;
    }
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
    const auto line = "AI is thinking... " + formatResponseTime(elapsed);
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
             &titleBar->exportButton(), &knowledge_->songSwitch, &viewport, &accountRow, &upsellButton, &modelPicker,
             &inputField, emptyState.get(), &sendButton})
        child->toFront(false);
    // Up/Down step through the controls and Escape returns to the panel. The message box has its own listener so its
    // Escape keeps cancelling a request. Sign in and a reply's Upgrade to Pro show later; their keys bubble to
    // keyPressed().
    inputField.addKeyListener(&inputKeys_);
    // The reply strip's x is left out: its Escape drops the quote (AIChatComponent::keyPressed), not the pane's.
    for (auto* stop : synth::ui::focusableDescendants(*this))
        if (stop != &inputField && !cardReply_->strip->isParentOf(stop))
            paneKeys_->attach(*stop);
    paneKeys_->attach(upsellButton);
    paneKeys_->attach(cancelButton);
}

bool AIChatComponent::InputKeys::keyPressed(const juce::KeyPress& key, juce::Component*) {
    // The title bar's keys work from the message box too (a text field would otherwise take the chord).
    if (owner.handleTitleBarShortcut(key))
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
    // account row's Sign in, a reply's Upgrade to Pro) are not attached to paneKeys_, so their keys bubble here.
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

void AIChatComponent::applyChatColours() {
    const auto p = synth::ui::chatPaletteFor(*this);
    inputField.setTextToShowWhenEmpty(inputHint(), p.mutedText);
    // Text already typed keeps the colour it was typed in unless told. false: true would pin that colour on the
    // field, and it would stop following the theme.
    inputField.applyColourToAllText(inputField.findColour(juce::TextEditor::textColourId), false);
    cancelButton.setColour(juce::TextButton::buttonColourId, p.cancelFill);
    cancelButton.setColour(juce::TextButton::textColourOffId, p.cancelText);
    upsellButton.setColour(juce::TextButton::buttonColourId, p.upgradeFill);
    upsellButton.setColour(juce::TextButton::textColourOffId, p.upgradeText);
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
void AIChatComponent::paintOverChildren(juce::Graphics& g) { synth::ui::paintFocusRegionOutline(*this, g); }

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

} // namespace synth
