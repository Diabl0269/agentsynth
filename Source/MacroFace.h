#pragma once

#include "MacroFaceHeader.h"
#include "Modules/CardLayout.h"
#include <array>
#include <functional>
#include <optional>
#include <set>

class ModuleBase;

namespace synth {

/** The designed face of a folded macro (a custom module): a card layout whose param items name member nodes.
 *  docs/macros/custom-module-design.md. */
struct MacroFace {
    /** The card widths a face may take, in module-card columns (280 px each). */
    static constexpr std::array<double, 4> kWidthSteps{1.0, 1.5, 2.0, 2.5};

    static constexpr int kMaxSections = 16;
    static constexpr int kMaxItems = 96;
    static constexpr int kMaxTextLength = 40;
    static constexpr int kMaxSectionIdLength = 32;

    double widthStep = 1.0;
    /** Every param item's `node` names the member that owns the parameter (a uuid in a project). */
    CardLayout layout;
    MacroFaceHeader header;

    static bool isWidthStep(double width);

    juce::var toVar() const;
    /** Shape-only parse: a width step and a layout that reads; nullopt otherwise. Never checks nodes. */
    static std::optional<MacroFace> fromVar(const juce::var& v);

    /** Drops every param item whose node is absent from `nodes`; true if any was dropped. */
    bool retainNodes(const std::set<juce::String>& nodes);
    /** Rewrites each param item's node through `map`, dropping items whose node it lacks. */
    void remapNodes(const std::function<std::optional<juce::String>(const juce::String&)>& map);

    bool operator==(const MacroFace& other) const noexcept {
        return widthStep == other.widthStep && layout == other.layout && header == other.header;
    }
};

/** True when a face can show `param` of `module` as a plain control (a knob, fader, switch or choice). */
bool macroFaceDraws(const ModuleBase& module, const juce::RangedAudioParameter& param);

/** Answers the paramIds of a built-in, non-port module node by uuid; nullopt for anything else. */
using MacroFaceParamLookup = std::function<std::optional<juce::StringArray>(const juce::String& nodeUuid)>;

/** The untrusted-path gate for a face: bounds, param items only, every node in `faceNodes` with the paramId (and any
 *  yParamId / condition param) known to `paramsOf`. Returns an empty string when valid, else the reason. */
juce::String validateMacroFace(const MacroFace& face, const std::set<juce::String>& faceNodes,
                               const MacroFaceParamLookup& paramsOf);

/** `paramsOf` over a live graph: a built-in module that is not a macro port, found by its "uuid" node property. */
MacroFaceParamLookup macroFaceParamsInGraph(juce::AudioProcessorGraph& graph);

} // namespace synth
