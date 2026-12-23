#pragma once

// The first row of a Macros output's jack panel: "All cables" and the knob's own curve chip. The curve is the knob's,
// so it bends everything the jack sends, ahead of each cable's own curve. A click on the chip opens the same curve box
// as a cable's chip, on the knob's curve; one undo step per gesture. docs/layout/cables.md#port-connections-panel.

#include "UI/ModuleViews/ModCurve/ModCurveChip.h"
#include <juce_gui_basics/juce_gui_basics.h>

class GraphEditor;

namespace synth::ui {

class PortAllCablesRow final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 30;

    /** `bank` is the Macros card's node, `knobIndex` the output's knob (0-based). */
    PortAllCablesRow(GraphEditor& editor, juce::AudioProcessorGraph::NodeID bank, int knobIndex);

    ModCurveChip& chip() noexcept { return chip_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    ModCurveChip chip_;
};

} // namespace synth::ui
