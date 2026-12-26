// Concern: locating components by id and turning them into JSON for the test-mode client.

#include "TestMode/TestModeComponents.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "TestMode/TestModeStateProvider.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Theme/BipolarMark.h"
#include <functional>
#if !JUCE_WINDOWS
#include <cxxabi.h>
#endif

namespace synth::testmode {

namespace {

// Where the jack drawn as `label` sits on `card`, or nothing. The labels are the ones the card paints
// (ModuleComponent::paint), so a name never depends on the card's size or on which jacks hold a cable.
std::optional<juce::Point<int>> jackCentre(ModuleComponent& card, const juce::String& label, bool isInput,
                                           bool& onKnob) {
    auto* processor = card.getModule();
    if (processor == nullptr)
        return {};
    if (label == (isInput ? "Midi In" : "Midi Out") && (isInput ? processor->acceptsMidi() : processor->producesMidi()))
        return card.getMidiPortCenter(!isInput);

    if (auto* module = dynamic_cast<ModuleBase*>(processor)) {
        const int count = isInput ? module->getVisibleInputPortCount() : module->getVisibleOutputPortCount();
        for (int i = 0; i < count; ++i) {
            if ((isInput ? module->getInputPortLabel(i) : module->getOutputPortLabel(i)) != label)
                continue;
            onKnob = isInput && card.isInputJackKnobBound(i);
            return card.getPortCenter(i, isInput);
        }
        return {};
    }

    // Audio Input and Audio Output are bare graph processors. Output's Right is drawn "Right (follows L)" while only
    // Left is cabled; "Right" names it in both states.
    using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    auto* io = dynamic_cast<IOProcessor*>(processor);
    if (io == nullptr)
        return {};
    const bool isOutputCard = io->getType() == IOProcessor::audioOutputNode;
    const int count = isInput ? processor->getTotalNumInputChannels() : processor->getTotalNumOutputChannels();
    for (int i = 0; i < count; ++i) {
        auto drawn = juce::String(isInput ? "In " : "Out ") + juce::String(i);
        if (isInput && isOutputCard)
            drawn = synth::ui::audioOutputJackLabel(i, false);
        else if (i < 2)
            drawn = i == 0 ? "Left" : "Right";
        if (drawn == label)
            return card.getPortCenter(i, isInput);
    }
    return {};
}

// "jack:in:<label>" / "jack:out:<label>" on a module card. A jack is not a component, so the answer is the card plus a
// point; a point something else sits on is refused, since a click there would silently land on that instead.
Lookup findJack(juce::Component& owner, const juce::String& part) {
    Lookup out;
    const bool isInput = part.startsWith("jack:in:");
    const auto label = part.fromFirstOccurrenceOf(isInput ? "jack:in:" : "jack:out:", false, false);
    auto* card = dynamic_cast<ModuleComponent*>(&owner);
    bool onKnob = false;
    const auto centre = card != nullptr ? jackCentre(*card, label, isInput, onKnob) : std::nullopt;
    if (!centre.has_value()) {
        out.error = "no jack \"" + part + "\" on \"" + owner.getComponentID() + "\"";
        return out;
    }
    if (onKnob) {
        out.error = "\"" + part + "\" on \"" + card->getComponentID() + "\" is drawn on its knob, not as a jack";
        return out;
    }
    auto* top = card->getTopLevelComponent();
    auto* hit = top->getComponentAt(top->getLocalPoint(card, *centre));
    if (hit != card && (hit == nullptr || !card->isParentOf(hit))) {
        while (hit != nullptr && hit->getComponentID().isEmpty())
            hit = hit->getParentComponent();
        out.error = "\"" + part + "\" on \"" + card->getComponentID() + "\" is covered by \"" +
                    (hit != nullptr ? hit->getComponentID() : juce::String("nothing (off the window)")) + "\"";
        return out;
    }
    out.component = card;
    out.anchor = *centre;
    return out;
}

// "fold" on a macro card: the open macro's own fold control, painted on the canvas hull. The answer is the card plus
// the control's centre in the card's coordinates (the card is hidden while the macro is open, its position is not).
Lookup findFoldControl(juce::Component& owner) {
    Lookup out;
    const auto* card = dynamic_cast<MacroCardComponent*>(&owner);
    const auto bounds = card != nullptr ? card->getFoldControlBoundsForTest() : juce::Rectangle<int>();
    if (bounds.isEmpty()) {
        out.error = "\"" + owner.getComponentID() + "\" has no fold control: it is not an open macro";
        return out;
    }
    out.component = &owner;
    out.anchor = bounds.getCentre();
    return out;
}

juce::var rectToVar(juce::Rectangle<int> r) {
    auto* o = new juce::DynamicObject();
    o->setProperty("x", r.getX());
    o->setProperty("y", r.getY());
    o->setProperty("w", r.getWidth());
    o->setProperty("h", r.getHeight());
    return juce::var(o);
}

juce::Rectangle<int> boundsInWindow(const juce::Component& c) {
    auto bounds = c.getScreenBounds();
    if (const auto* window = findMainWindow())
        bounds = bounds.translated(-window->getScreenX(), -window->getScreenY());
    return bounds;
}

// Depth first; stops when `visit` returns true.
bool walk(juce::Component& c, const std::function<bool(juce::Component&)>& visit) {
    if (visit(c))
        return true;
    for (auto* child : c.getChildren())
        if (walk(*child, visit))
            return true;
    return false;
}

bool walkDesktop(const std::function<bool(juce::Component&)>& visit) {
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i); top != nullptr && walk(*top, visit))
            return true;
    return false;
}

