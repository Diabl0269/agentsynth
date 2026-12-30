// EQCardTicks.h -- the tracks each EQ card compares with, by the EQ's node uuid. Held beside the canvas, not by the
// card, so a card that is built again shows the same ones. Never saved, and no undo step.
#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <vector>

namespace synth::ui {

/** Message thread only. The vectors are shared: a card's list and model write into them. */
class EQCardTicks {
public:
    using Ticks = std::shared_ptr<std::vector<juce::String>>;

    /** The ticks of this EQ, made empty when it has none. */
    Ticks ticksFor(const juce::String& eqUuid) {
        auto& slot = byEq_[eqUuid];
        if (slot == nullptr)
            slot = std::make_shared<std::vector<juce::String>>();
        return slot;
    }
    /** True when this EQ has a track ticked. */
    bool has(const juce::String& eqUuid) const {
        const auto found = byEq_.find(eqUuid);
        return found != byEq_.end() && !found->second->empty();
    }
    /** Forgets every EQ that is not among `alive`. */
    void retainOnly(const std::vector<juce::String>& alive) {
        std::erase_if(byEq_, [&alive](const auto& entry) {
            return std::find(alive.begin(), alive.end(), entry.first) == alive.end();
        });
    }
    /** Another project. */
    void clear() { byEq_.clear(); }

private:
    std::map<juce::String, Ticks> byEq_;
};

} // namespace synth::ui
