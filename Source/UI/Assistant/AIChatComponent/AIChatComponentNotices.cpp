#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/AccountUsage.h"
#include "AIChatComponent.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditWatch.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentSteer.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "Branding.h"
#include "ChatCrossFade.h"
#include "ChatQuestion.h"
#include "UI/Assistant/AccountSignIn.h"
#include <algorithm>

namespace synth {

// Concern: the notices (docs/ai/chat-component.md, Notices) -- which failure gets which, what their buttons do, what a
// sign-in or sign-out clears and sends, and the signed-out gate in front of a song request, a question and a Build.

namespace {

using Kind = ChatNotice::Kind;

const char* const kQuestionWaitsReason = "Your question waits here and is sent once you are signed in.";

// The failed notice's small line: what happened, without the server's address.
juce::String plainReason(const AIProvider::AIError& error) {
    if (error.httpStatus > 0)
        return "The server answered with error " + juce::String(error.httpStatus);
    if (error.kind == AIProvider::AIErrorKind::Timeout)
        return "No answer in time";
    return "No connection to the server";
}

} // namespace

bool AIChatComponent::needsSignIn() const {
    return accountServicePtr != nullptr && aiService.isCurrentProviderHosted() &&
           accountServicePtr->getSnapshot().state != AccountState::SignedIn;
}

void AIChatComponent::startSignIn() {
    if (signInStarter)
        signInStarter();
    else
        accountSignIn_->start(*this);
}

std::shared_ptr<ChatNotice> AIChatComponent::makeLimitNotice() const {
    auto notice = std::make_shared<ChatNotice>();
    const auto snapshot = accountServicePtr != nullptr ? accountServicePtr->getSnapshot() : AccountSnapshot{};
    notice->kind = isProPlan(snapshot) ? Kind::quotaPro : Kind::quotaFree;
    notice->refillDate = usageSummaryOf(snapshot).refillDate();
    return notice;
}

// Every kind of failure leaves a next step. A hosted account failure asks to sign in; the rest offer Try again, with a
// standard line for a hosted connection or server fault and the provider's own words otherwise (a local server's
// error says what to fix). The switch names every kind and has no default, so a new one does not compile without one.
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
#endif
std::shared_ptr<ChatNotice> AIChatComponent::noticeFor(const AIProvider::AIError& error) const {
    using E = AIProvider::AIErrorKind;
    const bool hosted = aiService.isCurrentProviderHosted();
    const auto said = (error.message.startsWith("Error: ") ? error.message.substring(7) : error.message).trim();
    auto notice = std::make_shared<ChatNotice>();
    auto askToSignIn = [&](const juce::String& whatHappened) {
        notice->kind = Kind::signInContinue;
        notice->reason = chatquestion::isQuestion(lastRequestText_)
                             ? juce::String(kQuestionWaitsReason)
                             : whatHappened + " Your request is sent again once you are signed in.";
    };
    switch (error.kind) {
    case E::Quota:
        return makeLimitNotice();
    case E::Timeout:
        notice->noAnswer = true;
        notice->reason = plainReason(error);
        break;
    case E::Network:
    case E::Server:
    case E::RateLimit:
    case E::ServiceCapacityExceeded:
        if (hosted)
            notice->reason = plainReason(error);
        else
            notice->message = said;
        break;
    case E::Auth:
        if (hosted)
            askToSignIn("Nothing was spent.");
        else
            notice->message = said;
        break;
    case E::TrialExhausted:
        if (hosted)
            askToSignIn(said);
        else
            notice->message = said;
        break;
    case E::Schema:
    case E::Cancelled:
    case E::None:
        notice->message = said;
        break;
    }
    return notice;
}
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

void AIChatComponent::pushNotice(std::shared_ptr<ChatNotice> notice, int elapsedMs) {
    MessageData data;
    data.role = notice->kind == Kind::signedInLine ? "notice" : "assistant";
    data.text = notice->headline();
    data.responseMs = elapsedMs;
    data.notice = std::move(notice);
    messages.push_back(std::move(data));
}

// A request that goes out, and the reply to one that was retried, replace every notice before them.
void AIChatComponent::removeNotices(const std::function<bool(const ChatNotice&)>& which) {
    const auto before = messages.size();
    messages.erase(std::remove_if(messages.begin(), messages.end(),
                                  [&which](const MessageData& m) { return m.notice && which(*m.notice); }),
                   messages.end());
    if (messages.size() != before && firstBuiltMessage_ > messages.size())
        firstBuiltMessage_ = 0;
    steer_->followIndex();
}

// Takes the notice a Try again is running for out of the chat; the picture of its bubble is what the reply
// cross-fades from.
juce::Image AIChatComponent::takeRetriedNotice() {
    juce::Image was;
    for (size_t i = 0; i < messages.size(); ++i)
        if (messages[i].notice && messages[i].notice->busy) {
            if (auto* bubble = bubbleComponent(i); bubble != nullptr && !bubble->getBounds().isEmpty())
                was = bubble->createComponentSnapshot(bubble->getLocalBounds());
            messages.erase(messages.begin() + (std::ptrdiff_t)i);
            break;
        }
    return was;
}

void AIChatComponent::crossFadeTo(size_t index, const juce::Image& was) {
    auto* bubble = bubbleComponent(index);
    if (!was.isValid() || bubble == nullptr)
        return;
    auto* overlay = new ChatCrossFade(was, *bubble);
    messageList.addChildComponent(overlay);
    overlay->setBounds(bubble->getX(), bubble->getY(), was.getWidth(), was.getHeight());
    overlay->start(*bubble);
}

AIChatNotice* AIChatComponent::noticeViewForTesting(size_t index) const {
    auto* bubble = bubbleComponent(index);
    if (bubble == nullptr)
        return nullptr;
    for (auto* child : bubble->getChildren())
        if (auto* view = dynamic_cast<AIChatNotice*>(child))
            return view;
    return nullptr;
}

void AIChatComponent::focusNewestRetry() {
    if (!messages.empty())
        if (auto* view = noticeViewForTesting(messages.size() - 1))
            view->focusRetry();
}

// The buttons of messages[index]'s notice. Each runs on the next message-loop turn: it redraws the list, which deletes
// the button that was pressed.
void AIChatComponent::noticePressed(const std::shared_ptr<ChatNotice>& notice, bool primary) {
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, notice, primary] {
        auto* self = safeThis.getComponent();
        if (self == nullptr)
            return;
        switch (notice->kind) {
        case Kind::signInRequest:
        case Kind::signInContinue:
            self->startSignIn();
            break;
        case Kind::quotaFree:
            primary ? self->openUpgradePage() : self->resendNotice(notice);
            break;
        case Kind::quotaPro:
            if (!primary)
                self->urlOpener(juce::URL("mailto:" + juce::String(synth::branding::kSupportEmail)));
            else if (self->onLeaveFeedback)
                self->onLeaveFeedback();
            break;
        case Kind::failed:
            self->resendNotice(notice);
            break;
        case Kind::signedInLine:
            break;
        }
    });
}

