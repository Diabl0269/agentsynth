#pragma once

// MacroFaceMeasure.h (defined in MacroCardFace.cpp): the size a folded macro's face card takes, worked out from the
// face's plan alone (no widgets), so a Library drag can outline a custom module before it exists and the outline is the
// card that lands. docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "MacroSet.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {
struct FaceParam;
}

namespace macro_face {

/** The graph node a member uuid names, or null. */
using MemberLookup = std::function<juce::AudioProcessorGraph::Node*(const juce::String& uuid)>;

/** A face item's node uuid and parameter id to the member's processor and parameter: only a descendant member of
 *  `macroId` that is not a port, is a built-in module and has the parameter (validateMacroFace's rule). */
std::function<synth::FaceParam(const juce::String&, const juce::String&)>
faceResolver(const synth::MacroSet& macros, const juce::String& macroId, MemberLookup lookup);

/** The card's height for a face with `jackRows` jack rows on its busier side. */
int faceCardHeight(const synth::Macro& macro, const synth::MacroSet& macros, const MemberLookup& lookup, int jackRows);

/** The size of the card a custom module snippet lands as: the width step and the height of its face. Zero size for a
 *  snippet with no face. Message thread only. */
juce::Point<int> estimateSnippetCardSize(const juce::var& snippet);

} // namespace macro_face
