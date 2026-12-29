#include "ChatPins.h"
#include <algorithm>

// Concern: holding the pins and taking what is pinned (or was just unpinned) out of the live selection.

namespace synth {

namespace sc = selectionctx;

namespace {
// `part` with `items` for its things: its words are theirs.
sc::Part naming(sc::Part part, std::vector<sc::Part> items) {
    if (items != part.items) {
        juce::StringArray names;
        for (const auto& item : items)
            names.add(item.full);
        part.full = names.joinIntoString(part.kind == sc::Kind::clips ? "; " : ", ");
        part.items = std::move(items);
    }
    return part;
}
} // namespace

std::optional<sc::Part> ChatPins::resolved(const sc::Part& part) const {
    // A preset, a sample and the whole project are not things of the open project: their words never change.
    if (hooks.resolve == nullptr || sc::isAdded(part.kind) || part.id.isEmpty())
        return part.full.isEmpty() ? std::nullopt : std::optional<sc::Part>(part);
    return hooks.resolve(part);
}

bool ChatPins::has(const juce::String& key) const {
    return std::any_of(held_.begin(), held_.end(), [&](const auto& pin) { return sc::keyOf(pin) == key; });
}

ChatPins::Added ChatPins::add(const sc::Part& part) {
    if (has(sc::keyOf(part)))
        return Added::no;
    const auto now = resolved(part);
    if (!now)
        return Added::no;
    if ((int)held_.size() >= kMax) {
        const auto gone =
            std::find_if(held_.begin(), held_.end(), [this](const auto& pin) { return !resolved(pin).has_value(); });
        if (gone == held_.end())
            return Added::full;
        held_.erase(gone);
    }
    held_.push_back(*now);
    return Added::yes;
}

void ChatPins::remove(const juce::String& key) {
    held_.erase(std::remove_if(held_.begin(), held_.end(), [&](const auto& pin) { return sc::keyOf(pin) == key; }),
                held_.end());
}

std::vector<sc::Part> ChatPins::current() {
    std::vector<sc::Part> out;
    for (auto& pin : held_)
        if (const auto now = resolved(pin)) {
            pin = *now; // the name it goes by now, so a pin never falls back to an old one
            out.push_back(pin);
        }
    return out;
}

sc::Snapshot ChatPins::asOfNow(const sc::Snapshot& sent) const {
    sc::Snapshot out;
    for (const auto& part : sent.parts) {
        if (part.items.empty()) {
            if (auto now = resolved(part))
                out.parts.push_back(std::move(*now));
            continue;
        }
        std::vector<sc::Part> items;
        for (const auto& item : part.items)
            if (auto now = resolved(item))
                items.push_back(std::move(*now));
        if (!items.empty())
            out.parts.push_back(naming(part, std::move(items)));
    }
    return out;
}

std::vector<sc::Part> withoutKeys(const sc::Snapshot& live, const juce::StringArray& excluded) {
    std::vector<sc::Part> out;
    for (const auto& part : live.parts) {
        if (part.items.empty()) {
            if (!excluded.contains(sc::keyOf(part)))
                out.push_back(part);
            continue;
        }
        std::vector<sc::Part> items;
        for (const auto& item : part.items)
            if (!excluded.contains(sc::keyOf(item)))
                items.push_back(item);
        if (!items.empty())
            out.push_back(naming(part, std::move(items)));
    }
    return out;
}

} // namespace synth
