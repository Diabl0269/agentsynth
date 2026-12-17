#include "PortAllCablesRow.h"

#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"

namespace synth::ui {

namespace {
constexpr int kEdge = 12;
}

PortAllCablesRow::PortAllCablesRow(GraphEditor& editor, juce::AudioProcessorGraph::NodeID bank, int knobIndex) {
    setComponentID("allCablesRow");
    setTitle("All cables");
    setTooltip("The curve on this knob: it bends every cable from this output, ahead of each cable's own curve");
    addAndMakeVisible(chip_);
    wireModCurveChip(chip_, editor, ModCurveEditTarget::forMacroKnob(editor, bank, knobIndex), "All cables");
}

void PortAllCablesRow::paint(juce::Graphics& g) {
    const auto p = modDotPaletteFor(*this);
    g.setColour(p.text);
    g.setFont(juce::Font(juce::FontOptions(12.5f)));
    g.drawText("All cables", getLocalBounds().reduced(kEdge, 0).withTrimmedRight(ModCurveChip::kWidth + 8),
               juce::Justification::centredLeft, true);
}

void PortAllCablesRow::resized() {
    chip_.setBounds(juce::Rectangle<int>(ModCurveChip::kWidth, ModCurveChip::kHeight)
                        .withCentre({getWidth() - kEdge - ModCurveChip::kWidth / 2, getHeight() / 2}));
}

} // namespace synth::ui
