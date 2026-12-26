#include "AIChatComponentEditWatch.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanEditCheck.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditPlanCard.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentPlacement.h"
#include "AIChatComponentPlanRetry.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "FreeRetryCount.h"
#include "PlaceRow.h"
#include "UI/Assistant/ChatMessageAccessibilityText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include <set>

namespace synth {

// Concern: an edit the user makes while the AI is working. "The user's edit is why the plan does not fit" is not
// guessed: the same preview is run once more against the project as the request saw it, and only a plan that fitted
// then and is refused now is laid at the edit's door. Every other refusal stays with the automatic retry.

using Offer = PlanEdits::Offer;
using planedits::Edit;

namespace {

constexpr const char* kOldRefusedText = "I couldn't produce changes that apply to this project";
constexpr const char* kProposal = "Here is what I would change.";
constexpr const char* kWaitingLine =
    "You can keep working. If you change something this answer uses, I may need to recalculate.";
constexpr const char* kRecalculatingLine = "Recalculating with your change...";
constexpr const char* kRecalculatingCardsLine = "Recalculating with the change...";
constexpr const char* kAfterAnswer = " after this answer. ";
constexpr int kNoteInset = 2;

bool onlyAdded(const std::vector<Edit>& edits) {
    return std::all_of(edits.begin(), edits.end(), [](const auto& edit) { return edit.how == Edit::How::added; });
}

// "You deleted Filter while I was working. Recalculate without it?" What a card of the chat changed is not put on the
// user (`yours` false): "Drums changed after this answer. Recalculate with the change?"
juce::String offerLine(const std::vector<Edit>& edits, bool afterAnswer, bool yours) {
    const bool many = edits.size() > 1;
    const bool deleted = planedits::onlyDeleted(edits), added = onlyAdded(edits);
    const auto names = planedits::nameList(edits);
    const auto what = yours              ? (deleted ? "You deleted " : (added ? "You added " : "You changed ")) + names
                      : deleted || added ? names + (many ? " were " : " was ") + (deleted ? "deleted" : "added")
                                         : names + " changed";
    return what + (afterAnswer ? kAfterAnswer : " while I was working. ") +
           (deleted ? (many ? "Recalculate without them?" : "Recalculate without it?")
                    : juce::String("Recalculate with ") + (yours ? "your" : "the") + (many ? " changes?" : " change?"));
}

// Those of `found` the user changed: the time between two changes made by cards is theirs.
std::vector<Edit> madeByUser(const std::vector<Edit>& found, const PlanEdits& edits,
                             const planrevert::PlanSnapshot& now) {
    if (edits.byCards.empty())
        return found;
    std::set<juce::String> names;
    const auto collect = [&names](const planrevert::PlanSnapshot& from, const planrevert::PlanSnapshot& to) {
        for (const auto& edit : planedits::editsBetween(from, to))
            names.insert(edit.name);
    };
    const auto* from = edits.seen.get();
    for (const auto& change : edits.byCards) {
        collect(*from, *change.before);
        from = change.after.get();
    }
    collect(*from, now);
    std::vector<Edit> mine;
    std::copy_if(found.begin(), found.end(), std::back_inserter(mine),
                 [&names](const Edit& edit) { return names.count(edit.name) > 0; });
    return mine;
}

} // namespace

AIChatComponent::EditWatch::~EditWatch() { detachNote(); }

juce::String AIChatComponent::EditWatch::refusedLine(const juce::String& raw) {
    return "This plan was not applied: " + planrejection::plainReason(raw) + ". Nothing changed.";
}

juce::String AIChatComponent::EditWatch::plainBubble(const juce::String& text) {
    return text.startsWith(kOldRefusedText) ? juce::String(kRefusedText) : text;
}

void AIChatComponent::EditWatch::restoreRefused(MessageData& data, const juce::String& raw) {
    data.planEdits = std::make_shared<PlanEdits>();
    data.planEdits->rejection =
        raw.isNotEmpty() ? raw : data.planPreviewLines.joinIntoString(" ").fromFirstOccurrenceOf(": ", false, false);
    data.planPreviewLines = {refusedLine(data.planEdits->rejection)};
    data.planRows = {};
    data.planPatchLines = 0;
    data.text = data.text == kProposal ? juce::String(kRefusedText) : plainBubble(data.text);
}

bool AIChatComponent::EditWatch::showsPlan(const MessageData& data) {
    return data.planOk || (data.planEdits != nullptr && data.planEdits->appliesOff());
}

bool AIChatComponent::EditWatch::offers(const MessageData& data) {
    return data.planEdits != nullptr && data.planEdits->offer != Offer::none;
}

bool AIChatComponent::EditWatch::isRecalculating(const MessageData& data) {
    return data.planEdits != nullptr && data.planEdits->offer == Offer::recalculating;
}

juce::String AIChatComponent::EditWatch::spokenName(const MessageData& data) {
    const bool waits = isRecalculating(data);
    return synth::ui::describeChatMessageForAccessibility(
        data.role, data.text, data.planOk && !waits && data.planJson.isNotEmpty() && !data.song);
}

void AIChatComponent::EditWatch::beginRequest() {
    noted_ = false;
    marked_ = false;
    recalculating_ = 0;
    lastAnswer_ = 0;
}

void AIChatComponent::EditWatch::dispatching(bool projectPlan, bool marked) {
    const auto now = projectPlan ? chat.aiService.capturePlanSnapshot() : std::nullopt;
    seen_ = now.has_value() ? std::make_shared<const planrevert::PlanSnapshot>(*now) : nullptr;
    byCards_.clear();
    serial_ = chat.aiService.undoEditSerial();
    if (undoHook_ == nullptr)
        undoHook_ = chat.aiService.addUndoSettledHook([this] { settled(); });
    // Counted as it goes out, the automatic retry too: the service takes both from the same daily allowance.
    if (const auto account = signedInAccount(); projectPlan && marked && account.isNotEmpty())
        FreeRetryCount::add(chat.appProperties.getUserSettings(), account, juce::Time::currentTimeMillis());
}

// The whole project is read only when the undo history moved, so an idle wait costs nothing.
void AIChatComponent::EditWatch::tick() {
    if (noted_ || seen_ == nullptr || !chat.isWaitingForResponse)
        return;
    const int serial = chat.aiService.undoEditSerial();
    if (serial == serial_)
        return;
    serial_ = serial;
    const auto now = chat.aiService.capturePlanSnapshot();
    if (!now.has_value() || planedits::editsBetween(*seen_, *now).empty())
        return;
    noted_ = true;
    if (!cardShowsWait()) {
        attachNote();
        announce(kWaitingLine);
    }
}

void AIChatComponent::EditWatch::landed(MessageData& answer, const juce::var& plan) {
    const auto seen = std::exchange(seen_, nullptr);
    auto byCards = std::exchange(byCards_, {});
    marked_ = false;
    if (answer.planEdits == nullptr || answer.planJson.isEmpty() || seen == nullptr)
        return;
    auto& edits = *answer.planEdits;
    edits.seen = seen;
    edits.byCards = std::move(byCards);
    edits.text = chat.lastRequestText_;
    edits.replyId = chat.cardReply_->anchorId();
    edits.words = chat.wordReplies_->snapshot();
    edits.selection = chat.selection_->snapshot();
    if (const auto now = chat.aiService.capturePlanSnapshot(); now.has_value())
        edits.editedMeanwhile = !planedits::editsBetween(*seen, *now).empty();
    judge(answer, plan, /*afterAnswer=*/false);
    if (edits.offer == Offer::none)
        return;
    edits.fadeInPending = true;
    if (answer.text == kRefusedText)
        answer.text = kProposal;
    announce(edits.line);
}

// A pick can bring a track the user edited into the plan, or take it out: the offer follows. The project the request
// saw stays, so nothing said about it is lost.
void AIChatComponent::EditWatch::placeChanged(MessageData& data, const juce::var& plan) {
    auto& edits = *data.planEdits;
    if (edits.seen == nullptr)
        return;
    const auto was = edits.offer == Offer::none ? juce::String() : edits.line;
    judge(data, plan, was.isEmpty() ? !edits.editedMeanwhile : was.contains(kAfterAnswer));
    if (const int index = indexOf(data.id); index >= 0)
        showOffer((size_t)index);
    if (edits.offer != Offer::none && edits.line != was)
        announce(edits.line);
}

// Not only the choice: the answer is judged as the last message, under later ones, so it also keeps the request's own
// words.
void AIChatComponent::EditWatch::keepPlace(MessageData& answer) const {
    const int card = indexOf(recalculating_);
    const auto before = card < 0 ? nullptr : chat.messages[(size_t)card].place;
    if (before == nullptr)
        return;
    answer.place = std::make_shared<PlaceState>();
    answer.place->words = chat.lastRequestText_;
    if (!before->asks || !before->picked)
        return;
    answer.place->choice = before->choice;
    answer.place->settled = answer.place->picked = true;
}

// `data` already holds what the live preview said. Leaves the offer that fits it: none, still usable, or unusable.
// `shown` = where the card says the new parts go, when that is not where they would go now.
void AIChatComponent::EditWatch::judge(MessageData& data, const juce::var& plan, bool afterAnswer,
                                       const planplace::Placement* shown) {
    auto& edits = *data.planEdits;
    edits.offer = Offer::none;
    edits.accepted = false;
    const auto now = chat.aiService.capturePlanSnapshot();
    if (edits.seen == nullptr || !now.has_value())
        return;
    std::vector<Edit> found;
    if (data.planOk) {
        found = planedits::editsThatMatter(*edits.seen, *now, plan, edits.merge, edits.placement.get());
        // "Merge into Drums" with Drums gone would quietly become a track of its own.
        if (found.empty() && shown != nullptr && shown->asks &&
            (edits.placement == nullptr || !edits.placement->asks || edits.placement->choice != shown->choice))
            found = planedits::editsThatMatter(*edits.seen, *now, plan, edits.merge, shown);
        // The engine reads an id it does not know as a new module, so a plan for a deleted Filter still "fits": it
        // would put a second, unwired one in. That is no answer to what was asked.
        if (const auto lost = std::find_if(found.begin(), found.end(), [](const auto& edit) { return edit.lost; });
            lost != found.end() && previewAsSeen(data, plan).ok) {
            data.planOk = false;
            edits.rejection =
                "Patch: the plan changes \"" + lost->name + "\", which no module in the current patch has.";
        }
    }
    if (!data.planOk) {
        const auto then = previewAsSeen(data, plan);
        if (!then.ok)
            return; // it never fitted: not the user's doing
        found = planedits::editsThatMatter(*edits.seen, *now, plan, then.merge, then.placement.get());
        if (found.empty()) // or something only the model's own plan names, which the choice of place wrote around
            found = planedits::editsThatMatter(*edits.seen, *now, plan, then.merge);
        // An edit the plan does not name can still be the cause (it used up the last free track).
        if (found.empty())
            found = planedits::editsBetween(*edits.seen, *now);
        if (!found.empty()) {
            fillCard(data, then); // what it would have changed; planOk stays false
            edits.merge = then.merge;
        }
    }
    if (found.empty())
        return;
    edits.offer = data.planOk ? Offer::usable : Offer::unusable;
    const auto mine = madeByUser(found, edits, *now);
    edits.yours = !mine.empty();
    const auto& named = edits.yours ? mine : found;
    edits.changed = planedits::nameList(named);
    edits.line = offerLine(named, afterAnswer, edits.yours);
}

// The plan against the project its request saw, in the place the card shows.
ProjectEditResult AIChatComponent::EditWatch::previewAsSeen(const MessageData& data, const juce::var& plan) const {
    auto place = chat.placing_->requestFor(data);
    if (data.place == nullptr || !data.place->asks)
        place.chosen.reset(); // nobody was asked: the place it would have started in
    return chat.aiService.previewProjectEdit(plan, &place, data.planEdits->seen.get());
}

// The project may have moved since the card last looked. True when what it offers is no longer what it showed.
bool AIChatComponent::EditWatch::judgeAgain(MessageData& data) {
    auto& edits = *data.planEdits;
    const auto offer = edits.offer;
    const auto line = edits.line;
    const bool wasOk = data.planOk;
    const bool afterAnswer = offer == Offer::none || line.contains(kAfterAnswer);
    const auto plan = juce::JSON::parse(data.planJson);
    const auto place = chat.placing_->requestFor(data); // as Apply would run it
    const auto live = chat.aiService.previewProjectEdit(plan, &place);
    data.planOk = live.ok;
    edits.rejection = live.ok ? juce::String() : live.message;
    const auto shown = std::exchange(edits.placement, live.placement);
    judge(data, plan, afterAnswer, shown.get());
    edits.placement = shown; // the card still says what it said
    if (edits.offer == Offer::none)
        data.planOk = live.ok || wasOk; // a refusal nothing here explains is Apply's to report
    return edits.offer != offer || (edits.offer != Offer::none && edits.line != line);
}

bool AIChatComponent::EditWatch::mayApply(size_t index) {
    auto& data = chat.messages[index];
    if (data.planEdits == nullptr || data.planEdits->seen == nullptr)
        return true;
    auto& edits = *data.planEdits;
    if (edits.appliesOff())
        return false;
    const bool accepted = edits.accepted && edits.offer == Offer::usable;
    const bool moved = judgeAgain(data);
    if (edits.offer == Offer::none || (accepted && !moved))
        return true; // a refusal that is not the user's doing fails in the apply itself, with its reason
    if (edits.offer == Offer::unusable) {
        ProjectEditResult refused;
        refused.ok = false;
        refused.message = edits.rejection;
        chat.recordApplied(data, refused);
    }
    showOffer(index);
    announce(edits.line);
    return false;
}

void AIChatComponent::EditWatch::applied(MessageData& data) {
    if (data.planEdits == nullptr)
        return;
    data.planEdits->offer = Offer::none;
    data.planEdits->seen = nullptr;
    data.planEdits->byCards.clear();
    if (const int index = indexOf(data.id); index >= 0)
        showOffer((size_t)index);
}

void AIChatComponent::EditWatch::changedByCard(const CardUndoState& change) {
    if (!change.usable())
        return;
    if (seen_ != nullptr)
        byCards_.push_back(change);
    for (auto& m : chat.messages)
        if (m.planEdits != nullptr && m.planEdits->seen != nullptr)
            m.planEdits->byCards.push_back(change);
}

// After every undo or redo: an edit that was taken back is no reason to recalculate.
void AIChatComponent::EditWatch::settled() {
    for (size_t i = 0; i < chat.messages.size(); ++i) {
        auto& data = chat.messages[i];
        if (!offers(data) || data.planEdits->offer == Offer::recalculating || data.planApplied)
            continue;
        if (judgeAgain(data))
            showOffer(i);
    }
}

// Runs on the next message-loop turn: it redraws the list, which deletes the button that was pressed. What the card
// shows is checked again first, so the price and the reason are never those of a moment ago.
bool AIChatComponent::EditWatch::recalculate(std::int64_t id) {
    int found = indexOf(id);
    if (found < 0 || chat.isWaitingForResponse || chat.projectLoading_ || !offers(chat.messages[(size_t)found]))
        return false;
    const auto edits = chat.messages[(size_t)found].planEdits;
    if (edits->offer == Offer::recalculating)
        return false;
    const auto shownOffer = edits->offer;
    const auto* card = cardAt((size_t)found);
    const auto shownPrice = card != nullptr ? card->offerPrice() : price(shownOffer);
    judgeAgain(chat.messages[(size_t)found]);
    if (edits->offer != shownOffer || price(edits->offer) != shownPrice) {
        showOffer((size_t)found);
        return false;
    }
    juce::Image was;
    if (auto* bubble = chat.bubbleComponent((size_t)found); bubble != nullptr && !bubble->getBounds().isEmpty())
        was = bubble->createComponentSnapshot(bubble->getLocalBounds());
    chat.removeNotices([](const ChatNotice& n) { return !n.busy && n.kind != ChatNotice::Kind::signedInLine; });
    found = indexOf(id); // a notice above it may have gone
    const auto index = (size_t)found;
    auto& data = chat.messages[index];
    chat.wordReplies_->arm(edits->words);
    chat.selection_->arm(edits->selection);
    chat.wordReplies_->beginRequest();
    chat.selection_->beginRequest();
    chat.planRetry_->beginRequest();
    beginRequest();
    recalculating_ = id;
    marked_ = shownOffer == Offer::unusable && signedInAccount().isNotEmpty(); // a trial request always counts
    edits->before = shownOffer;
    edits->offer = Offer::recalculating;
    chat.lastRequestText_ = edits->text;
    chat.cardReply_->setAnchor(edits->replyId);
    if (chat.onMessageSent)
        chat.onMessageSent();
    chat.activeTurn_ = data.turnIndex < 0 ? kNoTurn : (size_t)data.turnIndex;
    auto context = chat.aiService.buildProjectRequestBody(edits->text);
    if (auto* body = context.getDynamicObject())
        body->removeProperty("userPrompt"); // already the turn's request
    chat.transcript.updateTurn(chat.activeTurn_, [&](ChatTurn& turn) { turn.context = context; });
    const int top = chat.viewport.getViewPositionY();
    chat.typed_.reset(); // nothing typed is waiting: a Cancel here has no words to put back
    chat.beginWaiting();
    follow(index, top);
    chat.crossFadeTo(index, was);
    // The pressed button is gone with the redraw; the caret goes where the rest of the chat leaves it.
    chat.inputField.grabKeyboardFocus();
    chat.dispatchRequest(edits->text, true, true);
    return true;
}

void AIChatComponent::EditWatch::keepRequest(ChatNotice& notice) {
    notice.resendText = chat.lastRequestText_;
    notice.resendReplyId = chat.cardReply_->anchorId();
    notice.resendWords = chat.wordReplies_->snapshot();
    notice.resendSelection = chat.selection_->snapshot();
    notice.recalculates = std::exchange(recalculating_, 0);
}

bool AIChatComponent::EditWatch::tryAgain(const ChatNotice& notice) {
    const auto id = notice.recalculates;
    if (const int index = indexOf(id); index < 0 || chat.messages[(size_t)index].planApplied)
        return false;
    if (recalculate(id))
        return true;
    // The edit was put back or its price changed: the card says what can be done now, and the failure is over.
    const int top = chat.viewport.getViewPositionY();
    chat.removeNotices([&notice](const ChatNotice& n) { return &n == &notice; });
    chat.updateChatDisplay();
    follow((size_t)indexOf(id), top);
    chat.inputField.grabKeyboardFocus();
    return true;
}

void AIChatComponent::EditWatch::waitEnded() {
    if (const int index = indexOf(recalculating_); index >= 0 && offers(chat.messages[(size_t)index]))
        if (auto& edits = *chat.messages[(size_t)index].planEdits; edits.offer == Offer::recalculating)
            edits.offer = edits.before;
}

size_t AIChatComponent::EditWatch::settle(bool asksAgain, juce::Image& was) {
    auto& messages = chat.messages;
    const int card = indexOf(recalculating_);
    if (card < 0)
        return messages.size() - 1;
    const int above = juce::jmax(card, indexOf(lastAnswer_));
    auto at = messages.begin() + above + 1;
    std::rotate(at, messages.end() - 1, messages.end());
    lastAnswer_ = 0;
    if (at->planOk && at->planJson.isNotEmpty()) {
        recalculating_ = 0;
        if (auto* bubble = chat.bubbleComponent((size_t)card); bubble != nullptr && !bubble->getBounds().isEmpty())
            was = bubble->createComponentSnapshot(bubble->getLocalBounds());
        messages.erase(messages.begin() + card);
        return (size_t)above;
    }
    if (asksAgain) {
        lastAnswer_ = at->id;
        messages[(size_t)card].planEdits->offer = Offer::recalculating;
    } else {
        recalculating_ = 0;
    }
    return (size_t)above + 1;
}

void AIChatComponent::EditWatch::follow(size_t index, int topBefore) {
    if (index + 1 >= chat.messages.size())
        return; // the redraw went to the end already
    chat.viewport.setViewPosition(0, topBefore);
    chat.editVersions_->showBubble(index);
}

bool AIChatComponent::EditWatch::cardShowsWait() const {
    return !chat.messages.empty() && offers(chat.messages.back()) &&
           chat.messages.back().planEdits->offer == Offer::recalculating;
}

// A failed request's Try again goes with its project; a sign-in or a limit still says something, so it stays and sends
// its words alone.
bool AIChatComponent::EditWatch::forgetProject(std::vector<MessageData>& list) {
    const auto before = list.size();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [](const MessageData& m) {
                                  return m.notice && m.notice->kind == ChatNotice::Kind::failed && !m.notice->busy &&
                                         m.notice->song == nullptr;
                              }),
               list.end());
    for (auto& m : list) {
        if (m.notice) {
            m.notice->resendSelection = nullptr;
            m.notice->recalculates = 0;
        }
        if (m.planEdits == nullptr)
            continue;
        auto& edits = *m.planEdits;
        edits.seen = nullptr;
        edits.byCards.clear();
        edits.before = Offer::none;
        if (edits.offer != Offer::recalculating)
            edits.offer = Offer::none; // the plan was judged against the project that is going away
    }
    return list.size() != before;
}

