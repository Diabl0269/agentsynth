// ModuleComponentAccessibility.cpp
//
// What a screen reader hears on a card (docs/development/accessibility.md). The card is a group
// named after its title. Every knob, combo and toggle is named after its parameter and carries a
// tooltip naming it; a knob's spoken value is the parameter's own text (SliderParameterAttachment
// installs it as the slider's text function, which JUCE's slider handler reads), so VoiceOver says
// "Cutoff, 1.2 kHz". The painted jacks get invisible stand-ins named "Audio L input" and so on:
// they take no clicks, but each is a Tab stop and Return opens its jack's connections panel.

#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/ModuleBase.h"
#include "ShapedOutputRing.h"
#include "UI/Graph/CardBody/PolarityMarks.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/TooltipHelpHandler.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <tuple>

using namespace detail;

namespace {

class CardAccessibilityHandler final : public synth::ui::TooltipHelpHandler {
public:
    explicit CardAccessibilityHandler(ModuleComponent& card)
        : TooltipHelpHandler(card, juce::AccessibilityRole::group)
        , card_(card) {}

    // The title the header shows (a rename included), never an upper-cased paint string.
    juce::String getTitle() const override { return card_.cardTitle(); }

private:
    ModuleComponent& card_;
};

// A jack's accessible stand-in: a named element over the painted dot that takes no click (a press on the jack still
// starts a cable) but is a Tab stop: Return or Enter opens the jack's connections panel, as a click does. The card
// paints the focus ring round the jack it holds (ModuleComponentShapedRing.cpp).
class PortAccessible final : public juce::Component {
public:
    explicit PortAccessible(const juce::String& name, std::function<void(juce::Component&)> activate,
                            std::function<void()> focusChanged)
        : activate_(std::move(activate))
        , focusChanged_(std::move(focusChanged)) {
        setTitle(name);
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::returnKey)
            return false;
        if (activate_)
            activate_(*this);
        return true;
    }
    void focusGained(FocusChangeType) override { focusChanged_(); }
    void focusLost(FocusChangeType) override { focusChanged_(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }

private:
    std::function<void(juce::Component&)> activate_;
    std::function<void()> focusChanged_;
};

// The accessibility tree lists a container's children through its focus traverser, whose stock walk skips a
// disabled component. A control a rule greys out must stay in the tree (named, reporting disabled), so this
// walk is the stock one without the enabled filter: visible children, in explicit order, then
// always-on-top, then top-to-bottom and left-to-right. The card header counts as one line.
class CardTreeTraverser final : public juce::FocusTraverser {
public:
    juce::Component* getDefaultComponent(juce::Component* parent) override {
        const auto all = getAllComponents(parent);
        return all.empty() ? nullptr : all.front();
    }

    std::vector<juce::Component*> getAllComponents(juce::Component* parent) override {
        std::vector<juce::Component*> out;
        collect(parent, out);
        return out;
    }

private:
    static int order(const juce::Component* c) {
        const int explicitOrder = c->getExplicitFocusOrder();
        return explicitOrder > 0 ? explicitOrder : std::numeric_limits<int>::max();
    }

    static void collect(const juce::Component* parent, std::vector<juce::Component*>& out) {
        if (parent == nullptr)
            return;
        std::vector<juce::Component*> kids;
        for (auto* child : parent->getChildren())
            if (child->isVisible())
                kids.push_back(child);
        const bool onCard = dynamic_cast<const ModuleComponent*>(parent) != nullptr;
        const auto line = [onCard](const juce::Component* c) {
            return onCard && c->getBottom() <= ModuleComponent::kHeaderHeight ? 0 : c->getY();
        };
        std::stable_sort(kids.begin(), kids.end(), [&line](const juce::Component* a, const juce::Component* b) {
            return std::make_tuple(order(a), a->isAlwaysOnTop() ? 0 : 1, line(a), a->getX()) <
                   std::make_tuple(order(b), b->isAlwaysOnTop() ? 0 : 1, line(b), b->getX());
        });
        for (auto* kid : kids) {
            out.push_back(kid);
            if (!kid->isFocusContainer())
                collect(kid, out);
        }
    }
};

bool isNamedControl(const juce::Component& c) {
    return dynamic_cast<const juce::Slider*>(&c) != nullptr || dynamic_cast<const juce::ComboBox*>(&c) != nullptr ||
           dynamic_cast<const juce::Button*>(&c) != nullptr || c.getWantsKeyboardFocus();
}

// Every control on the card, shown or not (a wavetable tab or a collapsed section may hide some
// now and show them later). Text editors are left alone: their name is their content.
void collectControls(juce::Component& parent, std::vector<juce::Component*>& out) {
    for (auto* child : parent.getChildren()) {
        if (dynamic_cast<juce::TextEditor*>(child) != nullptr)
            continue;
        if (isNamedControl(*child))
            out.push_back(child);
        else
            collectControls(*child, out);
    }
}

juce::String fallbackName(const juce::Component& c) {
    if (auto* b = dynamic_cast<const juce::Button*>(&c); b != nullptr && b->getButtonText().isNotEmpty())
        return b->getButtonText();
    if (c.getName().isNotEmpty())
        return c.getName();
    return c.getComponentID();
}

} // namespace

