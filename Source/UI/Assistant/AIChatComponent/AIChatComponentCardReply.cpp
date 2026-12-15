#include "AIChatComponentCardReply.h"
#include "AIChatComponentSelection.h"
#include "TestMode/TestModeStateProvider.h"

namespace synth {

// Concern: replying on an AI card -- which messages are cards, the quote and its anchor, the context a reply sends to
// the model and the scrolling and lighting that tie an answer to the card it builds on.

namespace {
constexpr int kDetailMaxChars = 600;
constexpr int kHeadRoom = 12; // clear space left above a card's head when the chat scrolls to it

juce::String changeRowText(const PlanChangeRow& row) {
    juce::StringArray parts{row.part, row.setting};
    parts.add(row.before.isNotEmpty() ? row.before + " -> " + row.after : row.after);
    parts.removeEmptyStrings();
    return parts.joinIntoString(" ");
}

bool songCardIsTarget(const SongSession& song) {
    return song.phase == SongSession::Phase::ready || song.phase == SongSession::Phase::built;
}
} // namespace

AIChatComponent::CardReply::CardReply(AIChatComponent& owner)
    : chat(owner)
    , strip(std::make_unique<ReplyQuoteStrip>()) {
    chat.addChildComponent(*strip);
    strip->onClose = [this] { drop(); };
    strip->onRemoveKey = [this] {
        drop();
        chat.selection_->focusAfterRemoval(ChipGroup::card, 0);
    };
    strip->onLayoutChanged = [this] { chat.resized(); };
    synth::testmode::setStateProvider(*strip, [this](juce::DynamicObject& into) {
        into.setProperty("quote", quoteText());
        into.setProperty("litCard", litTitle());
        into.setProperty("lastRequest", lastModel);
    });
}

AIChatComponent::CardReply::~CardReply() = default;

bool AIChatComponent::CardReply::isTarget(const MessageData& m) {
    if (m.notice)
        return false;
    if (m.song)
        return songCardIsTarget(*m.song);
    return m.planOk && m.planJson.isNotEmpty();
}

juce::String AIChatComponent::CardReply::titleOf(const MessageData& m) {
    if (m.song)
        return m.song->reply.plan.title.isNotEmpty() ? m.song->reply.plan.title : juce::String("Your song");
    const int changes = (int)m.planRows.size();
    if (changes == 0)
        return "Edit plan";
    return "Edit plan" + juce::String::fromUTF8(" \xc2\xb7 ") + juce::String(changes) +
           (changes == 1 ? " change" : " changes");
}

// The names of the tracks a plan builds (addTrack / addInstrumentTrack) or places things on (any op's "track" name), in
// first-seen order.
static juce::StringArray tracksNamedBy(const juce::String& planJson) {
    juce::StringArray names;
    const auto plan = juce::JSON::parse(planJson);
    if (const auto* ops = plan.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            const auto kind = op.getProperty("op", {}).toString();
            const auto built =
                kind == "addTrack" || kind == "addInstrumentTrack" ? op.getProperty("name", {}) : juce::var();
            for (const auto& value : {built, op.getProperty("track", {})})
                if (value.isString() && value.toString().trim().isNotEmpty())
                    names.addIfNotAlreadyThere(value.toString().trim());
        }
    return names;
}

cardreply::Quote AIChatComponent::CardReply::quoteOf(const MessageData& m) {
    cardreply::Quote quote;
    quote.title = titleOf(m);
    if (m.song) {
        const auto& plan = m.song->reply.plan;
        juce::StringArray facts;
        if (plan.genre.isNotEmpty())
            facts.add(plan.genre);
        if (plan.bpm > 0)
            facts.add(juce::String(plan.bpm) + " BPM");
        if (plan.key.isNotEmpty())
            facts.add(plan.key);
        juce::StringArray names;
        for (const auto& track : plan.tracks)
            names.add(track.name);
        facts.add(juce::String((int)plan.tracks.size()) + " tracks (" + names.joinIntoString(", ") + ")");
        quote.song = true;
        quote.detail = quote.title + ": " + facts.joinIntoString(", ");
    } else {
        juce::StringArray lines;
        for (const auto& row : m.planRows)
            lines.add(changeRowText(row));
        // The rows stand in for the patch phase's sentence (the first planPatchLines lines).
        for (int i = m.planRows.empty() ? 0 : m.planPatchLines; i < m.planPreviewLines.size(); ++i)
            lines.add(m.planPreviewLines[i]);
        quote.detail = lines.joinIntoString("; ");
        quote.tracks = tracksNamedBy(m.planJson);
    }
    if (quote.detail.length() > kDetailMaxChars)
        quote.detail = quote.detail.substring(0, kDetailMaxChars);
    return quote;
}

int AIChatComponent::CardReply::indexOf(std::int64_t id) const {
    if (id == 0)
        return -1;
    for (size_t i = 0; i < chat.messages.size(); ++i)
        if (chat.messages[i].id == id)
            return (int)i;
    return -1;
}

void AIChatComponent::CardReply::begin(std::int64_t id) {
    const int index = indexOf(id);
    if (index < 0 || !isTarget(chat.messages[(size_t)index]))
        return;
    quoteId = id;
    strip->show(titleOf(chat.messages[(size_t)index]));
    syncLit();
    chat.resized();
    chat.inputField.grabKeyboardFocus();
}

bool AIChatComponent::CardReply::drop() {
    if (quoteId == 0)
        return false;
    const bool hadKeys = strip->hasKeyboardFocus(true);
    quoteId = 0;
    strip->hide();
    syncLit();
    if (hadKeys)
        chat.inputField.grabKeyboardFocus();
    return true;
}

void AIChatComponent::CardReply::clear() {
    anchor = 0;
    hoverLit = 0;
    drop();
    syncLit();
}

void AIChatComponent::CardReply::setAnchor(std::int64_t id) { anchor = indexOf(id) >= 0 ? id : 0; }

juce::String AIChatComponent::CardReply::modelText(const juce::String& userText) {
    const int index = indexOf(anchor);
    lastModel = index < 0 ? userText : cardreply::build(quoteOf(chat.messages[(size_t)index]), userText);
    return lastModel;
}

int AIChatComponent::CardReply::anchoredWaitingPlan() const {
    const int index = indexOf(anchor);
    if (index < 0)
        return -1;
    const auto& song = chat.messages[(size_t)index].song;
    return song != nullptr && song->phase == SongSession::Phase::ready ? index : -1;
}

void AIChatComponent::CardReply::stamp(MessageData& m) const {
    const int index = indexOf(anchor);
    if (index < 0)
        return;
    m.replyToId = anchor;
    m.replyTitle = titleOf(chat.messages[(size_t)index]);
}

CardReplyHooks AIChatComponent::CardReply::hooksFor(const MessageData& m) {
    CardReplyHooks hooks;
    juce::Component::SafePointer<AIChatComponent> safeChat(&chat);
    const auto id = m.id;
    const auto target = m.replyToId;
    if (isTarget(m))
        hooks.onReply = [safeChat, id] {
            if (auto* self = safeChat.getComponent())
                self->cardReply_->begin(id);
        };
    if (target != 0 && m.role == "assistant" && m.replyTitle.isNotEmpty()) {
        hooks.onTargetHover = [safeChat, target](bool over) {
            if (auto* self = safeChat.getComponent()) {
                self->cardReply_->hoverLit = over ? target : 0;
                self->cardReply_->syncLit();
            }
        };
        // Scrolling can rebuild the list, which deletes the link that was pressed: it runs a turn later.
        hooks.onTargetClick = [safeChat, target] {
            juce::MessageManager::callAsync([safeChat, target] {
                if (auto* self = safeChat.getComponent())
                    self->cardReply_->showCard(target);
            });
        };
    }
    return hooks;
}

CardReplyTarget* AIChatComponent::CardReply::targetFor(std::int64_t id) const {
    for (auto* child : chat.messageList.getChildren())
        if (auto* target = dynamic_cast<CardReplyTarget*>(child); target != nullptr && target->replyMessageId() == id)
            return target;
    return nullptr;
}

void AIChatComponent::CardReply::syncLit() {
    for (auto* child : chat.messageList.getChildren())
        if (auto* target = dynamic_cast<CardReplyTarget*>(child))
            target->setCardLit(isLit(target->replyMessageId()));
}

juce::String AIChatComponent::CardReply::litTitle() const {
    for (const auto& m : chat.messages)
        if (isLit(m.id))
            return titleOf(m);
    return {};
}

void AIChatComponent::CardReply::showCard(std::int64_t id) {
    const int index = indexOf(id);
    if (index < 0)
        return;
    if ((size_t)index < chat.firstBuiltMessage_) {
        chat.firstBuiltMessage_ = (size_t)index;
        chat.updateChatDisplay();
    }
    for (auto* child : chat.messageList.getChildren())
        if (auto* target = dynamic_cast<CardReplyTarget*>(child); target != nullptr && target->replyMessageId() == id) {
            chat.viewport.setViewPosition(0, juce::jmax(0, child->getY() + target->cardHeadY() - kHeadRoom));
            return;
        }
}

} // namespace synth
