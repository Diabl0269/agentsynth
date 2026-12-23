#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

namespace synth::cardbody {

/** Draws components above their siblings and puts them back. Only child (z) order changes: a card's Tab order is
 *  read from positions, so it is the same either way. */
class RaisedParts {
public:
    /** Brings `parts` to the front, in order, after putting back whatever this held before. */
    void raise(const std::vector<juce::Component*>& parts) {
        restore();
        for (auto* part : parts) {
            auto* parent = part != nullptr ? part->getParentComponent() : nullptr;
            if (parent == nullptr)
                continue;
            auto* above = parent->getChildComponent(parent->getIndexOfChildComponent(part) + 1);
            held_.push_back({part, above});
            part->toFront(false);
        }
    }
    /** Each part back under the sibling that was above it; parts a rebuild destroyed are skipped. */
    void restore() {
        for (auto it = held_.rbegin(); it != held_.rend(); ++it)
            if (it->first != nullptr && it->second != nullptr)
                it->first->toBehind(it->second.getComponent());
        held_.clear();
    }

private:
    using Ptr = juce::Component::SafePointer<juce::Component>;
    std::vector<std::pair<Ptr, Ptr>> held_;
};

} // namespace synth::cardbody
