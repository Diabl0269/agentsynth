#pragma once

// QuickControls.h: the edit plan's "quickControls" key, controls of a sound the project already has to put on the
// front of its card (docs/ai/quick-controls.md). Its own gate, beside ModuleRequest.h, which is for new modules.

#include "MacroFace.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <vector>

namespace synth {

class MacroSet;

struct QuickControlsRequest {
    static constexpr const char* kKey = "quickControls";
    static constexpr int kDefaultCount = 4;
    static constexpr int kMaxControls = 16;
    static constexpr int kMaxNote = 160;

    struct Control {
        juce::uint32 node = 0; ///< One of `members`.
        juce::String param;
        std::optional<juce::String> label;
        bool asked = false; ///< The user named this control.
    };

    juce::String sound;
    std::vector<juce::uint32> members;
    std::vector<Control> controls;
    std::optional<int> count; ///< How many the user asked for; absent means kDefaultCount.
    juce::String note;        ///< Why there are fewer than asked for; empty for none.

    /** True when `root` is a plan with the key, whatever its value. */
    static bool isIn(const juce::var& root);
};

/** Reads a plan with the "quickControls" key: closed objects, bounds, no duplicates, and nothing else in the plan that
 *  would change the project. Empty on success, else the refusal worded for the model. */
juce::String readQuickControls(const juce::var& root, QuickControlsRequest& out);

/** One knob as the plan card lists it: "Cutoff" / "from Filter". */
struct QuickControlRow {
    juce::String control;
    juce::String source;
};

/** A quick-controls request resolved against a graph and its macros. */
struct ResolvedQuickControls {
    juce::String sound;
    juce::String macroId;                  ///< Empty when the members are to be grouped first.
    std::vector<juce::String> memberUuids; ///< The sound's modules, in graph order.
    MacroFace face;                        ///< The whole front as it will be, what was on it included.
    std::vector<QuickControlRow> rows;     ///< The knobs that are added; empty when all are on the front already.
    bool userNamedThem = false;
    juce::String note;
};

/** Checks every name of `request` against the project: the members are exactly one sound's modules, each control a real
 *  one a card can draw, none of a plug-in's. Empty on success, else the refusal; nothing is changed. */
juce::String resolveQuickControls(const QuickControlsRequest& request, juce::AudioProcessorGraph& graph,
                                  const MacroSet& macros, ResolvedQuickControls& out);

/** "Puts 4 knobs on the front of Warm Keys. The sound stays the same.", with the note in between when there is one. */
juce::String describeQuickControls(const ResolvedQuickControls& resolved);

/** The chat's line above the card: "I picked the four controls that shape Warm Keys the most." */
juce::String introduceQuickControls(const ResolvedQuickControls& resolved);

} // namespace synth
