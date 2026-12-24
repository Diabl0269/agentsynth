// OnCardSurface.cpp -- forwards each question to the module card or the macro card under the editor.

#include "OnCardSurface.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"

namespace synth::ui {

OnCardSurface::OnCardSurface(juce::Component* card)
    : module_(dynamic_cast<ModuleComponent*>(card))
    , macro_(dynamic_cast<MacroCardComponent*>(card)) {}

OnCardSurface::Outline OnCardSurface::cardOutline(juce::Rectangle<float> cardArea, float themeRadius) const {
    if (macro_ != nullptr)
        return {cardArea, kMacroCardCornerRadius, (float)macro_face::kBandInset, macro_face::kPanelRadius};
    constexpr float kHalo = 1.0f; // a selected module card's halo reaches this far past its body
    constexpr float kWidth = 2.0f;
    const float radius = themeRadius + kHalo;
    return {cardBodyRect(cardArea).expanded(kHalo), radius, kWidth, radius - kWidth};
}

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

std::vector<juce::Component*> OnCardSurface::footerExtras() const {
    if (macro_ != nullptr && macro_->getPolyPill() != nullptr && macro_->getPolyPill()->isVisible())
        return {macro_->getPolyPill()};
    return {};
}

juce::String OnCardSurface::unitKey() const {
    return module_ != nullptr ? "n:" + juce::String((juce::int64)module_->getNodeId().uid) : "m:" + macroId();
}

juce::String OnCardSurface::macroId() const { return macro_ != nullptr ? macro_->getMacroId() : juce::String(); }

void OnCardSurface::layOutAtWidth(int width) const {
    if (module_ != nullptr)
        module_->layOutAtWidth(width);
    else if (macro_ != nullptr)
        macro_->layOutAtWidth(width);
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
