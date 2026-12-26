#pragma once

// The chrome and parameter states each module type is swept in by the on-card editor's outline tests. Header-only; not
// registered in Tests/CMakeLists.txt.

#include "OnCardTestHelpers.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Layout/ActionTexts.h"
#include <functional>
#include <vector>

namespace oncard_test {

inline void setChoice(ModuleBase& module, const juce::String& paramId, const juce::String& choice) {
    for (auto* p : module.getParameters())
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p); c != nullptr && c->paramID == paramId)
            *c = c->choices.indexOf(choice);
}

inline void setParam(ModuleBase& module, const juce::String& paramId, float real) {
    for (auto* p : module.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p); r != nullptr && r->paramID == paramId)
            r->setValueNotifyingHost(r->convertTo0to1(real));
}

/** One chrome or parameter state of a module type: how to prepare the module and the card before the editor opens. */
struct Variant {
    juce::String name;
    std::function<void(ModuleBase&)> module;
    std::function<void(ModuleComponent&)> card;
};

inline std::vector<Variant> variantsOf(const juce::String& type) {
    std::vector<Variant> variants;
    variants.push_back({"default", {}, {}});
    variants.push_back({"panels",
                        [](ModuleBase& m) {
                            synth::CardViewState view;
                            view.showScope = true;
                            view.showResponse = true;
                            view.showSpectrum = true;
                            view.showMorphMap = true;
                            m.setCardViewState(view);
                        },
                        [](ModuleComponent& card) {
                            for (auto* child : card.getChildren())
                                if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child);
                                    toggle != nullptr && toggle->getTitle() == synth::ui::actiontext::kShowEnvelope)
                                    toggle->setToggleState(true, juce::sendNotificationSync);
                        }});
    if (type == "Filter")
        variants.push_back({"custom", [](ModuleBase& m) { setChoice(m, "filterType", "Custom"); }, {}});
    if (type == "LFO") {
        variants.push_back({"custom", [](ModuleBase& m) { setChoice(m, "shape", "Custom"); }, {}});
        variants.push_back({"free", [](ModuleBase& m) { setParam(m, "mode", 0.0f); }, {}});
    }
    if (type == "Oscillator")
        for (const bool poly : {false, true})
            for (const int unison : {1, 7})
                for (const char* rate : {"Follow notes", "Fixed"})
                    variants.push_back({juce::String(poly ? "poly" : "mono") + " unison " + juce::String(unison) +
                                            " rate " + rate + " more open",
                                        [=](ModuleBase& m) {
                                            setParam(m, "poly", poly ? 1.0f : 0.0f);
                                            setParam(m, "unison", (float)unison);
                                            setChoice(m, "rateMode", rate);
                                        },
                                        [](ModuleComponent& card) { card.getCardBody()->setMoreUnfolded(true); }});
    return variants;
}

} // namespace oncard_test
