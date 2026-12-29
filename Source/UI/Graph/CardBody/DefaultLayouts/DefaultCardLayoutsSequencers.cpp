// DefaultCardLayoutsSequencers.cpp -- the code-default card layouts of the sequencers. Sequencer and Poly Sequencer:
// the step grid on top, a mode row with Run and Follow transport, then the lanes Pitch (Key, Transpose), Shape (Gate,
// Velocity, Chance) and Time (BPM, Rate, Steps). BPM dims while Follow transport is on, so the card never resizes.
// Follow transport sits in the mode row because a toggle stacked over BPM's knob leaves their edit outlines touching.
// There is no Out lane: a sequencer has no level. Drum Sequencer: the drum grid, the same mode row, then Whole beat
// (Density, Chance), Feel (Variation, Swing) and Time (BPM, Pattern). The grid's own slots pick a pattern too; the knob
// is where a cable and MIDI Learn take hold of it. docs/layout/module-card-layout.md#default-layouts,
// docs/modules/sequencer-design.md#card, docs/modules/drum-sequencer.md#the-card.
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"

namespace synth {

namespace {

using namespace cardlayout;

constexpr int kRevision = 4; // the lane grid (earlier: four Row sections); 4: Time lane BPM, then Rate over Steps

CardLayout sequencerLayout() {
    CardLayout layout;
    layout.sections = {
        section("grid", std::nullopt, {view(CardView::StepGrid)}),
        modeRow({labelled(param("run", CardWidget::Toggle), "Run"),
                 labelled(param("syncToTransport", CardWidget::Toggle), "Follow transport")}),
        lane("pitch", "Pitch", {param("scaleRoot"), param("transpose", CardWidget::Knob)}),
        lane("shape", "Shape",
             {param("gate", CardWidget::Knob), param("velocity", CardWidget::Knob), param("chance", CardWidget::Knob)}),
        lane("time", "Time",
             {dimUnless(param("bpm", CardWidget::Knob), "syncToTransport", {"false"}), param("rate"),
              param("steps", CardWidget::Stepper)}),
    };
    return layout;
}

constexpr int kDrumRevision = 1;

CardLayout drumSequencerLayout() {
    CardLayout layout;
    layout.sections = {
        section("grid", std::nullopt, {view(CardView::DrumGrid)}),
        modeRow({labelled(param("run", CardWidget::Toggle), "Run"),
                 labelled(param("syncToTransport", CardWidget::Toggle), "Follow transport")}),
        lane("hero", "Whole beat", {param("density", CardWidget::Knob), param("chance", CardWidget::Knob)}),
        lane("shape", "Feel", {param("variation", CardWidget::Knob), param("swing", CardWidget::Knob)}),
        lane("time", "Time",
             {dimUnless(param("bpm", CardWidget::Knob), "syncToTransport", {"false"}),
              param("pattern", CardWidget::Knob)}),
    };
    return layout;
}

} // namespace

void registerSequencerCardLayouts(DefaultCardLayouts& defaults) {
    for (const char* type : {"Sequencer", "Poly Sequencer"})
        defaults.add(type, sequencerLayout(), kRevision);
    defaults.add("Drum Sequencer", drumSequencerLayout(), kDrumRevision);
}

} // namespace synth
