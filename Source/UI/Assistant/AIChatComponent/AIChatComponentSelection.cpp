#include "AIChatComponentSelection.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentWordReply.h"
#include "AIChatTitleBar.h"
#include "AddContextButton.h"
#include "ChatAtNames.h"
#include "ChatFieldDrop.h"
#include "TestMode/TestModeStateProvider.h"
#include <algorithm>

namespace synth {

// Concern: the selection as context -- reading what is selected in the project while the panel shows, the chips that
// name it above the request field, which kinds are hidden after a Send or an x, and the selection a request carries
// apart from the words that route it.

namespace {
constexpr int kPollHz = 5; // a selection made elsewhere shows within a fifth of a second; nothing runs while hidden

// A dashed square, the marquee a selection is drawn with, at the chip's left end.
void paintSelectionGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    juce::Path square;
    square.addRoundedRectangle(area.reduced(1.5f), 2.0f);
    juce::Path dashed;
    const float dashes[] = {2.5f, 1.5f};
    juce::PathStrokeType(1.2f).createDashedStroke(dashed, square, dashes, 2);
    g.setColour(colour);
    g.fillPath(dashed);
}

void replaceKind(std::vector<selectionctx::Part>& parts, const selectionctx::Part& part) {
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const auto& p) { return p.kind == part.kind; }),
                parts.end());
    parts.push_back(part);
}
} // namespace

AIChatComponent::SelectionChips::SelectionChips(AIChatComponent& owner)
    : chat(owner)
    , chipRow(std::make_unique<ChatChipRow>(ChatChipRow::Look{
          "aiSelectionChips", "Selection that goes with the message", "aiSelectionChip", "aiSelectionChipRemove",
          "aiSelectionChipsMore", "Remove this from the message", paintSelectionGlyph})) {
    chat.addChildComponent(*chipRow);
    chipRow->onLayoutChanged = [this] { chat.resized(); };
    chipRow->onRemove = [this](int index) { remove(index); };
    chipRow->onLit = [this](int index) { relightPoint(index); };
    addContext = std::make_unique<AddContextButton>();
    chat.addAndMakeVisible(*addContext);
    installContextMenu();
    installFieldContext();
    synth::testmode::setStateProvider(*chipRow, [this](juce::DynamicObject& into) {
        into.setProperty("chips", (int)shown_.parts.size());
        into.setProperty("chipTexts", chipTexts());
        into.setProperty("live", selectionctx::sentLine(live_));
        into.setProperty("hidden", shown_.empty() && !live_.empty());
        into.setProperty("dismissed", (int)hidden_.size());
        into.setProperty("polling", isTimerRunning());
        into.setProperty("asks", asks_);
        into.setProperty("fieldHasKeys", chat.inputField.hasKeyboardFocus(true));
        into.setProperty("lastRequest", chat.wordReplies_->lastModelText());
        into.setProperty("points", pointTexts());
        into.setProperty("added", addedTexts());
    });
}

AIChatComponent::SelectionChips::~SelectionChips() { stopTimer(); }

void AIChatComponent::SelectionChips::refreshTooltips() {
    sync();
    addContext->refreshTooltip();
}

void AIChatComponent::askAboutSelection(const std::optional<selectionctx::Part>& pinned) {
    selection_->askAbout(pinned);
}

void AIChatComponent::setSelectionProvider(std::function<selectionctx::Snapshot()> provider) {
    selection_->setProvider(std::move(provider));
}

void AIChatComponent::SelectionChips::setProvider(std::function<selectionctx::Snapshot()> provider) {
    provider_ = std::move(provider);
    syncTimer();
    poll();
}

void AIChatComponent::SelectionChips::syncTimer() {
    // Visible, not showing: the panel is shown with setVisible before its window is, and a hidden window shows no
    // panel anyway. A panel the user closed costs nothing.
    if (chat.isVisible() && provider_ != nullptr) {
        if (!isTimerRunning()) {
            startTimerHz(kPollHz);
            poll();
        }
    } else {
        stopTimer();
    }
}

