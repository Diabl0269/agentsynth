// OnCardSurface.cpp -- forwards each question to the module card or the macro card under the editor.

#include "OnCardSurface.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

namespace synth::ui {

OnCardSurface::OnCardSurface(juce::Component* card)
    : module_(dynamic_cast<ModuleComponent*>(card))
    , macro_(dynamic_cast<MacroCardComponent*>(card)) {}

synth::CardBody* OnCardSurface::getCardBody() const {
    if (module_ != nullptr)
        return module_->getCardBody();
    return macro_ != nullptr ? macro_->getCardBody() : nullptr;
}

synth::cardbody::BodyGeometry OnCardSurface::bodyGeometry() const {
    return module_ != nullptr ? module_->bodyGeometry() : macro_->bodyGeometry();
}

juce::Rectangle<int> OnCardSurface::freePlaceArea() const {
    return module_ != nullptr ? module_->freePlaceArea() : juce::Rectangle<int>();
}

std::vector<juce::ToggleButton*> OnCardSurface::footerChromeToggles(bool visibleOnly) const {
    return module_ != nullptr ? module_->footerChromeToggles(visibleOnly) : std::vector<juce::ToggleButton*>();
}

void OnCardSurface::setLayoutHeld(bool held) const noexcept {
    if (module_ != nullptr)
        module_->setLayoutHeld(held);
    else if (macro_ != nullptr)
        macro_->setLayoutHeld(held);
}

void OnCardSurface::setBodyRebuiltCallback(std::function<void()> callback) const {
    if (macro_ != nullptr)
        macro_->setBodyRebuiltCallback(std::move(callback));
}

} // namespace synth::ui
