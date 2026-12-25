#pragma once

#include "Modules/CardLayout.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

enum class ModuleType;

namespace synth {

struct CardDimRule;
class DefaultCardLayouts;

/**
 * The size a freshly built card of factory type `typeName` takes, measured from its card-body plan
 * and the card's port and chrome rules without building a component. Nullopt for a type whose body
 * is bespoke (Sequencer, MIDI Keyboard, Macros, Attenuverter, Parametric EQ, External MIDI, Hosted
 * Plugin, macro ports, Audio Input/Output) or that has no factory entry; the caller
 * falls back to its own table. Cached per type. Message thread only.
 */
std::optional<juce::Point<int>> measureDataDrivenCardSize(const juce::String& typeName);

/** The width a card's content gives it, before any stored width step: the Wavetable, the two sequencers and the Macro
 *  bank are double width, every other card single, and every card but the Macro bank is wider when its lane grid
 *  (`lanesWidth`, 0 without one) needs more. The live card and the size estimate both ask this one function. */
int cardContentWidth(ModuleType type, int lanesWidth);

/** The content width `module`'s card would have drawn from `layout` (nullopt = the automatic one), measured from a
 *  plan as the live card builds it (with the chrome toggles its mode row holds). The width the layout editor fits a
 *  card's width step to. Message thread only. */
int measureCardContentWidth(juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
                            const std::vector<CardDimRule>& dimRules);

/** measureDataDrivenCardSize against `defaults` instead of the built-in registry; not cached. */
std::optional<juce::Point<int>> measureDataDrivenCardSizeWith(const juce::String& typeName,
                                                              const DefaultCardLayouts& defaults);

} // namespace synth