void AIChatComponent::EditWatch::dropSnapshots() {
    seen_ = nullptr;
    byCards_.clear();
    chat.selection_->forgetSent();
    std::vector<std::int64_t> offered;
    for (const auto& m : chat.messages)
        if (offers(m) && !isRecalculating(m))
            offered.push_back(m.id);
    if (forgetProject(chat.messages))
        chat.updateChatDisplay();
    for (const auto id : offered)
        showOffer((size_t)indexOf(id));
}

void AIChatComponent::EditWatch::refreshPrices() {
    for (size_t i = 0; i < chat.messages.size(); ++i)
        if (offers(chat.messages[i]))
            showOffer(i);
}

int AIChatComponent::EditWatch::indexOf(std::int64_t id) const {
    for (size_t i = 0; id != 0 && i < chat.messages.size(); ++i)
        if (chat.messages[i].id == id)
            return (int)i;
    return -1;
}

AIChatComponent::EditPlanCard* AIChatComponent::EditWatch::cardAt(size_t index) const {
    if (const auto* bubble = chat.bubbleComponent(index))
        for (auto* child : bubble->getChildren())
            if (auto* card = dynamic_cast<EditPlanCard*>(child))
                return card;
    return nullptr;
}

void AIChatComponent::EditWatch::showOffer(size_t index) {
    if (auto* card = cardAt(index))
        card->showOffer(chat.messages[index].planOk);
    if (auto* bubble = chat.bubbleComponent(index))
        bubble->setTitle(spokenName(chat.messages[index]));
}

