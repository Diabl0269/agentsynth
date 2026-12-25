#pragma once

// MacroFaceSuggestion.h: the members of a macro that can put controls on its face, in signal order, with the controls
// each offers, and the face a faceless macro starts from. docs/macros/custom-module-design.md.

#include "MacroFace.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class GraphEditor;
class ModuleBase;

namespace synth::ui {

/** One control a member can put on a face. */
struct FaceControl {
    juce::RangedAudioParameter* param = nullptr;
    juce::String name;                    ///< What the member's own card calls it.
    CardWidget widget = CardWidget::Auto; ///< The member card's widget, when its layout names one a face can draw.
    std::optional<juce::String> label;    ///< The member card's label override.
    bool main = false;                    ///< On the member's card itself (not in its More row).
};

struct FaceMember {
    juce::String uuid;
    juce::AudioProcessorGraph::NodeID node;
    ModuleBase* module = nullptr;
    juce::String title; ///< The member card's title.
    std::vector<FaceControl> controls;
};

/** The macro's member modules (nested ones too, ports and hosted plug-ins not), Macros modules first, then by signal
 *  order. */
std::vector<FaceMember> faceMembers(GraphEditor& editor, const juce::String& macroId);

/** The first face of a faceless macro: the Macros knobs, then each member's main controls shared out in turn, at most
 *  `kSuggestedControls`. */
MacroFace suggestedFace(const std::vector<FaceMember>& members);

inline constexpr int kSuggestedControls = 12;
inline constexpr const char* kFaceSectionId = "face";

} // namespace synth::ui
