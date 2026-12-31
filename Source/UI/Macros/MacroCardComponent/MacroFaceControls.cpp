// MacroFaceControls.cpp -- MacroCardComponent's side of the face's controls: the tick that keeps the marks and the Poly
// switch current, the armed outline, the menu, and the keys inside the face.
#include "MacroCardComponent.h"
#include "MacroFaceBodyHost.h"
#include "MacroFacePoly.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Graph/Snapshots/MacroSnapshotsHost.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/FocusStepWithin.h"
#include <algorithm>

void MacroCardComponent::tickFace() {
    if (!isVisible())
        return;
    const bool halfTick = (faceTicks_++ % 2) == 0; // the module card's own 15 Hz, at half the editor's tick
    if (halfTick)
        snapshots_->poll();
    snapshotsHost_->syncParkedDots();
    snapshots_->tickRings();
    if (faceHost_ == nullptr)
        return;
    syncPolyPill();
    faceHost_->tickRings();
    if (halfTick)
        faceHost_->refreshMarks();
    if (armedParamId_.isNotEmpty())
        faceHost_->repaintArmed(armedNode_, armedParamId_);
}

bool MacroCardComponent::tickFaceRings() {
    if (!isVisible())
        return false;
    const bool panel = snapshots_->tickRings();
    return (faceHost_ != nullptr && faceHost_->tickRings()) || panel;
}

void MacroCardComponent::setFaceMidiLearnArmed(juce::AudioProcessorGraph::NodeID node, const juce::String& paramId) {
    if (armedNode_ == node && armedParamId_ == paramId)
        return;
    if (faceHost_ != nullptr)
        faceHost_->repaintArmed(armedNode_, armedParamId_);
    armedNode_ = node;
    armedParamId_ = paramId;
    armedSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    if (faceHost_ != nullptr)
        faceHost_->repaintArmed(armedNode_, armedParamId_);
}

// The pill is the card's, not the body's: a rebuilt face keeps the same button.
void MacroCardComponent::syncPolyPill() {
    const auto state = synth::macroPolyState(owner, macroId);
    if (state.total() == 0) {
        polyPill_.reset();
        return;
    }
    if (polyPill_ == nullptr) {
        auto pill = std::make_unique<synth::MacroFacePolyPill>();
        pill->onClick = [this] { facePolyClicked(); };
        addAndMakeVisible(*pill);
        polyPill_ = std::move(pill);
    }
    static_cast<synth::MacroFacePolyPill&>(*polyPill_).show(state);
}

// Off or mixed: every module inside goes poly. All poly: every one goes mono. One undo step.
void MacroCardComponent::facePolyClicked() {
    if (faceRefusesEdit())
        return;
    const auto state = synth::macroPolyState(owner, macroId);
    owner.getPolyChain().setNodesPoly(state.nodes, state.poly < state.total());
    syncPolyPill();
}

void MacroCardComponent::showFaceMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenAnchor) {
    menuAnchor_ = screenAnchor;
    showContextMenuHook_(menu);
    menuAnchor_.reset();
}

juce::Component* MacroCardComponent::faceKeyboardFocus() const {
    auto* focused =
        focusForTest_ != nullptr ? focusForTest_.getComponent() : juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && focused != this && isParentOf(focused) ? focused : nullptr;
}

bool MacroCardComponent::showContextMenuForKeyboardFocus() {
    if (auto* focused = faceKeyboardFocus(); focused != nullptr && faceHost_ != nullptr)
        if (faceHost_->showControlMenu(focused, focused->getScreenBounds()))
            return true;
    return owner.showContextMenuForKeyboardFocus(); // the menu key with no face control focused is the canvas'
}

std::vector<juce::Component*> MacroCardComponent::getFaceKeyboardControls() const {
    std::vector<juce::Component*> stops;
    if (faceHost_ != nullptr)
        for (const auto& control : faceHost_->controls())
            if (control.widget != nullptr && control.widget->isShowing() && control.widget->isEnabled())
                stops.push_back(control.widget);
    if (polyPill_ != nullptr && polyPill_->isShowing())
        stops.push_back(polyPill_.get());
    std::stable_sort(stops.begin(), stops.end(), [](const juce::Component* a, const juce::Component* b) {
        return std::make_pair(a->getY(), a->getX()) < std::make_pair(b->getY(), b->getX());
    });
    // Last, so Return still lands on the first control; a chip's dot comes right after it.
    for (juce::Component* button : std::initializer_list<juce::Component*>{
             &snapshots_->button(), snapshotsHost_->parkedDot(), editButton_.get(), foldButton_.get()})
        if (button != nullptr && button->isShowing() && button->isEnabled())
            stops.push_back(button);
    return stops;
}

bool MacroCardComponent::enterFaceFromKeyboard() {
    const auto stops = getFaceKeyboardControls();
    if (stops.empty())
        return false;
    stops.front()->grabKeyboardFocus();
    return true;
}

// Keys arriving from a face control, as a module card handles its own: Esc and Tab past either end go back to the
// canvas, Tab and Option+arrows walk the controls.
bool MacroCardComponent::keyPressed(const juce::KeyPress& key) {
    auto* focused = faceKeyboardFocus();
    if (focused == nullptr)
        return false;
    if (snapshots_->handleKey(key))
        return true;
    if (key == juce::KeyPress::escapeKey) {
        owner.grabKeyboardFocus();
        return true;
    }
    const int step = synth::ui::optionStepDirection(key, focused);
    const auto mods = key.getModifiers();
    const bool tab = key.getKeyCode() == juce::KeyPress::tabKey;
    if (step == 0 && (!tab || mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()))
        return false;
    const auto stops = getFaceKeyboardControls();
    int index = -1;
    for (int i = 0; i < (int)stops.size(); ++i)
        if (stops[(size_t)i] == focused || stops[(size_t)i]->isParentOf(focused))
            index = i;
    const int count = (int)stops.size();
    if (index < 0)
        return false;
    if (step != 0) {
        stops[(size_t)juce::jlimit(0, count - 1, index + step)]->grabKeyboardFocus();
        return true;
    }
    const int next = index + (mods.isShiftDown() ? -1 : 1);
    if (next < 0 || next >= count)
        owner.grabKeyboardFocus();
    else
        stops[(size_t)next]->grabKeyboardFocus();
    return true;
}
