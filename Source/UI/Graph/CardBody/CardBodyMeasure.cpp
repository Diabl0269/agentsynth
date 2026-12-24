// CardBodyMeasure.cpp -- a card's size before any component exists (the library drag ghost, drop
// placement), measured from the same card-body plan and layout walk the real card uses, so the
// estimate and the real card agree by construction. The port gutter and the chrome rows around the
// body follow ModuleComponent's own rules (getContentTopY, getPortCenter, the knob-bound jack rule,
// and the rows layoutDefaultContent adds), keyed on the same module predicates its constructor uses.
// The plan is built from the type's code default (as a fresh card resolves it with no stored layout),
// its conditions read at the fresh module's default values.
// ModuleComponentTest.EstimatedModuleSizesMatchTheRealComponents pins every library type.
#include "CardBodyMeasure.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyLayoutWalk.h"
#include "Modules/CardWidthSteps.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/SamplerModule.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/MissingSoundNotice.h"
#include "UI/Layout/LayoutUtil.h"
#include <map>

namespace synth {

namespace {

using namespace cardbody;

// The knob a modulation target lands on, by the card's own rule (ModuleComponent::
// sliderIndexForModTarget): the knob of its bound parameter, else the knob named like the jack. Only a
// knob on the card counts: placed in a shown section (a swapped-out one keeps its cell), never one in
// the folded More row, and never one in a tab section: its cable lands on it while its tab shows, but its jack
// keeps its gutter row on every tab (ModuleComponent::knobAnchorForVisibleInputJack).
bool targetHasShownKnob(const CardBodyPlan& plan, ModuleBase& module, const ModulationTarget& target) {
    const auto* bound = module.parameterForModTarget(target);
    // The Sampler's Start and End are handles on its waveform, not body items.
    if (bound != nullptr && module.getModuleType() == ModuleType::Sampler &&
        (bound->paramID == "start" || bound->paramID == "end"))
        return true;
    for (int i = 0; i < (int)plan.items.size(); ++i) {
        const auto& item = plan.items[(size_t)i];
        if (!isContinuousKind(item.kind) || !(plan.isOnCard(i) || plan.isInAltGroup(i)) || plan.isTabbed(i))
            continue;
        if (bound != nullptr ? item.param == bound : item.param->getName(100) == target.name)
            return true;
    }
    return false;
}

// ModuleComponent::isInputJackKnobBound: the FIRST target on visible jack `jack` decides, through the
// first target sharing its channel.
bool jackIsKnobBound(const CardBodyPlan& plan, ModuleBase& module, int jack) {
    const auto targets = module.getModulationTargets();
    for (const auto& target : targets) {
        if (module.mapInputChannel(target.channelIndex).visibleJackIndex != jack)
            continue;
        if (target.knobOnly)
            return true; // never a gutter row (ModuleComponent::drawnInputJackIndices)
        for (const auto& sameChannel : targets)
            if (sameChannel.channelIndex == target.channelIndex)
                return targetHasShownKnob(plan, module, sameChannel);
        return false;
    }
    return false;
}

// The card's width as the plan's own content has it (a lane grid wider than the type's base widens it).
int cardWidthFor(ModuleBase& module, const CardBodyPlan& plan) {
    return cardContentWidth(module.getModuleType(), cardBodyLaneWidthNeeded(plan));
}

// ModuleComponent::getContentTopY: the lowest drawn jack, column-major in two columns on a double-width
// card with more than ten drawn inputs (getInputPortColumns, getPortCenter).
int contentTopY(const CardBodyPlan& plan, ModuleBase& module, int width) {
    const int header = ModuleComponent::kPortGutterHeaderHeight;
    int y = header + (module.acceptsMidi() || module.producesMidi() ? 30 : 0);
    const int portOffset = module.producesMidi() ? 20 : 0;
    int drawn = 0;
    for (int i = 0; i < module.getVisibleInputPortCount(); ++i)
        if (!jackIsKnobBound(plan, module, i))
            ++drawn;
    const int columns = width >= synth::LayoutUtil::kDoubleWidth && drawn > 10 ? 2 : 1;
    const int rows = (drawn + columns - 1) / columns;
    if (rows > 0)
        y = std::max(y, header + portOffset + (rows - 1) * 20 + 20 + kPortLabelClearance);
    if (const int outs = module.getVisibleOutputPortCount(); outs > 0)
        y = std::max(y, header + portOffset + (outs - 1) * 20 + 20 + kPortLabelClearance);
    return y;
}

// The ADSR's Show Envelope Graph toggle exists when its layout places the Envelope view.
bool hasEnvelopeToggle(const CardBodyPlan& plan, ModuleBase& module) {
    if (module.getModuleType() != ModuleType::ADSR)
        return false;
    for (const auto& item : plan.items)
        if (item.kind == CardBodyItem::Kind::View && item.view == CardView::Envelope)
            return true;
    return false;
}

// The chrome toggles a fresh card shows, in footerChromeToggles' order (the Filter's Show Response and Show Spectrum
// are icons on its picture, not pills).
std::vector<CardFooterExtra> freshChromeToggles(const CardBodyPlan& plan, ModuleBase& module) {
    std::vector<CardFooterExtra> toggles;
    if (hasEnvelopeToggle(plan, module))
        toggles.push_back({nullptr, kShowEnvelopeText});
    return toggles;
}

// The chrome toggles join the mode row of a lane card without a footer, as the live card gives them.
void addFreshChromeToggles(CardBodyPlan& plan, ModuleBase& module) {
    if (!plan.hasFooter() && plan.hasModeRow())
        for (const auto& toggle : freshChromeToggles(plan, module))
            plan.modeRowPills.push_back({nullptr, toggle.text});
}

// The rows layoutDefaultContent adds below the body: the ADSR's Show Envelope Graph row (or, on a card
// with a footer, the footer row holding it), then the folded More row.
int measureRowsBelowBody(const CardBodyPlan& plan, ModuleBase& module, int y, const BodyGeometry& g) {
    if (plan.hasFooter()) {
        y = layoutCardBodyFooter(plan, freshChromeToggles(plan, module), y, g, /*apply*/ false);
    } else {
        if (hasEnvelopeToggle(plan, module) && !plan.hasModeRow()) // on a lane card it is a pill in the mode row
            y += kRowHeight + 2;
    }
    if (!plan.more.empty())
        y += kMoreRowGap + kRowHeight + 2;
    return y;
}

// The fresh card's size: its width, and its height from the port gutter, Sampler or Wavetable chrome, the body, then
// the rows below it. Nullopt when the fresh module would open a section this does not model (a remembered view, a
// Custom LFO).
std::optional<juce::Point<int>> measureSize(ModuleBase& module, const DefaultCardLayouts& defaults) {
    const auto view = module.getCardViewState();
    if (view.showScope)
        return std::nullopt;
    if (dynamic_cast<LFOModule*>(&module) != nullptr)
        if (auto* shape = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&module, "shape"));
            shape != nullptr && shape->getIndex() == LFOModule::kCustomShapeIndex)
            return std::nullopt;

