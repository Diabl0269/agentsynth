#pragma once

// Concern: what a user bubble is told about editing and versions, apart from the views that draw it, so the chat code
// that builds it does not pull in the widgets.
#include <functional>
#include <juce_core/juce_core.h>
#include <vector>

namespace synth {

/** One line of the question: who did it ("Synthy" or "You") and what ("2 changes · Filter Cutoff"). */
struct EditQuestionRow {
    juce::String who, what;
};

/** What a user bubble shows of editing and versions, read from the chat's edit state when the bubble is built, and
 *  what its views ask of the chat. `active` false (the default) is a message with none of it. */
struct EditBubbleSpec {
    bool active = false;
    bool enabled = true; // false while an answer is awaited or a project loads: the controls are there, and off
    juce::String disabledReason;
    int versionCount = 1, shown = 0;
    bool projectNote = false; // the shown version has no project copy (a reopened chat)
    bool editing = false;
    juce::String draft;
    bool asking = false;
    bool askFresh = false; // the question was just asked: it fades in, once the bubble is on screen
    std::vector<EditQuestionRow> rows;
    bool goBackEnabled = true;
    juce::String goBackReason;

    std::function<void()> onPencil, onCancel, onAskBelow, onGoBack;
    std::function<void(const juce::String&)> onDraft, onSubmit;
    std::function<void(int)> onStep; // -1 previous version, +1 next
};

} // namespace synth
