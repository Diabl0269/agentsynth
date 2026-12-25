#pragma once

// MacroFacePoly: a folded macro face's one Poly switch over every member module that has a Poly switch of its own.
// docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "MacroFaceMeasure.h"
#include "MacroSet.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

class GraphEditor;

namespace synth {

/** The poly-capable modules inside a macro, nested ones included, and how many of them are poly. `names` and `isPoly`
 *  run alongside `nodes`: each module's card title and whether it is poly. */
struct MacroPolyState {
    std::vector<juce::AudioProcessorGraph::NodeID> nodes;
    std::vector<juce::String> names;
    std::vector<bool> isPoly;
    int poly = 0;

    int total() const noexcept { return (int)nodes.size(); }
    bool isMixed() const noexcept { return poly > 0 && poly < total(); }
};

/** A module's card title (its own name unless the user renamed the card). */
using PolyNameLookup = std::function<juce::String(juce::AudioProcessorGraph::NodeID, juce::AudioProcessor&)>;

/** `nameOf` unset names each module by its processor's own name. */
MacroPolyState macroPolyState(const MacroSet& macros, const juce::String& macroId,
                              const macro_face::MemberLookup& lookup, const PolyNameLookup& nameOf = {});
MacroPolyState macroPolyState(GraphEditor& editor, const juce::String& macroId);

/** What pointing at the switch says: the modules it changes with their state, cut to "and N more" so the line stays
 *  within the tooltip cap, and what a click does ("Poly: Oscillator on, Filter off. Click to switch both on"). */
juce::String macroPolyTooltip(const MacroPolyState& state);
/** The screen-reader name: "Poly, mixed, 1 of 2 modules", with the names after it when they all fit. */
juce::String macroPolyTitle(const MacroPolyState& state);

/** The pill: it never flips itself (a click asks for the change) and a right press does nothing. */
class MacroFacePolyPill final : public ui::midilearn::RightClickSafeButton<juce::ToggleButton> {
public:
    MacroFacePolyPill();
    /** Shows `state`: on, off or mixed, with the screen-reader name "Poly, mixed, 2 of 3 modules". */
    void show(const MacroPolyState& state);
};

} // namespace synth
