#include "AIChatComponentWordReply.h"
#include "AIChatComponentSelection.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"

namespace synth {

// Concern: replying to highlighted words -- the box that opens beside them, the chips and marks that hold the replies
// until the message goes, and the text a request carries to the model apart from the text that routes it.

namespace {
constexpr double kRowEaseMs = 160.0; // a second chip row's arrival and leaving, as the chips' own fade
constexpr double kRowEaseReducedMs = 80.0;
} // namespace

AIChatComponent::WordReplies::WordReplies(AIChatComponent& owner)
    : chat(owner)
    , chipRow(std::make_unique<ChatChipRow>(
          ChatChipRow::Look{"aiWordReplies", "Replies to quoted words", "aiWordReplyChip", "aiWordReplyRemove",
                            "aiWordRepliesMore", "Remove this reply", paintWordReplyNote})) {
    chat.addChildComponent(*chipRow);
    chipRow->onLayoutChanged = [this] { chat.resized(); };
    chipRow->onOpen = [this](int index) {
        if (index >= 0 && index < chipCount())
            openBox(chips_[(size_t)index].sourceId, chips_[(size_t)index].range, index);
    };
    chipRow->onRemove = [this](int index) { remove(index); };
    chipRow->onLit = [this](int index) {
        hoveredChip_ = index;
        refreshMarks();
    };
    synth::testmode::setStateProvider(*chipRow, [this](juce::DynamicObject& into) {
        into.setProperty("boxOpen", boxOpen_);
        into.setProperty("boxQuote", boxQuote());
        into.setProperty("boxReply", box() != nullptr ? box()->reply() : juce::String());
        into.setProperty("chips", chipCount());
        into.setProperty("chipTexts", chipTexts());
        into.setProperty("marked", markedCount());
        into.setProperty("litQuote", litQuote());
        into.setProperty("lastRequest", lastModel_);
    });
}

AIChatComponent::WordReplies::~WordReplies() {
    if (content_ != nullptr)
        content_->onGone = nullptr; // its window may outlive the chat
}

void AIChatComponent::WordReplies::openBox(std::int64_t id, juce::Range<int> range, int editIndex) {
    const int index = chat.cardReply_->indexOf(id);
    if (index < 0)
        return;
    const bool editing = editIndex >= 0 && editIndex < chipCount();
    const auto& text = chat.messages[(size_t)index].text;
    range = range.getIntersectionWith({0, text.length()});
    const auto quote = editing ? chips_[(size_t)editIndex].quote
                               : wordreply::oneLine(text.substring(range.getStart(), range.getEnd()));
    if (quote.isEmpty())
        return;
    closeBox();
    boxFor_ = {id, range, quote};
    boxOpen_ = true;
    const unsigned generation = ++boxGeneration_;
    auto content = std::make_unique<WordReplyBox>(quote, editing ? chips_[(size_t)editIndex].reply : juce::String());
    content_ = content.get();
    juce::Component::SafePointer<AIChatComponent> safeChat(&chat);
    const wordreply::Item base{id, range, quote, {}};
    content->onGone = [safeChat, generation] {
        if (auto* self = safeChat.getComponent())
            self->wordReplies_->boxGone(generation);
    };
    content->onAdd = [safeChat, base, editIndex](const juce::String& reply) {
        if (auto* self = safeChat.getComponent()) {
            auto item = base;
            item.reply = reply;
            self->wordReplies_->closeBox();
            self->wordReplies_->add(item, editIndex);
            self->inputField.grabKeyboardFocus();
        }
    };
    content->onSend = [safeChat, base, editIndex](const juce::String& reply) {
        if (auto* self = safeChat.getComponent()) {
            auto item = base;
            item.reply = reply;
            self->wordReplies_->sendAlone(item, editIndex);
        }
    };
    refreshMarks();
    synth::ui::launchPopover(std::move(content), areaOf(id, range), &chat);
}

void AIChatComponent::WordReplies::boxGone(unsigned generation) {
    if (generation != boxGeneration_)
        return;
    boxOpen_ = false;
    refreshMarks();
}

bool AIChatComponent::WordReplies::closeBox() {
    if (!boxOpen_)
        return false;
    boxOpen_ = false;
    if (content_ != nullptr)
        synth::ui::closeHostingWindow(*content_);
    refreshMarks();
    return true;
}

juce::Rectangle<int> AIChatComponent::WordReplies::areaOf(std::int64_t id, juce::Range<int> range) {
    for (auto* child : chat.messageList.getChildren())
        if (auto* target = dynamic_cast<WordReplyTarget*>(child); target != nullptr && target->wordMessageId() == id)
            if (auto* text = target->wordText()) {
                auto rect = text->getTextBounds(range).getBounds();
                if (rect.isEmpty())
                    rect = text->getLocalBounds();
                return text->localAreaToGlobal(rect);
            }
    return chat.getScreenBounds().withSizeKeepingCentre(1, 1);
}

void AIChatComponent::WordReplies::add(wordreply::Item item, int editIndex) {
    if (editIndex >= 0 && editIndex < chipCount())
        chips_[(size_t)editIndex] = std::move(item);
    else
        chips_.push_back(std::move(item));
    syncRow();
}

void AIChatComponent::WordReplies::remove(int index) {
    if (index < 0 || index >= chipCount())
        return;
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    chips_.erase(chips_.begin() + index);
    syncRow();
    if (hadKeys)
        chat.selection_->focusAfterRemoval(ChipGroup::words, index);
}

void AIChatComponent::WordReplies::clear() {
    closeBox();
    chips_.clear();
    armed_ = {};
    current_ = {};
    sentLit_ = {};
    syncRow();
}

void AIChatComponent::WordReplies::syncRow() {
    hoveredChip_ = -1;
    std::vector<ChatChipRow::Entry> entries;
    for (const auto& chip : chips_) {
        const auto text = wordreply::oneLine(chip.reply);
        const auto quote = wordreply::oneLine(chip.quote);
        entries.push_back({text, "Reply on " + quote, "\"" + quote + "\": " + text + " (Return edits it)"});
    }
    chipRow->setEntries(entries);
    refreshMarks();
    chat.resized();
}

bool AIChatComponent::WordReplies::sendAlone(const wordreply::Item& item, int editIndex) {
    if (chat.isWaitingForResponse || chat.projectLoading_)
        return false;
    closeBox();
    if (editIndex >= 0 && editIndex < chipCount())
        remove(editIndex);
    armed_ = {{item}, {}};
    chat.sendRequest(item.reply, true, 0);
    return true;
}

juce::String AIChatComponent::WordReplies::armChips(const juce::String& field) {
    armed_ = {chips_, field};
    chips_.clear();
    syncRow();
    return wordreply::ownWords(armed_.items, field);
}

void AIChatComponent::WordReplies::arm(const std::shared_ptr<const wordreply::Sent>& sent) {
    armed_ = sent != nullptr ? *sent : wordreply::Sent{};
}

void AIChatComponent::WordReplies::beginRequest() {
    current_ = std::move(armed_);
    armed_ = {};
}

std::shared_ptr<const wordreply::Sent> AIChatComponent::WordReplies::snapshot() const {
    return current_.items.empty() ? nullptr : std::make_shared<const wordreply::Sent>(current_);
}

juce::String AIChatComponent::WordReplies::bubbleText(const juce::String& routing) const {
    return current_.items.empty() ? routing : current_.field;
}

void AIChatComponent::WordReplies::stamp(AIChatComponent::MessageData& m) const {
    m.wordReplies =
        current_.items.empty() ? nullptr : std::make_shared<const std::vector<wordreply::Item>>(current_.items);
}

juce::String AIChatComponent::WordReplies::modelText(const juce::String& routing) {
    // Innermost the selection, then the quotes, then the card: replayMessagesFrom peels them in that order's reverse.
    lastModel_ = chat.cardReply_->modelText(
        wordreply::build(current_.items, chat.selection_->wrap(current_.items.empty() ? routing : current_.field)));
    return lastModel_;
}

WordReplyHooks AIChatComponent::WordReplies::hooksFor(const AIChatComponent::MessageData& m) {
    WordReplyHooks hooks;
    if (m.notice)
        return hooks;
    juce::Component::SafePointer<AIChatComponent> safeChat(&chat);
    const auto id = m.id;
    hooks.onReplyTo = [safeChat, id](juce::Range<int> range) {
        if (auto* self = safeChat.getComponent())
            self->wordReplies_->openBox(id, range);
    };
    hooks.marks = [safeChat, id]() -> std::vector<WordMark> {
        auto* self = safeChat.getComponent();
        return self != nullptr ? self->wordReplies_->marksFor(id) : std::vector<WordMark>();
    };
    if (m.role == "user" && m.wordReplies != nullptr)
        hooks.onQuoteHover = [safeChat, id](const wordreply::Item& item, bool over) {
            if (auto* self = safeChat.getComponent())
                self->wordReplies_->setSentLit(item, over, id);
        };
    return hooks;
}

std::vector<WordMark> AIChatComponent::WordReplies::marksFor(std::int64_t id) const {
    std::vector<WordMark> marks;
    for (int i = 0; i < chipCount(); ++i)
        if (chips_[(size_t)i].sourceId == id)
            marks.push_back({chips_[(size_t)i].range, i == hoveredChip_});
    if (sentLit_.id == id)
        marks.push_back({sentLit_.range, true});
    if (boxOpen_ && boxFor_.id == id)
        marks.push_back({boxFor_.range, false});
    return marks;
}

void AIChatComponent::WordReplies::refreshMarks() {
    for (auto* child : chat.messageList.getChildren())
        if (auto* target = dynamic_cast<WordReplyTarget*>(child))
            target->refreshWordMarks();
}

AIChatComponent::WordReplies::Lit AIChatComponent::WordReplies::locate(const wordreply::Item& item,
                                                                       std::int64_t inMessage) const {
    const auto quote = wordreply::oneLine(item.quote);
    const int own = chat.cardReply_->indexOf(item.sourceId);
    if (own >= 0 && quote.isNotEmpty()) {
        const auto& text = chat.messages[(size_t)own].text;
        if (item.range.getEnd() <= text.length() &&
            wordreply::oneLine(text.substring(item.range.getStart(), item.range.getEnd())) == quote)
            return {item.sourceId, item.range, quote};
    }
    // A reloaded chat keeps the words and not where they were: find them in an earlier message.
    for (int i = chat.cardReply_->indexOf(inMessage) - 1; i >= 0 && quote.isNotEmpty(); --i) {
        const auto& text = chat.messages[(size_t)i].text;
        if (const int at = text.indexOf(quote); at >= 0)
            return {chat.messages[(size_t)i].id, {at, at + quote.length()}, quote};
    }
    return {};
}

void AIChatComponent::WordReplies::setSentLit(const wordreply::Item& item, bool lit, std::int64_t inMessage) {
    sentLit_ = lit ? locate(item, inMessage) : Lit{};
    refreshMarks();
}

juce::String AIChatComponent::WordReplies::litQuote() const {
    return hoveredChip_ >= 0 && hoveredChip_ < chipCount() ? chips_[(size_t)hoveredChip_].quote : sentLit_.quote;
}

juce::String AIChatComponent::WordReplies::chipTexts() const {
    juce::StringArray texts;
    for (const auto& chip : chips_)
        texts.add(chip.reply);
    return texts.joinIntoString(" | ");
}

// The card quote chip, the reply chips and the selection chips flow as one list, so together they take at most two
// rows of the chat, or as many as the points need.
chipflow::Plan AIChatComponent::WordReplies::flow(int width) const {
    std::vector<int> widths;
    std::vector<bool> always, early;
    int moreBefore = -1; // "+n" sits after the added chips
    if (chat.cardReply_->strip->isVisible()) {
        widths.push_back(chat.cardReply_->strip->preferredWidth());
        always.push_back(false);
        early.push_back(false);
    }
    for (const auto* row : {chipRow.get(), chat.selection_->chipRow.get()})
        if (row->isVisible()) {
            if (row->leadingEarly() > 0)
                moreBefore = (int)widths.size() + row->leadingEarly();
            const auto first = row->chipsEarly();
            early.insert(early.end(), first.begin(), first.end());
            const auto own = row->chipWidths(width);
            widths.insert(widths.end(), own.begin(), own.end());
            const auto kept = row->chipsAlwaysShown();
            always.insert(always.end(), kept.begin(), kept.end());
        }
    return chipflow::plan(widths, width, ChatChipRow::kChipGap, ChatChipRow::kMinChipWidth, ChatChipRow::kMoreWidth,
                          always, moreBefore, early);
}

// Rows past the first arrive and leave on an ease, so the message list never jumps; off screen it is there at once.
void AIChatComponent::WordReplies::easeRows(int rows) {
    const auto target = (float)juce::jmax(0, rows - 1);
    if (target == rowsTarget_)
        return;
    rowsTarget_ = target;
    if (!synth::ui::FadeVisibility::canAnimateIn(&chat)) {
        rowsAnim_.stop(chat.vblankUpdater);
        extraRows_ = target;
        return;
    }
    const float from = extraRows_;
    rowsAnim_.start(
        chat.vblankUpdater, synth::ui::motionMs(kRowEaseMs, kRowEaseReducedMs), synth::ui::easeOutCubic,
        [this, from, target](float t) {
            extraRows_ = from + (target - from) * t;
            chat.resized();
        },
        [this, target] {
            extraRows_ = target;
            chat.resized();
        });
}

int AIChatComponent::WordReplies::slotHeight(int width) {
    const int base =
        juce::jmax(chipRow->slotHeight(), chat.cardReply_->slotHeight(), chat.selection_->chipRow->slotHeight());
    if (base <= 0) {
        rowsAnim_.stop(chat.vblankUpdater);
        extraRows_ = rowsTarget_ = 0.0f;
        return 0;
    }
    easeRows(flow(width).rows);
    // The rows below the first fade with the chips themselves: their share follows the first row's.
    const float shown = (float)base / (float)(ChatChipRow::kHeight + ChatChipRow::kGap);
    return base + juce::roundToInt(extraRows_ * (float)(ChatChipRow::kHeight + ChatChipRow::kChipGap) * shown);
}

void AIChatComponent::WordReplies::placeRow(juce::Rectangle<int> area) {
    const auto plan = flow(area.getWidth());
    constexpr int kStep = ChatChipRow::kHeight + ChatChipRow::kChipGap;
    const auto rectOf = [](const chipflow::Slot& slot) {
        return slot.shown ? juce::Rectangle<int>(slot.x, slot.row * kStep, slot.width, ChatChipRow::kHeight)
                          : juce::Rectangle<int>();
    };
    size_t next = 0;
    if (chat.cardReply_->strip->isVisible() && next < plan.slots.size()) {
        const auto place = rectOf(plan.slots[next++]);
        chat.cardReply_->placeStrip({area.getX() + place.getX(), area.getY() + place.getY(), place.getWidth(),
                                     juce::jmin(area.getHeight(), ChatChipRow::kHeight + ChatChipRow::kGap)});
    }
    // "+n" counts every chip left out, and shows once: in the selection's row when that one has some (it can open a
    // list of them), else in the first group that has.
    struct Placed {
        ChatChipRow* row = nullptr;
        std::vector<juce::Rectangle<int>> places;
        int cut = 0, items = 0; // chips left out, and the things they stand for
    };
    std::vector<Placed> placed;
    for (auto* row : {chipRow.get(), chat.selection_->chipRow.get()}) {
        row->setBounds(area);
        if (!row->isVisible())
            continue;
        Placed p{row, {}, 0, 0};
        for (int i = 0; i < row->count() && next < plan.slots.size(); ++i) {
            const auto& slot = plan.slots[next++];
            if (!slot.shown) {
                ++p.cut;
                p.items += row->itemsOf(i);
            }
            p.places.push_back(rectOf(slot));
        }
        placed.push_back(std::move(p));
    }
    const Placed* counter = nullptr;
    for (const auto& p : placed)
        if (p.cut > 0 && (counter == nullptr || p.row == chat.selection_->chipRow.get()))
            counter = &p;
    ChatChipRow::Change change;
    for (auto& p : placed) {
        const bool here = &p == counter;
        // The list's things are counted one by one; anything else cut counts as one each.
        const int count = here ? p.items + plan.hidden - p.cut : 0;
        change |= p.row->setLayout(
            std::move(p.places),
            here ? juce::Rectangle<int>(plan.moreX, plan.moreRow * kStep, ChatChipRow::kMoreWidth, ChatChipRow::kHeight)
                 : juce::Rectangle<int>(),
            count);
    }
    for (auto* row : {chipRow.get(), chat.selection_->chipRow.get()})
        row->play(change);
}

} // namespace synth
