#include "UI/Layout/RowTabWalk.h"

#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusStepWithin.h"
#include <algorithm>

namespace synth::ui {

juce::Component* rowTabTarget(juce::Component& row, juce::Component* current, bool forward) {
    auto stops = tabStopsOf(row);
    stops.insert(stops.begin(), &row);
    // Focus can sit on a part of a stop (a menu's label): the stop is its nearest ancestor in the list.
    auto at = stops.end();
    for (auto* c = current; c != nullptr && at == stops.end(); c = c->getParentComponent())
        at = std::find(stops.begin(), stops.end(), c);
    if (at == stops.end() || (!forward && at == stops.begin()))
        return nullptr;
    const auto next = forward ? at + 1 : at - 1;
    return next != stops.end() ? *next : nullptr;
}

bool stepRowTab(juce::Component& row, const juce::KeyPress& key, const ReadTabKey& readKey) {
    const auto forward = readKey ? readKey(key) : focusCycleDirection(key, nullptr);
    if (!forward.has_value())
        return false;
    // A key that reached the row with nothing focused (no native window) is the row's own.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    auto* target = rowTabTarget(row, focused != nullptr ? focused : &row, *forward);
    if (target != nullptr)
        target->grabKeyboardFocus();
    return target != nullptr;
}

} // namespace synth::ui