// Sends what the notice kept, once. Try again keeps the notice up (its button off) until the answer replaces it;
// Send again takes it away first.
void AIChatComponent::resendNotice(const std::shared_ptr<ChatNotice>& notice) {
    if (isWaitingForResponse || notice->busy || projectLoading_)
        return;
    const auto found =
        std::find_if(messages.begin(), messages.end(), [&notice](const MessageData& m) { return m.notice == notice; });
    if (found == messages.end())
        return;
    if (notice->song) {
        auto session = notice->song;
        removeNotices([&notice](const ChatNotice& n) { return &n == notice.get(); });
        for (size_t i = 0; i < messages.size(); ++i)
            if (messages[i].song == session) {
                session->phase = SongSession::Phase::ready;
                buildSongAt(i);
                return;
            }
        updateChatDisplay();
        return;
    }
    if (editWatch_->tryAgain(*notice))
        return;
    if (notice->kind == Kind::failed)
        notice->busy = true;
    else
        removeNotices([&notice](const ChatNotice& n) { return &n == notice.get(); });
    wordReplies_->arm(notice->resendWords);
    selection_->arm(notice->resendSelection);
    sendRequest(notice->resendText, false, notice->resendReplyId);
}

// On a sign-in or sign-out the failures belong to the account that was: notices and plan cards' error lines go, and a
// sign-in sends what was waiting for it. Anything else the listener reports (a use count, a plan change) only brings
// Send again and the cards up to date.
void AIChatComponent::accountChanged() {
    if (accountServicePtr == nullptr)
        return;
    const auto snapshot = accountServicePtr->getSnapshot();
    const bool authChanged = snapshot.state != lastAuthState_;
    lastAuthState_ = snapshot.state;
    const auto usage = usageSummaryOf(snapshot);

    bool redraw = false;
    if (authChanged) {
        const auto before = messages.size();
        removeNotices([](const ChatNotice& n) { return n.isError() && !n.busy; });
        redraw = messages.size() != before;
    }
    for (auto& m : messages)
        if (m.notice && m.notice->kind == Kind::quotaFree) {
            const bool can = usage.known && usage.left > 0;
            redraw = redraw || can != m.notice->canSendAgain;
            m.notice->canSendAgain = can;
        }
    if (redraw)
        updateChatDisplay();
    editWatch_->refreshPrices();
    if (authChanged && needsSignIn())
        steer_->closeOffer(); // the build goes on; a change needs the account
    steer_->syncField();
    steer_->refreshOffer();

    for (size_t i = 0; i < messages.size(); ++i) {
        auto& session = messages[i].song;
        if (!session || session->phase != SongSession::Phase::ready)
            continue;
        const bool signIn = needsSignIn();
        bool changed = session->needsSignIn != signIn;
        session->needsSignIn = signIn;
        if (authChanged && session->noticeIsError) {
            session->notice = {};
            session->noticeIsError = false;
            changed = true;
        }
        if (changed)
            refreshSongBubble(i);
    }
    if (authChanged && snapshot.state == AccountState::SignedIn)
        resumeAfterSignIn();
}

