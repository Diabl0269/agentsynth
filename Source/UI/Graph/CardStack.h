#pragma once

// Concern: which canvas card is on top where cards overlap. The card touched last (pressed or selected) is drawn over
// the others and so takes the press. View state only: nothing is saved and nothing is an undo step.

#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <functional>

namespace synth::ui {

inline bool isCanvasCard(const juce::Component* c) {
    return dynamic_cast<const ModuleComponent*>(c) != nullptr || dynamic_cast<const MacroCardComponent*>(c) != nullptr;
}

/** Moves `card` above every other card among its siblings, and no further: an overlay drawn over the cards stays over
 *  them. */
inline void raiseCard(juce::Component& card) {
    auto* parent = card.getParentComponent();
    if (parent == nullptr)
        return;
    const int own = parent->getIndexOfChildComponent(&card);
    for (int i = parent->getNumChildComponents(); --i > own;) {
        if (!isCanvasCard(parent->getChildComponent(i)))
            continue;
        if (i + 1 < parent->getNumChildComponents())
            card.toBehind(parent->getChildComponent(i + 1));
        else
            card.toFront(false);
        return;
    }
}

/** raiseCard for every card of `canvas` that `rises` picks; they keep their order among themselves. */
inline void raiseCards(juce::Component& canvas, const std::function<bool(const juce::Component&)>& rises) {
    std::vector<juce::Component*> rising;
    for (auto* child : canvas.getChildren())
        if (isCanvasCard(child) && rises(*child))
            rising.push_back(child);
    for (auto* card : rising)
        raiseCard(*card);
}

/** Raises `card` on any press in it, its own controls included. */
inline void raiseOnPress(juce::Component& card) {
    // One listener serves every card: it holds no state, so it may outlive them all.
    struct Raiser : juce::MouseListener {
        void mouseDown(const juce::MouseEvent& e) override {
            for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
                if (isCanvasCard(c))
                    return raiseCard(*c);
        }
    };
    static Raiser raiser;
    card.addMouseListener(&raiser, true);
}

} // namespace synth::ui
