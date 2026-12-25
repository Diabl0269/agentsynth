#include "MainComponentTouchedControl.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PointerState.h"
#include "UI/MidiRemote/NodeParamMenu.h"
#include "UI/Timeline/TimelineRulerComponent.h"

using synth::ui::asksynthy::ControlRef;
using synth::ui::asksynthy::ownerRef;

namespace {
juce::Component* findStrip(juce::Component* in, juce::uint32 node) {
    if (in == nullptr)
        return nullptr;
    if (const auto ref = ownerRef(*in))
        return ref->owner == ControlRef::Owner::strip && ref->node == node ? in : nullptr;
    for (auto* child : in->getChildren())
        if (auto* found = findStrip(child, node))
            return found;
    return nullptr;
}
} // namespace

MainComponentTouchedControl::MainComponentTouchedControl(Sources sources)
    : from_(std::move(sources)) {
    juce::Desktop::getInstance().addGlobalMouseListener(this);
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

MainComponentTouchedControl::~MainComponentTouchedControl() {
    juce::Desktop::getInstance().removeGlobalMouseListener(this);
    juce::Desktop::getInstance().removeFocusChangeListener(this);
}

void MainComponentTouchedControl::forget() {
    control_.reset();
    marker_ = {};
    strip_ = nullptr;
}

void MainComponentTouchedControl::touch(const juce::Component* component) {
    auto found = synth::ui::asksynthy::controlAt(component);
    if (!found || found->canvas != &from_.canvas)
        return;
    forget();
    control_ = std::move(found);
}

void MainComponentTouchedControl::mouseDown(const juce::MouseEvent& e) {
    if (e.eventComponent == &from_.ruler) {
        if (const auto pressed = from_.ruler.markerAt(e.position); pressed.isValid()) {
            forget();
            marker_ = pressed;
        }
        return;
    }
    touch(e.eventComponent);
}

// Heard after the canvas handled the release, which is when a click on nothing clears the selection; a drag pans.
void MainComponentTouchedControl::mouseUp(const juce::MouseEvent& e) {
    if (e.eventComponent == &from_.canvas && !e.mods.isPopupMenu() && e.mouseWasClicked() &&
        from_.canvas.getSelectedNodes().empty())
        forget();
}

// A press reaches mouseDown() above with what was pressed; the focus it moves can land on a neighbour (a press on a
// card's body hands the keys to the card's first control), so only focus that moved by itself counts here.
void MainComponentTouchedControl::globalFocusChanged(juce::Component* focused) {
    if (focused != nullptr && !synth::ui::isAnyMouseButtonDown())
        touch(focused);
}

juce::String MainComponentTouchedControl::stripNameNow() {
    auto strip = strip_ != nullptr ? ownerRef(*strip_) : std::nullopt;
    if (!strip || strip->node != control_->node) {
        strip_ = findStrip(from_.mixer ? from_.mixer() : nullptr, control_->node);
        strip = strip_ != nullptr ? ownerRef(*strip_) : std::nullopt;
    }
    return strip ? strip->ownerName : control_->ownerName;
}

std::optional<synth::selectionctx::Part> MainComponentTouchedControl::part() {
    using namespace synth::selectionctx;
    if (marker_.isValid()) {
        const auto* marker = from_.doc.getMarker(marker_);
        if (marker == nullptr) {
            forget();
            return std::nullopt;
        }
        return markerPart(marker->text, barOf(marker->beat, from_.beatsPerBar()), juce::String(marker_.value));
    }
    if (!control_)
        return std::nullopt;
    const juce::AudioProcessorGraph::NodeID node(control_->node);
    if (from_.canvas.getAudioEngine().getGraph().getNodeForId(node) == nullptr) {
        forget();
        return std::nullopt;
    }
    control_->ownerName = control_->owner == ControlRef::Owner::card
                              ? synth::ui::midilearn::nodeOwnerName(from_.canvas, node)
                              : stripNameNow();
    // A Macros controller goes by the name the user gives it.
    if (const auto name = synth::ui::midilearn::paramNameNow(from_.canvas, node, control_->control); name.isNotEmpty())
        control_->name = name;
    return controlPart(control_->label(), control_->id());
}
