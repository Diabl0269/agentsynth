#pragma once

#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroPortMotion.h"
#include <functional>
#include <vector>

// CardRemovalAnimation.h (docs/layout/animation.md#delete-and-undo-animation): what every user-facing module removal
// wraps itself in, so the card shrinks away and its cables pull back wherever the removal was asked for.
namespace synth::ui {

/** `removal` takes `ids` out of the graph and refreshes the canvas; it runs at once, only the picture moves. */
inline void removeWithCardExit(GraphEditor& editor, const std::vector<juce::AudioProcessorGraph::NodeID>& ids,
                               const std::function<void()>& removal) {
    const auto cablesBefore = editor.snapshotCablesForRetract();
    const auto jacksBefore = macro_port_motion::jackCount(editor.getMacros());
    {
        CardGlideAnimator::Scope glideScope(editor.getCardGlide());
        editor.noteCardExits(ids);
        removal();
    }
    // A macro jack left unused takes cables of its own with it, and they pull back rather than blink out.
    if (macro_port_motion::jackCount(editor.getMacros()) < jacksBefore)
        editor.retractCablesGoneSince(cablesBefore, /*growAdded=*/false);
    else
        editor.morphCablesSince(cablesBefore);
}

} // namespace synth::ui
