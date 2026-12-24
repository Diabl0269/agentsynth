#pragma once

#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <functional>
#include <vector>

// CardRemovalAnimation.h (docs/layout/animation.md#delete-and-undo-animation): what every user-facing module removal
// wraps itself in, so the card shrinks away and its cables pull back wherever the removal was asked for.
namespace synth::ui {

/** `removal` takes `ids` out of the graph and refreshes the canvas; it runs at once, only the picture moves. */
inline void removeWithCardExit(GraphEditor& editor, const std::vector<juce::AudioProcessorGraph::NodeID>& ids,
                               const std::function<void()>& removal) {
    const auto cablesBefore = editor.snapshotCablesForRetract();
    {
        CardGlideAnimator::Scope glideScope(editor.getCardGlide());
        editor.noteCardExits(ids);
        removal();
    }
    editor.morphCablesSince(cablesBefore);
}

} // namespace synth::ui
