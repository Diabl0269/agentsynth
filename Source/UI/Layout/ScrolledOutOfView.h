#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** True when an ancestor's bounds clip `component` away entirely: a card panned off the canvas, or one outside any
 *  scrolled or zoomed view. A display that is out of view skips its per-tick work (`rendering.md`, "Animations skip
 *  what is out of view") and catches up on the first tick after it is back, so nothing off screen costs a frame.
 *  A component with no parent, or one whose ancestors have not been laid out yet (an empty box), is never clipped. */
inline bool isScrolledOutOfView(const juce::Component& component) {
    auto area = component.getLocalBounds();
    const juce::Component* child = &component;
    for (const auto* parent = component.getParentComponent(); parent != nullptr;
         child = parent, parent = parent->getParentComponent()) {
        const auto parentBounds = parent->getLocalBounds();
        if (parentBounds.isEmpty() || area.isEmpty())
            return false;
        area = parent->getLocalArea(child, area).getIntersection(parentBounds);
        if (area.isEmpty())
            return true;
    }
    return false;
}

} // namespace synth::ui
