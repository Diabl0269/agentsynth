#include "AIChatComponentEditWatch.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/PlanRevert/PlanEditCheck.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditPlanCard.h"
#include "AIChatComponentPlanRetry.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentWordReply.h"
#include "AIChatNotice.h"
#include "FreeRetryCount.h"
#include "UI/Assistant/ChatMessageAccessibilityText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"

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
constexpr int kNoteInset = 2;

bool onlyAdded(const std::vector<Edit>& edits) {
    return std::all_of(edits.begin(), edits.end(), [](const auto& edit) { return edit.how == Edit::How::added; });
}

// "You deleted Filter while I was working. Recalculate without it?"
juce::String offerLine(const std::vector<Edit>& edits, bool afterAnswer) {
    const bool many = edits.size() > 1;
    const bool deleted = planedits::onlyDeleted(edits), added = onlyAdded(edits);
    return juce::String(deleted ? "You deleted " : (added ? "You added " : "You changed ")) +
           planedits::nameList(edits) + (afterAnswer ? " after this answer. " : " while I was working. ") +
           (deleted ? (many ? "Recalculate without them?" : "Recalculate without it?")
                    : (many ? "Recalculate with your changes?" : "Recalculate with your change?"));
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

juce::String AIChatComponent::EditWatch::spokenName(const MessageData& data) {
    const bool waits = data.planEdits != nullptr && data.planEdits->offer == Offer::recalculating;
    return synth::ui::describeChatMessageForAccessibility(
        data.role, data.text, data.planOk && !waits && data.planJson.isNotEmpty() && !data.song);
}

void AIChatComponent::EditWatch::beginRequest() {
    noted_ = false;
    marked_ = false;
    recalculating_ = 0;
}

void AIChatComponent::EditWatch::dispatching(bool projectPlan, bool marked) {
    const auto now = projectPlan ? chat.aiService.capturePlanSnapshot() : std::nullopt;
    seen_ = now.has_value() ? std::make_shared<const planrevert::PlanSnapshot>(*now) : nullptr;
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
    marked_ = false;
    if (answer.planEdits == nullptr || answer.planJson.isEmpty() || seen == nullptr)
        return;
    auto& edits = *answer.planEdits;
    edits.seen = seen;
    edits.text = chat.lastRequestText_;
    edits.replyId = chat.cardReply_->anchorId();
    edits.words = chat.wordReplies_->snapshot();
    edits.selection = chat.selection_->snapshot();
    judge(answer, plan, /*afterAnswer=*/false);
    if (edits.offer == Offer::none)
        return;
    edits.fadeInPending = true;
    if (answer.text == kRefusedText)
        answer.text = kProposal;
    announce(edits.line);
}

// `data` already holds what the live preview said. Leaves the offer that fits it: none, still usable, or unusable.
void AIChatComponent::EditWatch::judge(MessageData& data, const juce::var& plan, bool afterAnswer) {
    auto& edits = *data.planEdits;
    edits.offer = Offer::none;
    edits.accepted = false;
    const auto now = chat.aiService.capturePlanSnapshot();
    if (edits.seen == nullptr || !now.has_value())
        return;
    std::vector<Edit> found;
    if (data.planOk) {
        found = planedits::editsThatMatter(*edits.seen, *now, plan, edits.merge);
        // The engine reads an id it does not know as a new module, so a plan for a deleted Filter still "fits": it
        // would put a second, unwired one in. That is no answer to what was asked.
        if (const auto lost = std::find_if(found.begin(), found.end(), [](const auto& edit) { return edit.lost; });
            lost != found.end() && chat.aiService.previewProjectEdit(plan, edits.seen.get()).ok) {
            data.planOk = false;
            edits.rejection =
                "Patch: the plan changes \"" + lost->name + "\", which no module in the current patch has.";
        }
    }
    if (!data.planOk) {
        const auto then = chat.aiService.previewProjectEdit(plan, edits.seen.get());
        if (!then.ok)
            return; // it never fitted: not the user's doing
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
    edits.changed = planedits::nameList(found);
    edits.line = offerLine(found, afterAnswer);
}

// The project may have moved since the card last looked. True when what it offers is no longer what it showed.
bool AIChatComponent::EditWatch::judgeAgain(MessageData& data) {
    auto& edits = *data.planEdits;
    const auto offer = edits.offer;
    const auto line = edits.line;
    const bool wasOk = data.planOk;
    const bool afterAnswer = offer == Offer::none || line.contains(" after this answer. ");
    const auto plan = juce::JSON::parse(data.planJson);
    const auto live = chat.aiService.previewProjectEdit(plan);
    data.planOk = live.ok;
    edits.rejection = live.ok ? juce::String() : live.message;
    judge(data, plan, afterAnswer);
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
    if (const int index = indexOf(data.id); index >= 0)
        showOffer((size_t)index);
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
void AIChatComponent::EditWatch::recalculate(std::int64_t id) {
    int found = indexOf(id);
    if (found < 0 || chat.isWaitingForResponse || chat.projectLoading_ || !offers(chat.messages[(size_t)found]))
        return;
    const auto edits = chat.messages[(size_t)found].planEdits;
    if (edits->offer == Offer::recalculating)
        return;
    const auto shownOffer = edits->offer;
    const auto* card = cardAt((size_t)found);
    const auto shownPrice = card != nullptr ? card->offerPrice() : price(shownOffer);
    judgeAgain(chat.messages[(size_t)found]);
    if (edits->offer != shownOffer || price(edits->offer) != shownPrice) {
        showOffer((size_t)found);
        return;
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
    marked_ = shownOffer == Offer::unusable;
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
    chat.beginWaiting();
    chat.crossFadeTo(index, was);
    // The pressed button is gone with the redraw; the caret goes where the rest of the chat leaves it.
    chat.inputField.grabKeyboardFocus();
    chat.dispatchRequest(edits->text, true, true);
}

void AIChatComponent::EditWatch::waitEnded() {
    if (const int index = indexOf(recalculating_); index >= 0 && offers(chat.messages[(size_t)index]))
        if (auto& edits = *chat.messages[(size_t)index].planEdits; edits.offer == Offer::recalculating)
            edits.offer = edits.before;
}

juce::Image AIChatComponent::EditWatch::takeRecalculated() {
    const int index = indexOf(std::exchange(recalculating_, 0));
    if (index < 0)
        return {};
    juce::Image was;
    if (auto* bubble = chat.bubbleComponent((size_t)index); bubble != nullptr && !bubble->getBounds().isEmpty())
        was = bubble->createComponentSnapshot(bubble->getLocalBounds());
    chat.messages.erase(chat.messages.begin() + index);
    return was;
}

bool AIChatComponent::EditWatch::cardShowsWait() const {
    return !chat.messages.empty() && offers(chat.messages.back()) &&
           chat.messages.back().planEdits->offer == Offer::recalculating;
}

void AIChatComponent::EditWatch::dropSnapshots() {
    seen_ = nullptr;
    for (size_t i = 0; i < chat.messages.size(); ++i) {
        const auto edits = chat.messages[i].planEdits;
        if (edits == nullptr)
            continue;
        edits->seen = nullptr;
        edits->before = Offer::none;
        if (edits->offer == Offer::none || edits->offer == Offer::recalculating)
            continue;
        edits->offer = Offer::none; // the plan was judged against the project that is going away
        showOffer(i);
    }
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
    note.setContent(kind, edits.offer == Offer::recalculating ? juce::String(kRecalculatingLine) : edits.line, cost,
                    cost == "Free" ? "Up to " + juce::String(FreeRetryCount::kFreeADay) + " a day are free"
                                   : "Recalculating counts as one use");
}

void AIChatComponent::EditWatch::announce(const juce::String& text) const {
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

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
