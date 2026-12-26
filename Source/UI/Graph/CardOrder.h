#pragma once

// Concern: walking canvas cards as they are drawn. Cards are raised when touched (CardStack.h), so an array's own order
// no longer says which of two overlapping cards is on top.

#include <algorithm>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/** Whether a child of the canvas is a folded macro's card. */
bool isFoldedMacroCard(const juce::Component& canvasChild);

/** The non-null cards of `cards`, the one drawn on top first. */
template <typename Cards>
auto cardsTopDown(const Cards& cards) {
    std::vector<std::decay_t<decltype(*cards.begin())>> order;
    for (auto* card : cards)
        if (card != nullptr)
            order.push_back(card);
    const auto level = [](const juce::Component* c) {
        auto* parent = c->getParentComponent();
        return parent != nullptr ? parent->getIndexOfChildComponent(c) : -1;
    };
    std::stable_sort(order.begin(), order.end(), [&level](auto* a, auto* b) { return level(a) > level(b); });
    return order;
}

} // namespace synth::ui
