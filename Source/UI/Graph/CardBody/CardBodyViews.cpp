// CardBodyViews.cpp -- the view registry a card body builds its view items from. Each entry wraps an
// existing component from Source/UI/ModuleViews unchanged. The Threshold view is the one the automatic
// layout places (between the toggles and the knobs); the Envelope view is the ADSR's curve editor, which
// the card wires to the parameters (ModuleComponent's createEnvelopeCardControls) and whose card toggle
// opens and closes it; the gain-reduction view is placed by the Compressor and Limiter defaults. The
// scope, response, spectrum and LFO curve views are still built by ModuleComponent's own chrome and join
// this registry when a layout first places them.
#include "CardBodyViews.h"
#include "Modules/ADSRModule.h"
#include "Modules/BandMeterSource.h"
#include "Modules/GainReductionMeterSource.h"
#include "Modules/HardwareModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "Modules/ThresholdMeterSource.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/ModuleViews/BandMeterComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"
#include "UI/ModuleViews/GainReductionMeterComponent.h"
#include "UI/ModuleViews/HardwarePort/HardwarePortView.h"
#include "UI/ModuleViews/StepGrid/StepGridComponent.h"
#include "UI/ModuleViews/ThresholdControlComponent.h"

namespace synth {

namespace {

// Sample & Hold keeps its rotary Threshold knob, so its view is the meter alone. ADSR and Comparator
// embed the Threshold slider in the view so the slice sits on the live level bar, and get no knob.
juce::AudioParameterFloat* thresholdSliderParam(juce::AudioProcessor& module) {
    auto* src = dynamic_cast<ThresholdMeterSource*>(&module);
    auto* mb = dynamic_cast<ModuleBase*>(&module);
    if (src == nullptr || (mb != nullptr && mb->getModuleType() == ModuleType::SampleHold))
        return nullptr;
    return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&module, src->getThresholdParamID()));
}

std::unique_ptr<juce::Component> createThreshold(juce::AudioProcessor& module) {
    auto* src = dynamic_cast<ThresholdMeterSource*>(&module);
    if (src == nullptr)
        return nullptr;
    auto* param = thresholdSliderParam(module);
    auto view = std::make_unique<ThresholdControlComponent>(*src, param);
    if (auto* slider = view->getSlider())
        ui::glideOnRestore(*slider, ui::restoreGlideKey(module, *param));
    return view;
}

int thresholdHeight(juce::AudioProcessor& module) {
    return thresholdSliderParam(module) != nullptr ? ThresholdControlComponent::getSliderModeHeight()
                                                   : ThresholdControlComponent::getMeterOnlyHeight();
}

juce::String thresholdOwnedParam(juce::AudioProcessor& module) {
    auto* param = thresholdSliderParam(module);
    return param != nullptr ? param->paramID : juce::String();
}

const CardViewFactory kThreshold{createThreshold, thresholdHeight, thresholdOwnedParam};

// The ADSR's breakpoint editor: the same component, name and description the card's chrome built before.
std::unique_ptr<juce::Component> createEnvelope(juce::AudioProcessor& module) {
    if (dynamic_cast<ADSRModule*>(&module) == nullptr)
        return nullptr;
    auto editor = std::make_unique<synth::ui::CurveEditorComponent>();
    editor->setTitle("Envelope curve");
    editor->setDescription("Attack, hold, decay and release shape of the envelope");
    return editor;
}

constexpr int kEnvelopeViewHeight = 150;

int envelopeHeight(juce::AudioProcessor&) { return kEnvelopeViewHeight; }

juce::String noOwnedParam(juce::AudioProcessor&) { return {}; }

const CardViewFactory kEnvelope{createEnvelope, envelopeHeight, noOwnedParam};

// A multiband module's gain view is its band meters (each band's cut and lift); every other dynamics card's is one bar.
std::unique_ptr<juce::Component> createGainReduction(juce::AudioProcessor& module) {
    if (auto* bands = dynamic_cast<BandMeterSource*>(&module))
        return std::make_unique<BandMeterComponent>(*bands);
    auto* src = dynamic_cast<GainReductionMeterSource*>(&module);
    if (src == nullptr)
        return nullptr;
    return std::make_unique<GainReductionMeterComponent>(*src);
}

