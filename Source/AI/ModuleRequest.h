#pragma once

// ModuleRequest.h: the edit plan's "module" key, a request that the app group the modules a patch creates into one
// folded custom module with a face (docs/ai/patch-format.md#the-module-request). Its own gate, beside validatePatch,
// which still refuses "macros".

#include "MacroFace.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <set>
#include <vector>

namespace synth {

struct ModuleRequest {
    static constexpr const char* kKey = "module";
    static constexpr int kMinMembers = 2;
    static constexpr int kMaxMembers = 32;

    struct Control {
        juce::uint32 node = 0; ///< A patch node id; one of `members`.
        juce::String param;
        CardWidget widget = CardWidget::Auto;
        std::optional<juce::String> label;
    };
    struct Row {
        std::optional<juce::String> title;
        std::vector<Control> controls;
    };

    juce::String name;
    std::vector<juce::uint32> members; ///< Patch node ids, in the order given.
    double width = 1.0;
    std::vector<Row> rows;

    int controlCount() const;
};

/** Reads the "module" value: closed objects, bounds, and every member and control node one of `patchNodeIds` (the
 *  ids the patch's own "nodes" list). Empty on success, else the refusal worded for the model. */
juce::String readModuleRequest(const juce::var& value, const std::set<juce::uint32>& patchNodeIds, ModuleRequest& out);

/** The "module" key of an edit plan's `root`, read as above when present; `out` stays empty when it is absent. */
juce::String readPlanModule(const juce::var& root, const std::set<juce::uint32>& patchNodeIds,
                            std::optional<ModuleRequest>& out);

/** A module request resolved against the graph the patch was applied to. */
struct ResolvedModule {
    juce::String name;
    std::vector<juce::AudioProcessorGraph::NodeID> members;
    std::vector<juce::String> memberUuids;
    MacroFace face; ///< Param items name member uuids; one grid section per row.
    int controlCount = 0;
};

/** After the patch phase: every member is a node the patch created (in `idMap`, absent from `nodesBefore`), and the
 *  face passes validateMacroFace on `graph`. Empty on success, else the refusal. */
juce::String resolveModuleRequest(const ModuleRequest& request, juce::AudioProcessorGraph& graph,
                                  const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap,
                                  const std::set<juce::AudioProcessorGraph::NodeID>& nodesBefore, ResolvedModule& out);

/** The plan card's sentence: "Adds a custom module "Wobble Bass" with 3 modules and 3 controls on its face". */
juce::String describeModule(const ResolvedModule& module);

} // namespace synth
