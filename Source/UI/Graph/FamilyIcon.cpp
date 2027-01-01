// Concern: a module family's icon in its cable colour.
#include "UI/Graph/FamilyIcon.h"

#include "UI/Graph/CableColour.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
synth::theme::Icon iconOf(ModuleCategory family) {
    using synth::theme::Icon;
    switch (family) {
    case ModuleCategory::Sources:
        return Icon::CatSources;
    case ModuleCategory::Sequencing:
        return Icon::CatSequencing;
    case ModuleCategory::EnvelopesControl:
        return Icon::CatEnvelopes;
    case ModuleCategory::Filters:
        return Icon::CatFilters;
    case ModuleCategory::ModulationFX:
        return Icon::CatModulationFX;
    case ModuleCategory::TimeFX:
        return Icon::CatTimeFX;
    case ModuleCategory::Dynamics:
        return Icon::CatDynamics;
    case ModuleCategory::Utility:
        return Icon::CatUtility;
    }
    return Icon::CatUtility;
}
} // namespace

void FamilyIcon::paint(juce::Graphics& g, juce::Component& themed, juce::Rectangle<float> area) {
    if (!family_)
        return;
    if (drawable_ == nullptr) {
        auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&themed.getLookAndFeel());
        drawable_ = lf != nullptr ? lf->getIcon(iconOf(*family_)) : nullptr;
        if (drawable_ == nullptr)
            return;
        // The library tints every icon with the app theme's textMuted; a popover's own textMuted differs.
        drawable_->replaceColour(lf->getTheme().colors.textMuted,
                                 synth::theme::themeOf(themed).colors.cableCategory[(size_t)*family_]);
    }
    drawable_->drawWithin(g, area, juce::RectanglePlacement::centred, 1.0f);
}

} // namespace synth::ui
