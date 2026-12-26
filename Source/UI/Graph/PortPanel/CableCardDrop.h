#pragma once

// A cable let go on a card's body, on no jack or knob of it: it means the whole module, answered as a canvas pick
// answers a press there (PortModuleMatch.h). One clear jack connects; otherwise a small list of the card's jacks opens
// at the pointer. While the cable is over the body a label says which.
// docs/layout/cables.md#connecting-to-a-whole-module.

#include "PortConnectionList.h"
#include "UI/Graph/CanvasPick/PickChoiceList.h"
#include "UI/Graph/CanvasPick/PickPointerLabel.h"
#include <memory>
#include <optional>

class ModuleComponent;

namespace synth::ui {

class CableCardDrop {
public:
    /** A release that lands on a module as a whole, captured before the drag state is cleared. */
    struct Request {
        PortRef from;
        juce::AudioProcessorGraph::NodeID node;
        juce::Point<int> screenPos;
    };

    explicit CableCardDrop(GraphEditor& editor);
    ~CableCardDrop();

    /** The cable dragged from `source`'s jack is at `screenPos`: shows or hides the label. */
    void dragMoved(ModuleComponent& source, int jack, bool isInput, bool isMidi, juce::Point<int> screenPos);
    /** The drag is over, however it ended. */
    void dragEnded();

    /** The request for a release at `screenPos`: over the body of another card, not a picked-up cable and not while a
     *  project loads. */
    std::optional<Request> at(ModuleComponent& source, int jack, bool isInput, bool isMidi,
                              juce::Point<int> screenPos) const;
    /** Connects the one clear jack (one undo step) or opens the list. Nothing when the module takes no such cable. */
    void land(const Request& request);

    /** Closes the list when its module or the cable's jack has gone; the editor's 30 Hz tick. */
    void tick();
    /** The open list, or null. */
    PickChoiceList* choiceList() const noexcept;
    juce::String labelText() const { return label_.text(); }

private:
    GraphEditor& editor_;
    PickPointerLabel label_;
    std::optional<Request> hovered_; // what labelled_ was worked out for
    juce::String labelled_;
    std::unique_ptr<PickChoiceList> list_;
    std::optional<Request> listFor_;
};

} // namespace synth::ui