int gainReductionHeight(juce::AudioProcessor& module) {
    return dynamic_cast<BandMeterSource*>(&module) != nullptr ? BandMeterComponent::getHeight()
                                                              : GainReductionMeterComponent::getHeight();
}

const CardViewFactory kGainReduction{createGainReduction, gainReductionHeight, noOwnedParam};

// The sequencers' step grid; it edits the pattern, no parameter, and its height follows the lanes the node remembers.
std::unique_ptr<juce::Component> createStepGrid(juce::AudioProcessor& module) {
    auto* sequencer = dynamic_cast<SequencerModuleBase*>(&module);
    if (sequencer == nullptr)
        return nullptr;
    return std::make_unique<ui::StepGridComponent>(*sequencer);
}

int stepGridHeight(juce::AudioProcessor& module) {
    auto* sequencer = dynamic_cast<SequencerModuleBase*>(&module);
    return sequencer != nullptr ? ui::StepGridComponent::preferredHeightFor(*sequencer) : 0;
}

const CardViewFactory kStepGrid{createStepGrid, stepGridHeight, noOwnedParam};

std::unique_ptr<juce::Component> createDrumGrid(juce::AudioProcessor& module) {
    auto* sequencer = dynamic_cast<DrumSequencerModule*>(&module);
    return sequencer != nullptr ? std::make_unique<ui::DrumSequencerCardView>(*sequencer) : nullptr;
}

int drumGridHeight(juce::AudioProcessor& module) {
    auto* sequencer = dynamic_cast<DrumSequencerModule*>(&module);
    return sequencer != nullptr ? ui::DrumSequencerCardView::preferredHeightFor(*sequencer) : 0;
}

const CardViewFactory kDrumGrid{createDrumGrid, drumGridHeight, noOwnedParam};

// The Hardware module's port; its choice is the module's own state, no parameter.
std::unique_ptr<juce::Component> createHardwarePort(juce::AudioProcessor& module) {
    auto* hardware = dynamic_cast<HardwareModule*>(&module);
    return hardware != nullptr ? std::make_unique<ui::HardwarePortView>(*hardware) : nullptr;
}

int hardwarePortHeight(juce::AudioProcessor&) { return ui::HardwarePortView::preferredHeight(); }

const CardViewFactory kHardwarePort{createHardwarePort, hardwarePortHeight, noOwnedParam};

} // namespace

const CardViewFactory* findCardViewFactory(CardView view) {
    switch (view) {
    case CardView::Threshold:
        return &kThreshold;
    case CardView::Envelope:
        return &kEnvelope;
    case CardView::GainReduction:
        return &kGainReduction;
    case CardView::StepGrid:
        return &kStepGrid;
    case CardView::DrumGrid:
        return &kDrumGrid;
    case CardView::HardwarePort:
        return &kHardwarePort;
    default:
        return nullptr;
    }
}

bool cardViewAvailableFor(CardView view, juce::AudioProcessor& module) {
    if (findCardViewFactory(view) == nullptr)
        return false;
    switch (view) {
    case CardView::Threshold:
        return dynamic_cast<ThresholdMeterSource*>(&module) != nullptr;
    case CardView::Envelope:
        return dynamic_cast<ADSRModule*>(&module) != nullptr;
    case CardView::GainReduction:
        return dynamic_cast<GainReductionMeterSource*>(&module) != nullptr;
    case CardView::StepGrid:
        return dynamic_cast<SequencerModuleBase*>(&module) != nullptr;
    case CardView::DrumGrid:
        return dynamic_cast<DrumSequencerModule*>(&module) != nullptr;
    case CardView::HardwarePort:
        return dynamic_cast<HardwareModule*>(&module) != nullptr;
    default:
        return false;
    }
}

} // namespace synth