bool AIChatComponent::askToSignInFirst(const juce::String& text, bool question, bool addBubble) {
    if (!needsSignIn())
        return false;
    const bool song = !question && aiService.canPlanSongs() && aiService.hasTimelineContext() &&
                      (pendingSongPlanIndex() >= 0 || wantsNewSong(text));
    if (!song && !question)
        return false;
    removeNotices([](const ChatNotice&) { return true; });
    if (addBubble) {
        messages.push_back({"user", wordReplies_->bubbleText(text), ""});
        cardReply_->stamp(messages.back());
        wordReplies_->stamp(messages.back());
        selection_->stamp(messages.back());
    }
    auto notice = std::make_shared<ChatNotice>();
    // A question makes nothing and names no price: it only says to sign in.
    notice->kind = question ? Kind::signInContinue : Kind::signInRequest;
    if (question)
        notice->reason = kQuestionWaitsReason;
    notice->resendText = text;
    notice->resendReplyId = cardReply_->anchorId();
    notice->resendWords = wordReplies_->snapshot();
    notice->resendSelection = selection_->snapshot();
    pushNotice(std::move(notice));
    updateChatDisplay();
    return true;
}

// Build while signed out: nothing is sent, the card waits and the sign-in window opens.
bool AIChatComponent::holdBuildForSignIn(const std::shared_ptr<SongSession>& session) {
    if (!needsSignIn())
        return false;
    for (auto& m : messages)
        if (m.song)
            m.song->waitingForSignIn = false;
    session->waitingForSignIn = true;
    session->needsSignIn = true;
    startSignIn();
    return true;
}

// Only what was asked for while signed out goes: a card whose Build was pressed then, or the request a sign-in notice
// kept. Neither survives a new or restored chat.
void AIChatComponent::resumeAfterSignIn() {
    if (isWaitingForResponse)
        return;
    auto signedInLine = [] {
        auto line = std::make_shared<ChatNotice>();
        line->kind = Kind::signedInLine;
        return line;
    };
    for (size_t i = 0; i < messages.size(); ++i) {
        auto session = messages[i].song;
        if (!session || !session->waitingForSignIn || session->phase != SongSession::Phase::ready)
            continue;
        session->waitingForSignIn = false;
        MessageData line;
        line.role = "notice";
        line.notice = signedInLine();
        line.text = line.notice->headline();
        messages.insert(messages.begin() + (std::ptrdiff_t)i, std::move(line));
        buildSongAt(i + 1);
        return;
    }
    if (messages.empty() || !messages.back().notice || !messages.back().notice->waitsForSignIn())
        return;
    const auto notice = messages.back().notice;
    messages.pop_back();
    pushNotice(signedInLine());
    if (editWatch_->tryAgain(*notice))
        return;
    wordReplies_->arm(notice->resendWords);
    selection_->arm(notice->resendSelection);
    sendRequest(notice->resendText, false, notice->resendReplyId);
}

} // namespace synth
