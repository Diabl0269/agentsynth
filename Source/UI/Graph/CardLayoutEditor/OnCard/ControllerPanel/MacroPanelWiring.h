#pragma once

// MacroPanelWiring.h: what Edit Layout's control panel and a Macros controller's settings share: the fields only a
// Macros controller has, read off its module and wired to the same writes, and the place of the call-out.
// docs/layout/macro-controller-settings.md.

#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutMath.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutSource.h"
#include <functional>
#include <optional>

namespace synth::ui {

class CardLayoutControlPanel;
struct ControlOptions;

/** A change to one control's item, given the layout section the card shows it in. */
using ControlLayoutEdit = std::function<CardLayout(CardLayout, std::optional<int> section)>;

/** Where a panel's Macros fields go. */
struct MacroPanelWrites {
    std::function<void(CardWidget)> showAs;
    std::function<void(const ControlLayoutEdit&)> editLayout;
    std::function<void(std::optional<juce::String> name, std::optional<bool> bipolar)> setKnob;
};

/** Wires Show as, Name, Polarity, Y macro and Mode of the control `paramId`. */
void wireMacroPanel(CardLayoutControlPanel& panel, const juce::String& paramId, MacroPanelWrites writes);

/** `options` with a Macros knob's own name and polarity (read off the module, not the layout), and a pad's Y choices.
 *  `yAxis` reads the name and polarity of the pad's Y controller instead. */
void addMacroKnobOptions(ControlOptions& options, const OnCardLayoutSource& source, bool yAxis = false);

/** Points `box` at `screenArea` on `side` of it, on the display the area is on. */
void placePanelBox(juce::CallOutBox& box, std::optional<oncard::PanelSide> side, juce::Rectangle<int> screenArea);

} // namespace synth::ui
