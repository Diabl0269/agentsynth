#pragma once

// MacroFacePoly: a folded macro face's one Poly switch over every member module that has a Poly switch of its own.
// docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "MacroFaceMeasure.h"
#include "MacroSet.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

class GraphEditor;

namespace synth {

/** The poly-capable modules inside a macro, nested ones included, and how many of them are poly. */
struct MacroPolyState {
    std::vector<juce::AudioProcessorGraph::NodeID> nodes;
    int poly = 0;

    int total() const noexcept { return (int)nodes.size(); }
    bool isMixed() const noexcept { return poly > 0 && poly < total(); }
};

MacroPolyState macroPolyState(const MacroSet& macros, const juce::String& macroId,
                              const macro_face::MemberLookup& lookup);
MacroPolyState macroPolyState(GraphEditor& editor, const juce::String& macroId);

/** The pill: it never flips itself (a click asks for the change) and a right press does nothing. */
class MacroFacePolyPill final : public ui::midilearn::RightClickSafeButton<juce::ToggleButton> {
public:
    MacroFacePolyPill();
    /** Shows `state`: on, off or mixed, with the screen-reader name "Poly, mixed, 2 of 3 modules". */
    void show(const MacroPolyState& state);
};

} // namespace synth
