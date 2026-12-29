#pragma once

// AskSynthyControl: which control a press or the keys are on, as the AI panel names it ("Cutoff on Filter"). Cards,
// macro faces, mixer strips and the mod dot menu each know their own controls (their controlAt()); the controlAt() here
// finds the one that holds a component, also from inside a popover or window one of them opened. Include it in .cpp
// files: the headers of the cards and strips forward-declare ControlRef.

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class GraphEditor;

namespace synth::ui::asksynthy {

/** One control of the project: its identity (node and control), which outlives the component that showed it, and the
 *  words it goes by. */
struct ControlRef {
    enum class Owner { card, strip };
    Owner owner = Owner::card;
    const GraphEditor* canvas = nullptr; ///< the project it belongs to: a plugin host can hold several
    juce::uint32 node = 0;               ///< 0 for an owner that is no node of its own
    juce::String control;                ///< the parameter id, or another id that stays the same
    juce::String name;                   ///< "Cutoff"
    juce::String ownerName;              ///< "Filter", as it was when this was read

    /** The same for the same control whatever it or its owner is called now. */
    juce::String id() const { return (owner == Owner::card ? "card:" : "strip:") + juce::String(node) + ":" + control; }
    /** "Cutoff on Filter". */
    juce::String label() const;
};

/** `component` itself when it is a card, a mixer strip or another holder of controls, with no control named (node 0 for
 *  a macro, which is no node of its own); none for anything else. */
std::optional<ControlRef> ownerRef(const juce::Component& component);

/** Something that holds controls, and the one of them a component inside it is on (none when it is on no control). */
struct Holder {
    ControlRef self;
    std::optional<ControlRef> control;
};

/** `component` when it is a mixer strip, asked about `within`; none for anything else. Defined with the strips
 *  (MixerMasterColumn.cpp), whose headers reach many files. */
std::optional<Holder> stripHolder(const juce::Component& component, const juce::Component& within);

/** The control that is, or holds, `component`. In a popover or window marked with setOpenedFrom() it is the control the
 *  popover was opened from, else the window's own control by its title, on the card that opened it. */
std::optional<ControlRef> controlAt(const juce::Component* component);

/** controlAt()'s label, empty when there is none. */
juce::String controlLabelAt(const juce::Component* component);

} // namespace synth::ui::asksynthy
