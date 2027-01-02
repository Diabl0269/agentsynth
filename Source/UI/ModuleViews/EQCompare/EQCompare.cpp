#include "EQCompare.h"

#include "UI/ModuleViews/EQHintLine.h"

namespace synth::ui {

namespace {
constexpr const char* kNoChannelNotice = "This EQ plays into no single channel, so it is heard at its own output.";
} // namespace

EQCompare::EQCompare(juce::Component& window, EQCurveComponent& curve, EQHintLine& hint, EqCompareSource& source,
                     const juce::String& eqUuid)
    : curve_(curve)
    , hint_(hint)
    , model_(std::make_shared<EQCompareModel>(source, eqUuid))
    , layer_(std::make_unique<EQCompareLayer>(curve, model_)) {
    window.addAndMakeVisible(*layer_);
    model_->addListener(this);
}

EQCompare::~EQCompare() { model_->removeListener(this); }

void EQCompare::layOut() { layer_->setBounds(curve_.getBounds()); }

void EQCompare::compareChanged() {
    const bool comparing = !model_->compared().empty();
    hint_.setNotice(comparing && model_->channels().noSingleChannel ? kNoChannelNotice : juce::String());
}

} // namespace synth::ui
