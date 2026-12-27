#pragma once

// NeighbourPreview.h: the cards around one that is being resized, moved live to where releasing it now would leave them
// (docs/layout/card-width-steps.md). Only the cards on the canvas move: node positions, macro bounds and push records
// stay as they were at the press, so there is nothing to undo and taking the preview back is exact.

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>
#include <vector>

class GraphEditor;

class NeighbourPreview {
public:
    explicit NeighbourPreview(GraphEditor& editor);

    /** Glides every other card to where it would stand with `card` (layout unit `key`) released at `size`, planned
     *  from the cards as they stood before the first show(). `before` is the rect the card grew from. The caller holds
     *  the card's own layout: it is sized and put back inside this call. */
    void show(const juce::String& key, juce::Component& card, juce::Point<int> size, juce::Rectangle<int> before);
    /** Nothing was written: every card glides back. */
    void sendHome();
    /** Puts every card back at once. Call it inside a CardGlideAnimator::Scope opened first, just before the write
     *  that will move them for real: the Scope then glides each from where the preview had it, which is no distance
     *  when it had arrived. */
    void putBack();
    /** The canvas was rebuilt from the model (undo, load): nothing to take back. */
    void forget() noexcept { home_.clear(); }
    bool isActive() const noexcept { return !home_.empty(); }

private:
    void rememberHome(const juce::Component& grower);

    juce::Component::SafePointer<juce::Component> editor_;
    std::vector<std::pair<juce::Component::SafePointer<juce::Component>, juce::Rectangle<int>>> home_;
};
