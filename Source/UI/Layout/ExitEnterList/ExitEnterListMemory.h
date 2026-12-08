#pragma once

#include "ExitEnterListPlan.h"
#include <cstdint>

// ExitEnterListMemory.h: what a list panel remembers about how an item arrived, so the undo and redo of that arrival
// play the same movement. A user's delete forgets the item; a project load forgets everything.
namespace synth::ui {

struct ExitEnterListMemory {
    ExitEnterListPlan::SourceOf origins; // copy key -> the key it was copied from
    std::set<juce::String> newKeys;      // added by the user: each grows and shrinks with its space

    /** Forgets everything when the document's replace count has moved on: old keys mean nothing to a new project. */
    void forgetIfReplaced(std::int64_t replaceCount) {
        if (replaceCountSeen_ == replaceCount)
            return;
        replaceCountSeen_ = replaceCount;
        origins.clear();
        newKeys.clear();
    }

    void forget(const juce::String& key) {
        origins.erase(key);
        newKeys.erase(key);
    }

private:
    std::int64_t replaceCountSeen_ = -1;
};

} // namespace synth::ui
