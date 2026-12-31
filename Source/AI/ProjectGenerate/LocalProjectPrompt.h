#pragma once

// The edit-plan prompt a local (Ollama) model gets: a few KB owned by this app and written for small models, plus a
// module table cut to the modules the request can use. A small model re-reads the prompt before every answer, so
// every line here is a line it waits for; the output contract is enforced by the grammar-constrained schema
// (AIStateMapper::getProjectEditSchema) and the plan validator, not by prose.

#include <juce_core/juce_core.h>

namespace synth::projectgenerate {

/** The rules and short worked examples, with the product name filled in. `wholeSong` adds the song-layout rules and
 *  one worked song, for a request that asks for a whole song, track or beat; `oneModule` adds the custom-module rule
 *  and its example, for a request that asks for one module (`asksForOneModule`); `quickControls` the same for knobs on
 *  a sound that is there (`asksForQuickControls`). */
juce::String localProjectRules(const juce::String& productName, bool wholeSong = false, bool oneModule = false,
                               bool quickControls = false, bool macroHeader = false);

/** True when the request asks for a module ("as one module", "a custom module", "my own module"); never for a song. */
bool asksForOneModule(const juce::String& request);

/** True when the request asks for knobs or quick controls. */
bool asksForQuickControls(const juce::String& request);

/** True when the request is about a custom module's card header (its icon, title size or what is between the ports). */
bool asksForMacroHeader(const juce::String& request);

/** The module types whose tables the prompt carries: those already in the project (`patchTypes`), a small core set
 *  that most sounds are built from, and any module the request names or hints at ("echo" -> Delay), and the Drum Kit
 * for a whole song. Only types in `available` are returned; the order is `available`'s. */
juce::StringArray moduleTypesForRequest(const juce::String& request, const juce::StringArray& patchTypes,
                                        const juce::StringArray& available, bool wholeSong = false);

/** The whole local system prompt: rules, then the module table for `moduleTypes`. */
juce::String buildLocalProjectPrompt(const juce::String& productName, const juce::StringArray& moduleTypes,
                                     bool wholeSong = false, bool oneModule = false, bool quickControls = false,
                                     bool macroHeader = false);

} // namespace synth::projectgenerate
