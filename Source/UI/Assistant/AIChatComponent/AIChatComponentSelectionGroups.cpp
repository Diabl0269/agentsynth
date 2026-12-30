#include "AIChatComponentSelection.h"
#include "AIChatTitleBar.h"
#include "ChatChipList.h"
#include "UI/Layout/PopupHost.h"
#include <algorithm>

namespace synth {

struct AIChatComponent::SelectionChips::ListPopover {
    synth::ui::PopoverSlot slot;
};

// Concern: the chips the shown parts make -- one per kind of pin, the words of each, what an x takes off, what a chip
// lights in the project, and the list a group or "+n" opens (docs/ai/chat-pins.md).

namespace {
using ThingKind = selectionctx::Kind;
using selectionctx::Part;

// A pinned card goes by its own name: "Selected:" is the live selection's word.
juce::String pinText(const Part& part) {
    return part.kind == ThingKind::cards ? "Card: " + part.full : selectionctx::chipText(part);
}

juce::String namesOf(const std::vector<Part>& parts) {
    juce::StringArray names;
    for (const auto& part : parts)
        names.add(chipgroups::itemName(part));
    return names.joinIntoString(parts.front().kind == ThingKind::clips ? "; " : ", ");
}

auto markOf(ThingKind kind) {
    return [kind](juce::Graphics& g, juce::Rectangle<float> box, const synth::theme::Colors& colours) {
        chipgroups::paintMark(g, kind, box, colours);
    };
}
} // namespace

juce::String AIChatComponent::SelectionChips::pinTexts() const {
    juce::StringArray all;
    for (const auto& part : pinsShown_)
        all.add(pinText(part));
    return all.joinIntoString("|");
}

ChatChipRow::Entry AIChatComponent::SelectionChips::pinEntry(const chipgroups::Group& group) const {
    std::vector<Part> parts;
    for (const auto i : group.members)
        parts.push_back(shown_.parts[i]);
    const bool keep = keepsPins();
    const juce::String stays = keep ? "Stays in the chat until you remove it" : "Goes with your next message";
    ChatChipRow::Entry entry;
    if (parts.size() == 1) {
        const auto& part = parts.front();
        entry.text = pinText(part);
        entry.shortText = selectionctx::chipShortText(part);
        entry.tooltip = (selectionctx::isAdded(part.kind) ? selectionctx::fullText(part) : entry.text) + ". " + stays +
                        "; Backspace removes it";
    } else {
        entry.shortText = chipgroups::countText(group.kind, (int)parts.size());
        entry.text = entry.shortText + ": " + namesOf(parts);
        juce::String details; // what a preset or sample says beyond its name
        for (const auto& part : parts)
            if (selectionctx::isAdded(part.kind))
                details << selectionctx::fullText(part) << ". ";
        entry.tooltip = entry.text + ". " + details + stays + "; Enter opens the list, Backspace removes them all";
        entry.opens = true;
    }
    entry.title = "Pinned: " + entry.text;
    entry.key = "group:" + juce::String((int)group.kind);
    for (const auto& part : parts)
        entry.itemKeys.add(selectionctx::keyOf(part));
    entry.style = ChatChipRow::Style::pinned;
    entry.mark = markOf(group.kind);
    entry.items = (int)parts.size();
    entry.early = true;
    return entry;
}

ChatChipRow::Entry AIChatComponent::SelectionChips::liveEntry(const Part& part) const {
    const auto key = chat.titleBar != nullptr ? chat.titleBar->askSelectionKeyText() : juce::String();
    const juce::String back = key.isNotEmpty() ? " (" + key + " takes it off or back)" : juce::String();
    const auto words = part.kind == ThingKind::bars ? "bars " + part.full.upToFirstOccurrenceOf(" on ", false, false)
                       : part.kind == ThingKind::marker ? "marker " + part.full
                                                        : part.full;
    ChatChipRow::Entry entry;
    entry.text = "Selected: " + words;
    entry.title = entry.text;
    entry.tooltip = selectionctx::fullText(part) + ". Goes with your next message; Backspace removes it" + back;
    entry.shortText = selectionctx::chipShortText(part);
    entry.key = "live:" + juce::String((int)part.kind);
    for (const auto& item : chipgroups::itemsOf(part))
        entry.itemKeys.add(selectionctx::keyOf(item));
    entry.items = entry.itemKeys.size();
    entry.style = ChatChipRow::Style::selected;
    return entry;
}

std::vector<ChatChipRow::Entry> AIChatComponent::SelectionChips::entries() const {
    std::vector<ChatChipRow::Entry> out;
    for (const auto& group : groups_) {
        if (group.source == Source::pin) {
            out.push_back(pinEntry(group));
            continue;
        }
        const auto& part = shown_.parts[group.members.front()];
        if (group.source == Source::live) {
            out.push_back(liveEntry(part));
            continue;
        }
        ChatChipRow::Entry entry{part.full,
                                 "Point " + juce::String(part.number) + ": " + part.full,
                                 selectionctx::fullText(part) +
                                     ". Goes with your next message; Backspace removes it. Hover to light it in "
                                     "the project",
                                 part.number,
                                 {},
                                 /*always=*/true};
        entry.key = "point:" + juce::String(part.number);
        out.push_back(std::move(entry));
    }
    return out;
}

void AIChatComponent::SelectionChips::remove(int index) {
    if (index < 0 || index >= (int)groups_.size())
        return;
    const bool hadKeys = chipRow->hasKeyboardFocus(true);
    const auto group = groups_[(size_t)index];
    std::vector<Part> parts;
    for (const auto i : group.members)
        parts.push_back(shown_.parts[i]);
    if (group.source == Source::point) {
        removePoint(parts.front().number);
        if (points.removed)
            points.removed(parts.front().number);
    } else {
        if (group.source == Source::pin)
            for (const auto& part : parts)
                unpin(part);
        else
            for (const auto& part : live_.parts) // the raw part: the chip may show only the unpinned rest of it
                if (part.kind == parts.front().kind)
                    hidden_.push_back(part);
        sync();
    }
    if (hadKeys)
        focusAfterRemoval(ChipGroup::selection, index);
}

// The chip under the pointer or holding the keys lights its part in the project: a point's box, or what its pins name.
void AIChatComponent::SelectionChips::relight(int index) {
    const bool valid = index >= 0 && index < (int)groups_.size();
    int number = 0;
    std::vector<Part> lit;
    if (valid)
        for (const auto i : groups_[(size_t)index].members) {
            if (groups_[(size_t)index].source == Source::point)
                number = shown_.parts[i].number;
            else if (groups_[(size_t)index].source == Source::pin)
                lit.push_back(shown_.parts[i]);
        }
    if (number != litPoint_) {
        const int before = litPoint_;
        litPoint_ = number;
        if (points.lit) {
            if (before > 0)
                points.lit(before, false);
            if (number > 0)
                points.lit(number, true);
        }
    }
    lightPins(std::move(lit));
}

void AIChatComponent::SelectionChips::lightPins(std::vector<Part> now) {
    if (now == litPins_)
        return;
    const auto before = std::exchange(litPins_, std::move(now));
    if (!pins.hooks.light)
        return;
    for (const auto& pin : before)
        if (std::find(litPins_.begin(), litPins_.end(), pin) == litPins_.end())
            pins.hooks.light(pin, false);
    for (const auto& pin : litPins_)
        if (std::find(before.begin(), before.end(), pin) == before.end())
            pins.hooks.light(pin, true);
}

// Every pin, then the things of a live kind "+n" had hidden when the list opened (they have no chip to remove them by).
std::vector<chipgroups::Item> AIChatComponent::SelectionChips::listItems() const {
    std::vector<chipgroups::Item> items;
    for (const auto& group : groups_) {
        if (group.source == Source::pin)
            for (const auto i : group.members) {
                const auto& pin = shown_.parts[i];
                items.push_back({selectionctx::keyOf(pin), pin.kind, chipgroups::itemName(pin)});
            }
        if (group.source != Source::live)
            continue;
        const auto& part = shown_.parts[group.members.front()];
        if (std::find(listLive_.begin(), listLive_.end(), part.kind) != listLive_.end())
            for (const auto& item : chipgroups::itemsOf(part))
                items.push_back({"live:" + selectionctx::keyOf(item), item.kind, chipgroups::itemName(item)});
    }
    return items;
}

ChatChipList* AIChatComponent::SelectionChips::list() const {
    return list_ != nullptr && list_->slot.isOpen() ? dynamic_cast<ChatChipList*>(list_->slot.content()) : nullptr;
}

void AIChatComponent::SelectionChips::openList(int index) {
    if (list_ == nullptr)
        list_ = std::make_shared<ListPopover>();
    if (list_->slot.isOpen()) {
        list_->slot.closeReturningFocus();
        return;
    }
    const bool fromChip = index >= 0 && index < (int)groups_.size();
    listFrom_ = fromChip ? std::optional<ThingKind>(groups_[(size_t)index].kind) : std::nullopt;
    listLive_.clear();
    juce::String start;
    for (int i = 0; i < (int)groups_.size() && i < chipRow->count(); ++i) {
        const auto& group = groups_[(size_t)i];
        const auto& first = shown_.parts[group.members.front()];
        const bool hidden = !chipRow->chip(i).isVisible();
        if (group.source == Source::live && hidden) {
            listLive_.push_back(first.kind);
            if (start.isEmpty())
                start = "live:" + selectionctx::keyOf(chipgroups::itemsOf(first).front());
        }
        if (group.source == Source::pin && (fromChip ? i == index : hidden) && start.isEmpty())
            start = selectionctx::keyOf(first);
    }
    const auto items = listItems();
    if (items.empty())
        return;
    auto& from = fromChip ? chipRow->chip(index) : chipRow->moreButton();
    synth::ui::PopoverOptions options;
    options.trigger = chipRow.get(); // never rebuilt, unlike the chips: a press on the row closes and is consumed
    options.findEscapeFocus = [this, safe = juce::Component::SafePointer<juce::Component>(chipRow.get())] {
        return safe != nullptr ? listReturnFocus() : nullptr;
    };
    list_->slot.open(
        [this, &items, &start]() -> std::unique_ptr<juce::Component> {
            auto content = std::make_unique<ChatChipList>();
            content->onRemove = [this](const juce::String& key) { removeListed(key); };
            content->onRemoveAll = [this] { removeAllListed(); };
            content->onLit = [this](const juce::String& key) {
                std::vector<Part> lit;
                for (const auto& pin : pinsShown_)
                    if (selectionctx::keyOf(pin) == key)
                        lit.push_back(pin);
                lightPins(std::move(lit));
            };
            content->setItems(items);
            content->focusItem(start);
            return content;
        },
        from.getScreenBounds(), chipRow.get(), std::move(options));
}

// The chip that opened the list (rebuilt or not), else "+n"; the request field once nothing is left in the list.
juce::Component* AIChatComponent::SelectionChips::listReturnFocus() {
    if (!listItems().empty()) {
        for (int i = 0; i < (int)groups_.size() && i < chipRow->count(); ++i)
            if (groups_[(size_t)i].source == Source::pin && listFrom_ == groups_[(size_t)i].kind &&
                chipRow->chip(i).isVisible())
                return &chipRow->chip(i);
        if (chipRow->moreButton().isVisible())
            return &chipRow->moreButton();
    }
    ++chat.inputFocusRequests_;
    return &chat.inputField;
}

void AIChatComponent::SelectionChips::removeListed(const juce::String& key) {
    const juce::String live = "live:";
    if (key.startsWith(live)) {
        dropped_.addIfNotAlreadyThere(key.substring(live.length()));
    } else {
        for (const auto& pin : std::vector<Part>(pinsShown_))
            if (selectionctx::keyOf(pin) == key)
                unpin(pin);
    }
    sync();
}

void AIChatComponent::SelectionChips::removeAllListed() {
    const auto items = listItems();
    for (const auto& item : items)
        removeListed(item.key);
}

// What the list shows follows the chips: a rename or delete shows at once, and an emptied list closes (the shown rows
// stay while it fades).
void AIChatComponent::SelectionChips::refreshList() {
    auto* open = list();
    if (open == nullptr)
        return;
    const auto items = listItems();
    if (!items.empty())
        open->setItems(items);
    else
        list_->slot.closeReturningFocus();
}

void AIChatComponent::SelectionChips::closeList() {
    if (list_ != nullptr)
        list_->slot.close();
}

} // namespace synth
