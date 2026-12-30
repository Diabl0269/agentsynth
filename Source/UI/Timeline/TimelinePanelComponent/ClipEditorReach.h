// ClipEditorReach.h -- the keyboard's way back into the clip editor that is open on the Timeline panel.

#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_gui_basics/juce_gui_basics.h>

class ShortcutManager;

namespace synth::ui {

class TimelinePanelComponent;

/** The grid of the clip editor that is open on `panel` (the home of its Tab walk): the piano roll, else the drum
    machine; null with none open. */
juce::Component* openClipEditorGrid(TimelinePanelComponent& panel) noexcept;

/** Closes the clip editor that is open on `panel` when its clip lives on a frozen track: the freeze made its notes
    read-only, so there is nothing left to edit. */
void closeEditorOnFrozenTrack(TimelinePanelComponent& panel, const synth::TimelineDoc& doc);

/** Gives keyboard focus to the open editor's grid. False, doing nothing, with no editor open. */
bool focusOpenClipEditor(TimelinePanelComponent& panel);

/** Whether a visible-editor action (ShortcutScope.h) bound to `key` belongs to the editor open on `panel`. The caller
    checks that the panel is on screen. */
bool openClipEditorTakesKey(TimelinePanelComponent& panel, const ShortcutManager& shortcuts, const juce::KeyPress& key);

/** Moves the keyboard to the open editor and runs `key` there. False, doing nothing, when the editor does not take the
    key or the key started inside it (it has had its turn). */
bool runKeyOnOpenClipEditor(TimelinePanelComponent& panel, const ShortcutManager& shortcuts, const juce::KeyPress& key);

/** Lights the piano roll buttons that would help clip `id`, when it is the one open there. `functionsOnly` keeps
    Quantise and Fit notes to key out of it; `sayIfNothing` answers a clip with nothing to fix. */
void offerFixes(TimelinePanelComponent& panel, synth::ClipId id, bool functionsOnly, bool sayIfNothing);

} // namespace synth::ui