// The account the service keeps the allowance for; empty while signed out or on a local model.
juce::String AIChatComponent::EditWatch::signedInAccount() const {
    if (chat.accountServicePtr == nullptr || !chat.aiService.isCurrentProviderHosted())
        return {};
    const auto snapshot = chat.accountServicePtr->getSnapshot();
    if (snapshot.state != AccountState::SignedIn)
        return {};
    return snapshot.email.isNotEmpty() ? snapshot.email : juce::String("signed-in");
}

// The service lets a signed-in account ask again for an unusable answer without counting it, a few times a day.
juce::String AIChatComponent::EditWatch::price(Offer offer) const {
    if (!chat.aiService.isCurrentProviderHosted())
        return {};
    const auto account = signedInAccount();
    const bool free = offer == Offer::unusable && account.isNotEmpty() &&
                      FreeRetryCount::usedToday(chat.appProperties.getUserSettings(), account,
                                                juce::Time::currentTimeMillis()) < FreeRetryCount::kFreeADay;
    return free ? "Free" : "Uses 1";
}

void AIChatComponent::EditWatch::fillNote(RecalculateNote& note, const PlanEdits& edits) const {
    if (edits.offer == Offer::none)
        return; // on its way out: it keeps its words while it fades
    const auto cost = price(edits.offer);
    const auto kind = edits.offer == Offer::unusable ? RecalculateNote::Kind::unusable
                      : edits.offer == Offer::usable ? RecalculateNote::Kind::usable
                                                     : RecalculateNote::Kind::recalculating;
    const juce::String working = edits.yours ? kRecalculatingLine : kRecalculatingCardsLine;
    note.setContent(kind, edits.offer == Offer::recalculating ? working : edits.line, cost,
                    cost == "Free" ? "Up to " + juce::String(FreeRetryCount::kFreeADay) + " a day are free"
                                   : "Recalculating counts as one use");
}

