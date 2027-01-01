// DefaultCardLayoutsMorph.cpp -- when the Morph 4, 5 and 6 knobs of the Filter and LFO cards show and grey. Rules, so a
// saved layout follows them too: a knob shows while the map is in 3D with its direction on, and is greyed with the
// reason while the map has too few shapes for it to count. docs/layout/module-card-layout.md#default-layouts.
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/CardBody/DefaultLayouts/DefaultCardLayoutsFamilies.h"

namespace synth {

namespace {

bool isOff(juce::AudioProcessor& module, const char* id) {
    auto* param = findParameterByID(&module, id);
    return param == nullptr || restingValueOf(*param) < 0.5f;
}

bool hasOtherFilterType(juce::AudioProcessor& module) {
    auto* type = findParameterByID(&module, "filterType");
    return type != nullptr && type->getText(restingValueOf(*type), 64) != "Custom";
}

int shapeCountOf(juce::AudioProcessor& module) {
    if (auto* filter = dynamic_cast<FilterModule*>(&module))
        return (int)filter->getCustomShapes().shapes.size();
    if (auto* lfo = dynamic_cast<LFOModule*>(&module))
        return (int)lfo->getCustomShapes().shapes.size();
    return 0;
}

} // namespace

std::vector<CardDimRule> morphDirectionRules(const juce::StringArray& alsoWatched) {
    std::vector<CardDimRule> rules;
    for (int i = 0; i < morph::kExtraDirections; ++i) {
        juce::StringArray watched{"morph3d", morph::kExtraSwitchIds[i]};
        watched.addArray(alsoWatched);

        CardDimRule hide{morph::kExtraValueIds[i], watched, [i](juce::AudioProcessor& module) {
                             return isOff(module, "morph3d") || isOff(module, morph::kExtraSwitchIds[i]) ||
                                    hasOtherFilterType(module);
                         }};
        hide.hides = true;
        hide.collapses = true;
        rules.push_back(std::move(hide));

        // Only while the knob shows: a disabled widget is no Tab stop, and a hidden one stays as built.
        CardDimRule tooFew{morph::kExtraValueIds[i], watched, [i](juce::AudioProcessor& module) {
                               return !isOff(module, "morph3d") && !isOff(module, morph::kExtraSwitchIds[i]) &&
                                      shapeCountOf(module) < morph::shapesForExtra(i);
                           }};
        tooFew.disabledHint = juce::String(morph::kExtraNames[i]) + " needs " + juce::String(morph::shapesForExtra(i)) +
                              " shapes: it has no effect until then";
        rules.push_back(std::move(tooFew));
    }
    return rules;
}

} // namespace synth