using Match = std::function<bool(const juce::Component&)>;

// The first match, preferring one that is showing.
juce::Component* firstMatch(const std::function<void(const std::function<bool(juce::Component&)>&)>& scan,
                            const Match& match) {
    juce::Component* any = nullptr;
    juce::Component* showing = nullptr;
    scan([&](juce::Component& c) {
        if (!match(c))
            return false;
        if (any == nullptr)
            any = &c;
        if (c.isShowing()) {
            showing = &c;
            return true;
        }
        return false;
    });
    return showing != nullptr ? showing : any;
}

juce::Component* findOne(const juce::String& id, juce::Component* within) {
    const auto scan = [within](const std::function<bool(juce::Component&)>& visit) {
        if (within != nullptr)
            walk(*within, visit);
        else
            walkDesktop(visit);
    };
    const Match matchers[] = {
        [&](const juce::Component& c) {
            if (c.getComponentID() == id)
                return true;
            // A card's number can shift when another of its type is added or removed: its live title is the truth.
            const auto* card = dynamic_cast<const ModuleComponent*>(&c);
            return card != nullptr && id.startsWith("card:") && "card:" + card->cardTitle() == id;
        },
        [&](const juce::Component& c) { return c.getName() == id; },
        [&](const juce::Component& c) { return c.getTitle() == id; },
        // Last: what a screen reader says, the only name a pop-up menu row has.
        [&](const juce::Component& c) {
            auto* handler = c.isShowing() ? const_cast<juce::Component&>(c).getAccessibilityHandler() : nullptr;
            return handler != nullptr && handler->getTitle() == id;
        },
    };
    for (const auto& matcher : matchers)
        if (auto* found = firstMatch(scan, matcher))
            return found;
    return nullptr;
}

} // namespace

juce::Component* findMainWindow() {
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i))
            if (auto* window = dynamic_cast<juce::ResizableWindow*>(top))
                if (dynamic_cast<MainComponent*>(window->getContentComponent()) != nullptr)
                    return top;
    return desktop.getNumComponents() > 0 ? desktop.getComponent(0) : nullptr;
}

Lookup findComponent(const juce::String& id) {
    Lookup out;
    juce::StringArray parts;
    parts.addTokens(id, ">", "");
    parts.trim();
    parts.removeEmptyStrings();
    if (parts.isEmpty()) {
        out.error = "empty component id";
        return out;
    }
    juce::Component* current = nullptr;
    for (const auto& part : parts) {
        if (current != nullptr && part == "fold" && part == parts[parts.size() - 1])
            return findFoldControl(*current);
        if (current != nullptr && part.startsWith("jack:") && part == parts[parts.size() - 1])
            return findJack(*current, part);
        juce::Component* next = nullptr;
        if (part == "window" && current == nullptr)
            next = findMainWindow();
        else
            next = findOne(part, current);
        if (next == nullptr) {
            out.error = "no component \"" + part + "\"" +
                        (current != nullptr ? " inside \"" + current->getComponentID() + "\"" : juce::String());
            return out;
        }
        current = next;
    }
    out.component = current;
    return out;
}