    const auto* entry = defaults.find(AIStateMapper::getFactoryTypeName(&module));
    auto plan = entry != nullptr ? CardBodyPlan::forModule(module, entry->layout, entry->dimRules)
                                 : CardBodyPlan::forModule(module, std::nullopt);
    addFreshChromeToggles(plan, module);
    const int width =
        cardwidth::widthFor(cardWidthFor(module, plan), entry != nullptr ? entry->layout.widthStep : std::nullopt);
    const bool macros = module.getModuleType() == ModuleType::MacroControl;
    const auto g = BodyGeometry::forCardWidth(width, macros ? kMacroJackGutter : 0);
    int y = contentTopY(plan, module, width);
    const int jackClear = y;
    if (macros)
        y = ModuleComponent::kPortGutterHeaderHeight;    // the body sits beside its jacks, under the header
    if (dynamic_cast<FilterModule*>(&module) != nullptr) // the icon row and the response picture, then the block gap
        y += kFilterPictureStripHeight + (view.responseShown() ? kFilterPictureHeight : 0) + kBlockGap;
    if (dynamic_cast<SamplerModule*>(&module) != nullptr)
        y += kWaveformHeight + 8 + kRowHeight + 8;
    if (auto* kit = dynamic_cast<DrumKitModule*>(&module)) // the picker row, then the pads above the body
        y += ui::DrumKitChrome::height() + ui::MissingSoundNotice::heightFor(*kit) +
             ui::DrumKitPadsSection::height(*kit);
    if (module.getModuleType() == ModuleType::Wavetable) // beside the jack gutter on its double-width card
        y = std::max(y, ModuleComponent::wavetableChromeBottomY());
    y = layoutCardBodySections(plan, &module, y, g, /*apply*/ false);
    if (macros)
        y = std::max(y, jackClear);
    y = measureRowsBelowBody(plan, module, y, g);
    return juce::Point<int>(width, std::max(100, y + kBottomPadding));
}

} // namespace

int cardContentWidth(ModuleType type, int lanesWidth) {
    return type == ModuleType::MacroControl ? synth::LayoutUtil::kDoubleWidth
           : type == ModuleType::Wavetable || type == ModuleType::Sequencer || type == ModuleType::PolySequencer
               ? std::max(synth::LayoutUtil::kDoubleWidth, lanesWidth)
               : std::max(synth::LayoutUtil::kSingleWidth, lanesWidth);
}

int measureCardContentWidth(juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
                            const std::vector<CardDimRule>& dimRules) {
    auto* base = dynamic_cast<ModuleBase*>(&module);
    if (base == nullptr)
        return synth::LayoutUtil::kSingleWidth;
    auto plan = CardBodyPlan::forModule(module, layout, dimRules);
    addFreshChromeToggles(plan, *base);
    return cardWidthFor(*base, plan);
}

std::optional<juce::Point<int>> measureDataDrivenCardSize(const juce::String& typeName) {
    static std::map<juce::String, std::optional<juce::Point<int>>> cache;
    const auto it = cache.find(typeName);
    if (it != cache.end())
        return it->second;
    return cache[typeName] = measureDataDrivenCardSizeWith(typeName, DefaultCardLayouts::builtIn());
}

std::optional<juce::Point<int>> measureDataDrivenCardSizeWith(const juce::String& typeName,
                                                              const DefaultCardLayouts& defaults) {
    auto processor = AIStateMapper::createModule(typeName);
    auto* module = dynamic_cast<ModuleBase*>(processor.get());
    if (module == nullptr || !cardBodyLayoutIsDataDriven(*module) || module->getModuleType() == ModuleType::AudioInput)
        return std::nullopt;
    return measureSize(*module, defaults);
}

} // namespace synth
