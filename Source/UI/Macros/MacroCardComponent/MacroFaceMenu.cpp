// MacroFaceMenu.cpp -- a face control's right-click menu: the member module card's own Automate and MIDI Learn items
// (and a Filter cutoff's Snap to notes), built by the same helpers, under a Macros controller's "Edit controller...".
// The module card's "Modulate" and card layout items are left out: they act on the module card's own controls and
// layout, which a folded macro does not show.
#include "AudioEngine/AudioEngine.h"
#include "MacroCardComponent.h"
#include "MacroFaceBodyHost.h"
#include "UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroControllerPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/CutoffNoteSnap.h"
#include "UI/MidiRemote/NodeParamMenu.h"

namespace synth {

bool MacroFaceBodyHost::showControlMenu(juce::Component* from, std::optional<juce::Rectangle<int>> screenAnchor) {
    for (auto* c = from; c != nullptr && c != &card_; c = c->getParentComponent()) {
        for (auto& [uid, m] : members_) {
            const auto* entry = m.registry.find(c);
            if (entry == nullptr)
                continue;
            auto* param = dynamic_cast<juce::RangedAudioParameter*>(entry->param);
            auto* node = editor_.getAudioEngine().getGraph().getNodeForId(m.node);
            if (param == nullptr || node == nullptr)
                return false;
            const auto name = ui::midilearn::paramMenuName(node->getProcessor(), *param);
            auto* slider = dynamic_cast<juce::Slider*>(c);
            juce::PopupMenu menu;
            ui::appendEditControllerMenuItem(menu, editor_, ui::macroControllerAt(editor_, from));
            // A member deleted or undone while the menu is open leaves its items doing nothing.
            const auto stillThere = [alive = ui::midilearn::whileAlive(card_), &editor = editor_, id = m.node] {
                return alive() && editor.getAudioEngine().getGraph().getNodeForId(id) != nullptr;
            };
            if (slider != nullptr) // as on a module card: only a knob or fader can be automated from its menu
                ui::midilearn::appendAutomateItem(menu, editor_, m.node, param->paramID, name, stillThere);
            ui::midilearn::appendNodeMidiLearnItems(menu, editor_, m.node, param->paramID, name, stillThere);
            if (slider != nullptr)
                ui::cutoffsnap::appendMenuItems(menu, node->getProcessor(), param, slider);
            if (menu.getNumItems() == 0)
                return false;
            card_.showFaceMenu(menu, screenAnchor);
            return true;
        }
    }
    return false;
}

std::optional<ui::asksynthy::ControlRef> MacroFaceBodyHost::controlAt(const juce::Component& within) const {
    for (const auto* c = &within; c != nullptr && c != &card_; c = c->getParentComponent())
        for (const auto& [uid, m] : members_)
            if (const auto* entry = m.registry.find(c); entry != nullptr && entry->param != nullptr) {
                ui::asksynthy::ControlRef ref;
                ref.canvas = &editor_;
                ref.node = uid;
                ref.ownerName = ui::midilearn::nodeOwnerName(editor_, m.node);
                ref.control = entry->paramId;
                const auto name = ui::midilearn::paramNameNow(editor_, m.node, entry->paramId);
                ref.name = name.isNotEmpty() ? name : entry->param->getName(100);
                return ref;
            }
    return std::nullopt;
}

// Knobs, faders, combos and pills all ignore a popup press themselves, so it starts no value gesture.
void MacroFaceBodyHost::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu())
        showControlMenu(e.eventComponent, std::nullopt);
}

} // namespace synth

std::optional<synth::ui::asksynthy::ControlRef> MacroCardComponent::controlAt(const juce::Component& within) const {
    return faceHost_ != nullptr ? faceHost_->controlAt(within) : std::nullopt;
}