juce::String typeNameOf(const juce::Component& component) {
    const char* raw = typeid(component).name();
#if !JUCE_WINDOWS
    int status = 0;
    char* demangled = abi::__cxa_demangle(raw, nullptr, nullptr, &status);
    const juce::String name = (status == 0 && demangled != nullptr) ? juce::String(demangled) : juce::String(raw);
    std::free(demangled);
    return name;
#else
    return juce::String(raw).replace("class ", "").replace("struct ", "");
#endif
}

juce::var describeComponent(const juce::Component& c) {
    auto* o = new juce::DynamicObject();
    o->setProperty("id", c.getComponentID());
    o->setProperty("name", c.getName());
    o->setProperty("title", c.getTitle());
    o->setProperty("type", typeNameOf(c));
    o->setProperty("bounds", rectToVar(boundsInWindow(c)));
    o->setProperty("visible", c.isVisible());
    o->setProperty("showing", c.isShowing());
    return juce::var(o);
}

juce::var describeTree(const juce::Component& root, int depth, bool all) {
    juce::var out = describeComponent(root);
    juce::Array<juce::var> children;
    if (depth > 0)
        for (auto* child : root.getChildren())
            if (all || child->isShowing())
                children.add(describeTree(*child, depth - 1, all));
    out.getDynamicObject()->setProperty("children", children);
    return out;
}

namespace {
const juce::Identifier kStateProviderKey("testModeStateProvider");

struct StateProviderHolder final : juce::ReferenceCountedObject {
    explicit StateProviderHolder(std::function<void(juce::DynamicObject&)> f)
        : fill(std::move(f)) {}
    std::function<void(juce::DynamicObject&)> fill;
};
} // namespace

void setStateProvider(juce::Component& component, std::function<void(juce::DynamicObject&)> fill) {
    component.getProperties().set(kStateProviderKey, juce::var(new StateProviderHolder(std::move(fill))));
}

void addProvidedState(const juce::Component& component, juce::DynamicObject& into) {
    if (const auto* holder =
            dynamic_cast<StateProviderHolder*>(component.getProperties()[kStateProviderKey].getObject()))
        holder->fill(into);
}

juce::var describeState(const juce::Component& c) {
    juce::var out = describeComponent(c);
    auto* o = out.getDynamicObject();
    o->setProperty("enabled", c.isEnabled());
    o->setProperty("hasFocus", c.hasKeyboardFocus(false));
    if (const auto* button = dynamic_cast<const juce::Button*>(&c)) {
        o->setProperty("text", button->getButtonText());
        o->setProperty("toggleState", button->getToggleState());
    }
    if (const auto* label = dynamic_cast<const juce::Label*>(&c))
        o->setProperty("text", label->getText());
    if (const auto* slider = dynamic_cast<const juce::Slider*>(&c)) {
        o->setProperty("value", slider->getValue());
        o->setProperty("text", const_cast<juce::Slider*>(slider)->getTextFromValue(
                                   slider->getValue())); // the readout, unit included
        o->setProperty("min", slider->getMinimum());
        o->setProperty("max", slider->getMaximum());
        if (slider->getProperties().contains(synth::theme::kBipolarMarkProperty))
            o->setProperty("bipolarMark", synth::theme::bipolarMarkOf(*slider));
    }
    if (const auto* combo = dynamic_cast<const juce::ComboBox*>(&c)) {
        o->setProperty("text", combo->getText());
        o->setProperty("selectedId", combo->getSelectedId());
    }
    if (const auto* editor = dynamic_cast<const juce::TextEditor*>(&c)) {
        o->setProperty("text", editor->getText());
        o->setProperty("selectedText", editor->getHighlightedText());
    }
    // What a hover would show; a button's tooltip names its shortcut, which a scenario can check.
    // getTooltip() is not const in JUCE although it only reads.
    if (auto* client = dynamic_cast<juce::TooltipClient*>(const_cast<juce::Component*>(&c)))
        o->setProperty("tooltip", client->getTooltip());
    if (const auto* source = dynamic_cast<const StateSource*>(&c))
        source->addTestModeState(*o);
    addProvidedState(c, *o);
    return out;
}

} // namespace synth::testmode
