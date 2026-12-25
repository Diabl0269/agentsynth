#pragma once

// PianoRollNoteMenu: showing the note right-click menu (PianoRollComponent::buildNoteContextMenu builds it).

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui {

class PianoRollComponent;

namespace pianoroll {

/** Opens the menu of note `id` beside the pointer, or at `keyboardAnchor`; nothing opens when the menu is empty (no AI
 *  panel wired). */
void showNoteMenu(PianoRollComponent& roll, synth::NoteId id,
                  const std::optional<juce::Rectangle<int>>& keyboardAnchor);

/** Tests: while set, receives the built menu instead of a real popup (which a headless run cannot show). */
std::function<void(juce::PopupMenu&)>& noteMenuHookForTest();

} // namespace pianoroll
} // namespace synth::ui