void AIChatComponent::EditWatch::announce(const juce::String& text) const { RecalculateNote::announce(text); }

void AIChatComponent::EditWatch::detachNote() {
    if (note_ != nullptr)
        chat.messageList.removeChildComponent(note_.get());
}

void AIChatComponent::EditWatch::attachNote() {
    const bool wanted = noted_ && chat.isWaitingForResponse && chat.songBuildIndex < 0 && !cardShowsWait();
    if (note_ == nullptr) {
        if (!wanted)
            return;
        note_ = std::make_unique<RecalculateNote>();
        note_->setContent(RecalculateNote::Kind::waiting, kWaitingLine, {}, {});
        note_->setVisible(false);
        noteFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{note_.get()});
        noteFade_->onFrame = [this] { chat.resized(); };
    }
    chat.messageList.addChildComponent(*note_);
    note_->setColours(synth::theme::themeOf(chat).colors);
    if (wanted == noteFade_->isShown())
        return;
    noteFade_->setShown(wanted);
    if (wanted) {
        chat.resized();
        chat.scrollToBottom();
    }
}

bool AIChatComponent::EditWatch::placeNote(const juce::Component* child, int listWidth, int& y) {
    if (note_ == nullptr || child != note_.get())
        return false;
    const int slide = RecalculateNote::slideFor(noteFade_->progress());
    if (!noteFade_->isShown()) { // leaving: it slides from where it was and holds no room
        if (noteFade_->isFading())
            note_->setTopLeftPosition(note_->getX(), noteY_ + slide);
        return true;
    }
    const int width = listWidth - 2 * kNoteInset;
    noteY_ = y;
    note_->setBounds(kNoteInset, y + slide, width, note_->heightFor(width));
    y += note_->getHeight() + 10;
    return true;
}

