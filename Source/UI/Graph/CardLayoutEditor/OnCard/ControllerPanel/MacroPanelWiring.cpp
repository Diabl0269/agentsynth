// MacroPanelWiring.cpp -- the Macros controller fields shared by Edit Layout's panel and the controller's settings.
#include "MacroPanelWiring.h"
#include "Modules/MacroControlModule.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardControlOptions.h"
#include <utility>

namespace synth::ui {

void wireMacroPanel(CardLayoutControlPanel& panel, const juce::String& paramId, MacroPanelWrites writes) {
    panel.onShowAs = std::move(writes.showAs);
    panel.onMacroName = [set = writes.setKnob](const juce::String& text) { set(text, std::nullopt); };
    panel.onMacroPolarity = [set = std::move(writes.setKnob)](bool bipolar) { set(std::nullopt, bipolar); };
    panel.onXYPartner = [paramId, edit = writes.editLayout](const juce::String& yParamId) {
        edit([paramId, yParamId](CardLayout l, std::optional<int> section) {
            return withXYPartner(std::move(l), paramId, yParamId, section);
        });
    };
    panel.onButtonMode = [paramId, edit = std::move(writes.editLayout)](bool momentary) {
        edit([paramId, momentary](CardLayout l, std::optional<int> section) {
            return withButtonMomentary(std::move(l), paramId, momentary, section);
        });
    };
}

void addMacroKnobOptions(ControlOptions& options, const OnCardLayoutSource& source, bool yAxis) {
    const auto knob = source.macroKnob(options.paramId);
    if (!knob.has_value())
        return;
    const auto* macros = knob->module;
    const auto read = [macros](int index) {
        return ControlOptions::MacroKnob{index, macros->getMacroName(index), macros->isBipolar(index)};
    };
    options.macroKnob = read(knob->index);
    if (options.widget != CardWidget::XYPad)
        return;
    if (yAxis && options.yParamId.has_value())
        if (const auto y = source.macroKnob(*options.yParamId); y.has_value())
            options.macroKnob = read(y->index);
    // The Y axis can be any other macro the bank shows; the one the layout names is selected.
    ControlOptions::XYPartner partner;
    for (int i = 0; i < macros->getMacroCount(); ++i) {
        if (i == knob->index)
            continue;
        const auto id = "macro" + juce::String(i + 1);
        if (options.yParamId == id)
            partner.selected = (int)partner.ids.size();
        partner.ids.push_back(id);
        partner.names.add(macros->getMacroName(i));
    }
    options.xyPartner = std::move(partner);
}

void placePanelBox(juce::CallOutBox& box, std::optional<oncard::PanelSide> side, juce::Rectangle<int> screenArea) {
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(screenArea);
    const auto fitIn = display != nullptr ? display->userArea : screenArea.expanded(4000);
    box.updatePosition(side.has_value() ? oncard::areaKeepingSide(*side, screenArea) : screenArea, fitIn);
}

} // namespace synth::ui
