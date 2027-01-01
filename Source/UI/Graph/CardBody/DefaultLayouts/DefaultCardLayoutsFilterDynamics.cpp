// DefaultCardLayoutsFilterDynamics.cpp -- the code-default card layouts of Filter, Compressor, Limiter and Gate.
// Each type registers with defaults.add(type, layout, revision, dimRules), built with the cardlayout::
// helpers (DefaultCardLayoutsFamilies.h); a type left out draws the automatic layout. All four are lane grids
// (docs/layout/module-card-layout.md#lane-presentation): lanes by role, Mix, Pan and the output control in the Out
// lane, and the picture on top (the Filter's response view is card chrome, the dynamics cards' gain-reduction meter is
// a view). docs/layout/module-card-layout.md#default-layouts.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"

namespace synth {

namespace {

using namespace cardlayout;

// The Filter. The response picture above the mode row is card chrome (ModuleComponentFilterPicture.cpp) with its Show
// Response and Show Spectrum icons; the mode row holds the Type menu on the left and Poly at its
// right end. Key Track never dims: the card knows no cable, so it cannot tell an unplugged Pitch input. The Custom type
// uses Cutoff and Resonance too, so the lanes are the same in every type: in Custom, Shift and Depth join the Shape
// lane (a second column) with Resonance Mode under both columns, and Morph X and Morph Y join Key Track in the Motion
// lane. Motion's knobs are small in every type and stack from the top of the band, so it is never taller than the Out
// lane beside it and Key Track stays put when the type changes. The morph map and its pills are card chrome under the
// body (MorphShapesCard).
CardLayout filterLayout() {
    CardLayout layout;
    layout.sections = {
        modeRow({param("filterType"), param("poly")}),
        lane("hero", "Cutoff", {param("cutoff", CardWidget::KnobLarge)}),
        lane("shape", "Shape",
             {param("resonance"), param("drive"), showWhen(param("shift"), "filterType", {"Custom"}),
              showWhen(param("depth"), "filterType", {"Custom"}),
              underColumns(showWhen(param("resonanceMode"), "filterType", {"Custom"}))}),
        smallKnobs(
            lane("motion", "Motion",
                 {param("keyTrack"), showWhen(param("morphX"), "filterType", {"Custom"}),
                  showWhen(param("morphY"), "filterType", {"Custom"}), showWhen(param("morphZ"), "morph3d", {"true"}),
                  showWhen(param("morph4"), "morph4d", {"true"}), showWhen(param("morph5"), "morph5d", {"true"}),
                  showWhen(param("morph6"), "morph6d", {"true"})})),
        outLane({param("mix"), param("pan"), labelled(param("outputLevel"), "Output")}),
    };
    return layout;
}

// The meter first, so the reduction reads at a glance above the controls that cause it, then the lanes. Threshold is a
// tall fader that spans both rows of the Hero lane; "Makeup Gain (dB)" is relabelled Makeup, the output control's name
// on a compressor. No mode row: the card has no mode switch and no mode-row pills, so nothing would stand in it.
CardLayout compressorLayout() {
    CardLayout layout;
    layout.sections = {
        section("meter", std::nullopt, {view(CardView::GainReduction)}),
        lane("hero", "Threshold", {param("threshold", CardWidget::FaderVLong)}),
        lane("shape", "Shape", {param("ratio"), param("knee")}),
        lane("time", "Time", {param("attack"), param("release")}),
        outLane({param("mix"), param("pan"), labelled(param("makeupGain"), "Makeup")}),
    };
    return layout;
}

// The meter, then the Threshold fader as the hero, Input Gain, Release, and the Out lane: Pan and Ceiling (the
// limiter's output control; it has no Mix, the lookahead latency would misalign the dry signal).
CardLayout limiterLayout() {
    CardLayout layout;
    layout.sections = {
        section("meter", std::nullopt, {view(CardView::GainReduction)}),
        lane("hero", "Threshold", {param("threshold", CardWidget::FaderVLong)}),
        lane("shape", "Shape", {param("inputGain")}),
        lane("time", "Time", {param("release")}),
        outLane({param("pan"), param("ceiling")}),
    };
    return layout;
}

// The Threshold view needs live level telemetry the Gate does not publish yet, so Threshold is a knob (the hero).
CardLayout gateLayout() {
    CardLayout layout;
    layout.sections = {
        lane("hero", "Threshold", {param("threshold", CardWidget::KnobLarge)}),
        lane("shape", "Shape", {param("range")}),
        lane("time", "Time", {param("attack"), param("hold"), param("release")}),
        outLane({param("mix"), param("pan"), labelled(param("outputLevel"), "Output")}),
    };
    return layout;
}

// The Multiband Compressor: the three band meters on top (each band's cut and lift), Depth as the hero, the gain law in
// Shape, Time alone, then the Bands lane (each band's gain, with the two split points under the gains they divide).
CardLayout multibandCompressorLayout() {
    CardLayout layout;
    layout.sections = {
        section("meter", std::nullopt, {view(CardView::GainReduction)}),
        lane("hero", "Depth", {param("depth", CardWidget::KnobLarge)}),
        lane("shape", "Shape", {param("threshold"), param("upward"), param("downward")}),
        lane("time", "Time", {param("time")}),
        lane("bands", "Bands",
             {param("lowGain"), param("lowSplit"), param("midGain"), param("highSplit"), param("highGain")}),
        outLane({param("pan"), labelled(param("outputLevel"), "Output")}),
    };
    return layout;
}

// Morph Z belongs to the map's 3D switch on the Custom type. A rule, so a saved layout hides it too. It reads the
// parameters by id: including the module header here would widen its reach for two values.
CardDimRule filterDepthRule() {
    CardDimRule rule{"morphZ", {"morph3d", "filterType"}, [](juce::AudioProcessor& module) {
                         auto* depth = findParameterByID(&module, "morph3d");
                         auto* type = findParameterByID(&module, "filterType");
                         return depth != nullptr && type != nullptr &&
                                (restingValueOf(*depth) < 0.5f || type->getText(restingValueOf(*type), 64) != "Custom");
                     }};
    rule.hides = true;
    rule.collapses = true;
    return rule;
}

} // namespace

void registerFilterDynamicsCardLayouts(DefaultCardLayouts& defaults) {
    auto filterRules = morphDirectionRules({"filterType"});
    filterRules.push_back(filterDepthRule());
    defaults.add("Filter", filterLayout(), 11, std::move(filterRules));
    defaults.add("Compressor", compressorLayout(), 3);
    defaults.add("Limiter", limiterLayout(), 3);
    defaults.add("Gate", gateLayout(), 3);
    defaults.add("Multiband Compressor", multibandCompressorLayout(), 1);
}

} // namespace synth