void AIChatComponent::SelectionChips::poll() {
    auto now = provider_ != nullptr ? provider_() : selectionctx::Snapshot{};
    if (now == live_)
        return;
    live_ = std::move(now);
    // A kind whose selection changed (or went) since it was sent or removed shows again.
    hidden_.erase(std::remove_if(hidden_.begin(), hidden_.end(),
                                 [this](const auto& part) {
                                     return std::find(live_.parts.begin(), live_.parts.end(), part) ==
                                            live_.parts.end();
                                 }),
                  hidden_.end());
    sync();
}

void AIChatComponent::SelectionChips::sync() {
    shown_ = {};
    for (const auto& part : live_.parts)
        if (std::find(hidden_.begin(), hidden_.end(), part) == hidden_.end())
            shown_.parts.push_back(part);
    // What the user asked about by name is no selection, so the poll never reads it away: it stays after the live
    // parts until it is sent or removed.
    if (pinned_.size() > 0)
        shown_.parts.push_back({selectionctx::Kind::pinned, selectionctx::joinNames(pinned_)});
    for (const auto& point : points_)
        shown_.parts.push_back(point);
    for (const auto& part : added_)
        shown_.parts.push_back(part);
    // Same kinds with other names change the chips' words in place: a chip never blinks empty while the selection
    // moves, and one holding the keys keeps them.
    chipRow->setEntries(entries());
    chat.resized();
}

std::vector<ChatChipRow::Entry> AIChatComponent::SelectionChips::entries() const {
    const auto key = chat.titleBar != nullptr ? chat.titleBar->askSelectionKeyText() : juce::String();
    const juce::String back = key.isNotEmpty() ? " (" + key + " brings it back)" : juce::String();
    std::vector<ChatChipRow::Entry> out;
    for (const auto& part : shown_.parts) {
        const auto named = part.kind == selectionctx::Kind::cards ? part.full : selectionctx::chipText(part);
        if (part.kind == selectionctx::Kind::point) {
            out.push_back({part.full, "Point " + juce::String(part.number) + ": " + part.full,
                           selectionctx::fullText(part) +
                               ". Goes with your next message; Backspace removes it. Hover to light it in the project",
                           part.number});
            continue;
        }
        if (selectionctx::isAdded(part.kind)) {
            out.push_back({selectionctx::chipText(part), "Added: " + named,
                           selectionctx::fullText(part) + ". Goes with your next message; Backspace removes it"});
            continue;
        }
        out.push_back({selectionctx::chipText(part), "Selection: " + named,
                       selectionctx::fullText(part) + ". Goes with your next message; Backspace removes it" + back});
    }
    return out;
}

void AIChatComponent::SelectionChips::remove(int index) {
    if (index < 0 || index >= (int)shown_.parts.size())
        return;
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    const auto removed = shown_.parts[(size_t)index];
    if (removed.kind == selectionctx::Kind::point) {
        removePoint(removed.number);
        if (points.removed)
            points.removed(removed.number);
        if (hadKeys)
            focusAfterRemoval(ChipGroup::selection, index);
        return;
    }
    if (selectionctx::isAdded(removed.kind))
        added_.erase(std::remove(added_.begin(), added_.end(), removed), added_.end());
    else if (removed.kind == selectionctx::Kind::pinned)
        pinned_.clear();
    else
        replaceKind(hidden_, shown_.parts[(size_t)index]);
    sync();
    if (hadKeys)
        focusAfterRemoval(ChipGroup::selection, index);
}

void AIChatComponent::SelectionChips::askAbout(const std::optional<selectionctx::Part>& pinned) {
    ++asks_;
    hidden_.clear();
    if (pinned && pinned->kind == selectionctx::Kind::pinned && pinned->full.isNotEmpty() &&
        !pinned_.contains(pinned->full))
        pinned_.add(pinned->full);
    live_ = {}; // read afresh, so the chips show whatever is selected now
    poll();
    sync();
    ++chat.inputFocusRequests_;
    chat.inputField.grabKeyboardFocus();
}

void AIChatComponent::SelectionChips::clear() {
    hidden_.clear();
    pinned_.clear();
    points_.clear();
    added_.clear();
    litPoint_ = 0;
    if (points.cleared)
        points.cleared();
    armed_ = {};
    current_ = {};
    sync();
}