std::unique_ptr<juce::ComponentTraverser> ModuleComponent::createFocusTraverser() {
    return std::make_unique<CardTreeTraverser>();
}

void ModuleComponent::makeAccessibilityContainer() {
    // Only the tree's container flag: Tab and the arrow keys walk the keyboard container, which this leaves alone.
    setFocusContainerType(FocusContainerType::focusContainer);
}

std::unique_ptr<juce::AccessibilityHandler> ModuleComponent::createAccessibilityHandler() {
    return std::make_unique<CardAccessibilityHandler>(*this);
}

// Runs once the card has built every control. Names come from the parameter where the control is
// bound to one, else from the control's own text or name. A tooltip is only added where the
// control has none, and the MIDI Learn registry is told, since it composes a mapped control's
// tooltip from the one the control had when it registered. A control whose name is already drawn
// beside it (a knob or stepper caption, or a button that shows those words) keeps that tooltip for the screen reader
// and the coverage rules but is marked `nameDrawnBeside`, so the hover tip leaves the name out (AppTooltipWindow).
void ModuleComponent::applyControlAccessibility() {
    std::map<juce::Component*, juce::String> preferred;
    for (int i = 0; i < sliders.size(); ++i)
        if (i < sliderParams.size() && sliderParams[i] != nullptr)
            preferred[sliders[i]] = sliderParams[i]->getName(100);
    for (int i = 0; i < comboBoxes.size(); ++i) {
        if (i < comboParams.size() && comboParams[i] != nullptr)
            preferred[comboBoxes[i]] = comboParams[i]->getName(100);
        else if (i < comboLabels.size() && comboLabels[i] != nullptr)
            preferred[comboBoxes[i]] = comboLabels[i]->getText();
    }

    if (keyboardComponent != nullptr) {
        preferred[keyboardComponent.get()] = "Keyboard";
        // The keyboard's own octave-scroll arrows: the first scrolls down, the second up.
        int arrow = 0;
        for (auto* child : keyboardComponent->getChildren()) {
            if (auto* b = dynamic_cast<juce::Button*>(child)) {
                const juce::String name = arrow++ == 0 ? "Scroll keyboard down" : "Scroll keyboard up";
                b->setTitle(name);
                b->setTooltip(name);
            }
        }
    }

    // A control whose name is painted beside it needs no hover tip saying the same.
    std::set<const juce::Component*> captioned;
    const auto addCaptioned = [this, &captioned](const auto& widgets, const auto& labels) {
        for (int i = 0; i < widgets.size() && i < labels.size(); ++i)
            if (labels[i] != nullptr && labels[i]->getText().isNotEmpty() &&
                getType(module) != ModuleType::Attenuverter)
                captioned.insert(widgets[i]);
    };
    addCaptioned(sliders, sliderLabels);
    addCaptioned(comboBoxes, comboLabels);

    std::vector<juce::Component*> controls;
    collectControls(*this, controls);
    for (auto* c : controls) {
        if (std::find(portAccessibles_.begin(), portAccessibles_.end(), c) != portAccessibles_.end())
            continue;
        const auto it = preferred.find(c);
        const auto name = it != preferred.end() && it->second.isNotEmpty() ? it->second : fallbackName(*c);
        if (name.isEmpty())
            continue;
        if (c->getTitle().isEmpty())
            c->setTitle(name);
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(c); tip != nullptr && tip->getTooltip().isEmpty()) {
            tip->setTooltip(name);
            midiLearnableRegistry_->setBaseTooltip(*c, name);
            if (captioned.count(c) > 0)
                c->getProperties().set(synth::ui::AppTooltipWindow::kNameDrawnBeside, name);
        }
        // A button whose tooltip is only the words it shows: the hover tip leaves them out too.
        auto* button = dynamic_cast<juce::Button*>(c);
        if (button != nullptr && synth::ui::buttonShowsText(*button) && button->getTooltip() == button->getButtonText())
            c->getProperties().set(synth::ui::AppTooltipWindow::kNameDrawnBeside, button->getButtonText());
    }
}

