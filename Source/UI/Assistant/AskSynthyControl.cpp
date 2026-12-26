#include "AskSynthyControl.h"
#include "AskSynthyMenu.h"
#include "UI/Graph/ModDot/ModDotPopover.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

namespace synth::ui::asksynthy {

namespace {
// Every kind of component that holds controls of the project; a new kind is one more line here.
std::optional<Holder> holderOf(const juce::Component& component, const juce::Component& within) {
    if (const auto* card = dynamic_cast<const ModuleComponent*>(&component))
        return Holder{card->controlOwner(), card->controlAt(within)};
    if (const auto* macro = dynamic_cast<const MacroCardComponent*>(&component))
        return Holder{{}, macro->controlAt(within)};
    if (const auto* menu = dynamic_cast<const ModDotPopover*>(&component))
        return Holder{menu->controlOwner(), menu->controlAt(within)};
    return stripHolder(component, within);
}

// The words of the control of a module's window that is, or holds, `component`: something with a value (a slider, a
// list, a switch) or an editor that takes the keys and has a title (the EQ curve). A plain button is an action.
juce::String windowControlName(const juce::Component& component, const juce::Component& content) {
    for (const auto* c = &component; c != nullptr && c != &content; c = c->getParentComponent()) {
        const auto title = c->getTitle().isNotEmpty() ? c->getTitle() : c->getName();
        if (title.isEmpty() || dynamic_cast<const juce::TextEditor*>(c) != nullptr)
            continue;
        const auto* button = dynamic_cast<const juce::Button*>(c);
        const bool holdsValue =
            dynamic_cast<const juce::Slider*>(c) != nullptr || dynamic_cast<const juce::ComboBox*>(c) != nullptr;
        if (holdsValue || (button != nullptr ? button->isToggleable() || button->getClickingTogglesState()
                                             : c->getWantsKeyboardFocus()))
            return title;
    }
    return {};
}
} // namespace

juce::String ControlRef::label() const { return controlLabel(name, ownerName); }

std::optional<ControlRef> ownerRef(const juce::Component& component) {
    const auto holder = holderOf(component, component);
    return holder ? std::optional<ControlRef>(holder->self) : std::nullopt;
}

std::optional<ControlRef> controlAt(const juce::Component* component) {
    juce::String inWindow;
    bool throughWindow = false;
    for (const auto* at = component; at != nullptr;) {
        const juce::Component* opener = nullptr;
        for (const auto* c = at; c != nullptr && opener == nullptr; c = c->getParentComponent()) {
            if (const auto holder = holderOf(*c, *at)) {
                if (holder->control)
                    return holder->control;
                auto ref = holder->self;
                if (!throughWindow || inWindow.isEmpty() || ref.node == 0)
                    return std::nullopt;
                ref.control = "window:" + inWindow;
                ref.name = inWindow;
                return ref;
            }
            opener = openedFrom(*c);
            if (opener != nullptr && !throughWindow) {
                inWindow = windowControlName(*at, *c);
                throughWindow = true;
            }
        }
        at = opener;
    }
    return std::nullopt;
}

juce::String controlLabelAt(const juce::Component* component) {
    const auto found = controlAt(component);
    return found ? found->label() : juce::String();
}

} // namespace synth::ui::asksynthy
