#pragma once

// The list of likely next modules a new cable released on empty canvas opens: picking a row adds that module at the
// drop point and cables it, as one undo step. docs/layout/cables.md#dropping-a-cable-on-empty-canvas.

#include "UI/Graph/PortPanel/PortConnectionList.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <functional>
#include <optional>
#include <vector>

class ModuleComponent;

namespace synth::ui {

/** What the dragged jack is, for choosing rows. */
struct CableDropSource {
    juce::String moduleType;     // factory name of its module ("ADSR"); empty for a graph I/O node
    std::vector<PortRole> roles; // the roles the jack carries
    bool isInput = false;        // true: the rows are sources feeding it
    bool isMidi = false;
};

/** One row: a module type and the name of its jack or knob the cable lands on. */
struct CableDropRow {
    juce::String moduleType, port;
    juce::String label() const { return moduleType + ": " + port; }
};

/** The likely rows for `source`, most likely first, at most six, never the source's own type. */
std::vector<CableDropRow> cableDropSuggestions(const CableDropSource& source);

/** A release that should open the list, captured before the drag state is cleared. */
struct CableDropRequest {
    PortRef from;                      // the dragged jack
    juce::Point<int> screenPos;        // where the menu opens
    juce::Point<int> canvasPos;        // where the module goes
    std::vector<CableDropRow> choices; // never empty
};

/** The request for a release of a cable from `card`'s jack at `screenPos`, when it landed on nothing: inside the
 *  canvas, over no card, control or folded macro card, not a picked-up cable and not while a project loads. */
std::optional<CableDropRequest> cableDropOnEmptyCanvas(GraphEditor& editor, juce::Component& canvas,
                                                       const juce::OwnedArray<MacroCardComponent>& macroCards,
                                                       ModuleComponent& card, int jack, bool isInput, bool isMidi,
                                                       juce::Point<int> screenPos);

/** Shows the list at the drop point. With `hook` set the built menu goes to it instead of the screen. */
void showCableDropMenu(GraphEditor& editor, const CableDropRequest& request,
                       const std::function<void(juce::PopupMenu&)>& hook);

} // namespace synth::ui