void AIChatComponent::SelectionChips::armChips() {
    poll();
    armed_ = shown_;
    for (const auto& part : shown_.parts)
        if (part.kind != selectionctx::Kind::pinned && part.kind != selectionctx::Kind::point &&
            !selectionctx::isAdded(part.kind))
            replaceKind(hidden_, part);
    pinned_.clear(); // a sent pin travels in armed_
    added_.clear();  // and so do the added presets, samples and project
    const bool carriesPoints = !points_.empty();
    points_.clear(); // and so do the points: their outlines stay in the project, their chips leave
    sync();
    if (points.sent)
        points.sent(carriesPoints);
}

void AIChatComponent::SelectionChips::arm(const std::shared_ptr<const selectionctx::Snapshot>& sent) {
    armed_ = sent != nullptr ? *sent : selectionctx::Snapshot{};
}

void AIChatComponent::SelectionChips::beginRequest() {
    current_ = std::move(armed_);
    armed_ = {};
}

std::shared_ptr<const selectionctx::Snapshot> AIChatComponent::SelectionChips::snapshot() const {
    return current_.empty() ? nullptr : std::make_shared<const selectionctx::Snapshot>(current_);
}

void AIChatComponent::SelectionChips::stamp(AIChatComponent::MessageData& m) const { m.selection = snapshot(); }

int AIChatComponent::SelectionChips::nextPointNumber() const {
    for (int number = 1; number <= selectionctx::kMaxPoints; ++number)
        if (std::none_of(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }))
            return number;
    return 0;
}

bool AIChatComponent::SelectionChips::addPoint(int number, const juce::String& full) {
    const auto part = selectionctx::pointPart(number, full);
    if (!part || std::any_of(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }))
        return false;
    points_.push_back(*part);
    std::sort(points_.begin(), points_.end(), [](const auto& a, const auto& b) { return a.number < b.number; });
    sync();
    return true;
}

void AIChatComponent::SelectionChips::removePoint(int number) {
    points_.erase(
        std::remove_if(points_.begin(), points_.end(), [number](const auto& p) { return p.number == number; }),
        points_.end());
    if (litPoint_ == number)
        litPoint_ = 0;
    sync();
}

juce::String AIChatComponent::SelectionChips::pointTexts() const {
    juce::StringArray all;
    for (const auto& point : points_)
        all.add(juce::String(point.number) + ":" + point.full);
    return all.joinIntoString("|");
}

void AIChatComponent::SelectionChips::relightPoint(int index) {
    const int number =
        index >= 0 && index < (int)shown_.parts.size() && shown_.parts[(size_t)index].kind == selectionctx::Kind::point
            ? shown_.parts[(size_t)index].number
            : 0;
    if (number == litPoint_)
        return;
    const int before = litPoint_;
    litPoint_ = number;
    if (points.lit) {
        if (before > 0)
            points.lit(before, false);
        if (number > 0)
            points.lit(number, true);
    }
}

void AIChatComponent::SelectionChips::placeAddContext(juce::Rectangle<int>& row) {
    constexpr int kSendRowHeight = 40; // the row's resting height: the button sits centred on its bottom line
    constexpr int kGap = 4;
    auto slot = row.removeFromLeft(AddContextButton::kSize);
    row.removeFromLeft(kGap);
    addContext->setBounds(
        slot.removeFromBottom(kSendRowHeight).withSizeKeepingCentre(AddContextButton::kSize, AddContextButton::kSize));
}

void AIChatComponent::SelectionChips::focusAfterRemoval(ChipGroup group, int index) {
    // The line reads card quote, reply chips, selection chips; the keys go to the chip that took the removed one's
    // place, else the first chip of the next group, else the request field.
    auto& words = *chat.wordReplies_->chipRow;
    bool moved = false;
    if (group == ChipGroup::card)
        moved = words.focusChip(0) || chipRow->focusChip(0);
    else if (group == ChipGroup::words)
        moved = words.focusChip(index) || chipRow->focusChip(0);
    else
        moved = chipRow->focusChip(index);
    if (!moved) {
        ++chat.inputFocusRequests_;
        chat.inputField.grabKeyboardFocus();
    }
}

} // namespace synth