// -- the card's half: the note above its buttons, and what Apply reads and does meanwhile -----------------------------

void AIChatComponent::EditPlanCard::setUpOffer(const MessageData& data) {
    offerEdits_ = data.planEdits;
    offerId_ = data.id;
    addChildComponent(offerNote_);
    offerNote_.onRecalculate = [this] {
        auto* chat = findParentComponentOfClass<AIChatComponent>();
        if (chat == nullptr)
            return;
        juce::Component::SafePointer<AIChatComponent> safeChat(chat);
        juce::MessageManager::callAsync([safeChat, id = offerId_] {
            if (safeChat != nullptr)
                safeChat->editWatch_->recalculate(id);
        });
    };
    offerFade_.onFrame = [this] {
        if (!offerArrives_) {
            relayout();
            return;
        }
        resized(); // the card came with room for its note, so only the note moves
        offerArrives_ = offerFade_.isFading();
    };
    if (offerEdits_ != nullptr && offerEdits_->offer != Offer::none)
        offerFade_.snapTo(true);
    placeRow->setPickable(!EditWatch::isRecalculating(data));
}

// Once the card is in the chat: the words need the chat's account for the price, and a new card's note slides in.
void AIChatComponent::EditPlanCard::offerParented() {
    auto* chat = findParentComponentOfClass<AIChatComponent>();
    if (chat == nullptr || offerEdits_ == nullptr || offerEdits_->offer == Offer::none)
        return;
    chat->editWatch_->fillNote(offerNote_, *offerEdits_);
    applyThemeColours();
    if (offerEdits_->fadeInPending && synth::ui::FadeVisibility::canAnimateIn(this)) {
        offerFade_.snapTo(false);
        offerArrives_ = true;
        offerFade_.setShown(true);
    }
    offerEdits_->fadeInPending = false;
}