// Rebuilt only when the set of jacks changes; otherwise each stand-in just follows its jack. Macro
// port widgets are skipped: their tooltip already carries the port's name.
void ModuleComponent::syncPortAccessibility() {
    if (module == nullptr || isMacroPortType(getType(module)))
        return;

    struct Jack {
        juce::String name;
        juce::Point<int> centre;
        Port port;
    };
    std::vector<Jack> jacks;
    const auto spec = [](int index, bool isInput, bool isMidi) { return Port{{}, index, isInput, isMidi}; };
    auto* mb = dynamic_cast<ModuleBase*>(module);
    const bool ioNode = dynamic_cast<juce::AudioProcessorGraph::AudioGraphIOProcessor*>(module) != nullptr;
    auto ioLabel = [](int i) {
        return i == 0 ? juce::String("Left") : i == 1 ? juce::String("Right") : juce::String();
    };

    if (module->acceptsMidi())
        jacks.push_back(
            {"Midi input", getMidiPortCenter(false), spec(juce::AudioProcessorGraph::midiChannelIndex, true, true)});
    for (int i : drawnInputJackIndices()) {
        auto label = mb != nullptr ? mb->getInputPortLabel(i) : ioNode ? ioLabel(i) : juce::String();
        if (label.isEmpty())
            label = "In " + juce::String(i);
        if (mb != nullptr && detail::rightInputFollowsLeft(*mb, i))
            label = synth::ui::followsLeftLabel(label);
        jacks.push_back({label + " input", getPortCenter(i, true), spec(i, true, false)});
    }
    if (module->producesMidi())
        jacks.push_back(
            {"Midi output", getMidiPortCenter(true), spec(juce::AudioProcessorGraph::midiChannelIndex, false, true)});
    const int outs = mb != nullptr ? mb->getVisibleOutputPortCount() : module->getTotalNumOutputChannels();
    for (int i = 0; i < outs; ++i) {
        auto label = mb != nullptr ? mb->getOutputPortLabel(i) : ioNode ? ioLabel(i) : juce::String();
        if (label.isEmpty())
            label = "Out " + juce::String(i);
        jacks.push_back({label + " output" + synth::polarityRangeWords(*module, i), getPortCenter(i, false),
                         spec(i, false, false)});
    }

    bool same = (int)jacks.size() == portAccessibles_.size();
    for (int i = 0; same && i < portAccessibles_.size(); ++i)
        same = portAccessibles_[i]->getTitle() == jacks[(size_t)i].name;
    if (!same) {
        portAccessibles_.clear();
        for (const auto& jack : jacks) {
            // A jack opens its panel from the keyboard; the panel's Esc puts the keys back on the jack.
            auto activate = [this, port = jack.port](juce::Component& stand) {
                auto p = port;
                p.area = juce::Rectangle<int>(10, 10).withCentre(stand.getBounds().getCentre());
                owner.getPortPanel().openFromKeyboard(*this, p, stand);
            };
            auto focusChanged = [this] {
                if (getShapedRing().repaintLive) // the ring is the live layer: no re-raster of the card's picture
                    getShapedRing().repaintLive(getLocalBounds());
            };
            addAndMakeVisible(portAccessibles_.add(new PortAccessible(jack.name, activate, focusChanged)));
        }
    }
    for (int i = 0; i < portAccessibles_.size(); ++i)
        portAccessibles_[i]->setBounds(juce::Rectangle<int>(12, 12).withCentre(jacks[(size_t)i].centre));
}