void AIChatComponent::EditPlanCard::showOffer(bool planFits) {
    auto* chat = findParentComponentOfClass<AIChatComponent>();
    if (chat == nullptr || offerEdits_ == nullptr)
        return;
    const bool atBottom =
        chat->viewport.getViewPositionY() + chat->viewport.getViewHeight() >= chat->messageList.getHeight() - 2;
    const bool hadKeys = offerNote_.hasKeyboardFocus(true);
    const bool applyHadKeys = applyButton != nullptr && applyButton->hasKeyboardFocus(false);
    planOk = planFits;
    placeRow->setPickable(offerEdits_->offer != Offer::recalculating);
    chat->editWatch_->fillNote(offerNote_, *offerEdits_);
    offerArrives_ = false;
    offerFade_.setShown(offerEdits_->offer != Offer::none);
    showPhase();
    applyThemeColours();
    relayout();
    // Apply pressed from the keyboard and now off: the keys go to the button that answers it.
    if (applyHadKeys && applyIsOff() && offerFade_.isShown())
        offerNote_.focusButton();
    if (hadKeys && !offerFade_.isShown() && applyButton != nullptr && applyButton->isShowing())
        applyButton->grabKeyboardFocus();
    if (atBottom)
        chat->scrollToBottom();
}

bool AIChatComponent::EditPlanCard::applyIsOff() const {
    return !planOk || (offerEdits_ != nullptr && offerEdits_->appliesOff());
}

// Apply before it was pressed: the accent button, "Apply anyway" beside an offer, or off with its reason.
void AIChatComponent::EditPlanCard::showApplyState() {
    const bool off = applyIsOff();
    const bool anyway = !off && offerEdits_ != nullptr && offerEdits_->offer == Offer::usable;
    applyButton->setButtonText(anyway ? "Apply anyway" : "Apply");
    applyButton->setComponentID({});
    applyButton->setTitle(off ? "Apply is off" : (anyway ? "Apply edit plan anyway" : "Apply edit plan"));
    applyButton->setTooltip(off      ? (planOk ? "This answer needs to be recalculated first"
                                               : "This plan does not fit the project, so it can't be applied")
                            : anyway ? "Apply this answer as it is, made before your change"
                                     : "Apply this answer to your project. One Undo takes it back.");
    applyButton->setEnabled(!off);
    applyButton->setWantsKeyboardFocus(!off);
    if (saveRowShown && canSavePreset && !presetSaved) {
        savePresetButton.setEnabled(!off);
        savePresetButton.setWantsKeyboardFocus(!off);
    }
}

int AIChatComponent::EditPlanCard::offerSlot(int width) const {
    const float open = offerArrives_ ? 1.0f : offerFade_.progress();
    return open <= 0.0f ? 0 : juce::roundToInt((float)(offerNote_.heightFor(width) + kRowGap) * open);
}

void AIChatComponent::EditPlanCard::placeOffer(juce::Rectangle<int>& area) {
    const int slot = offerSlot(area.getWidth());
    offerNote_.setBounds(area.getX(), area.getY() + kRowGap + RecalculateNote::slideFor(offerFade_.progress()),
                         area.getWidth(), offerNote_.heightFor(area.getWidth()));
    area.removeFromTop(slot);
}

} // namespace synth
