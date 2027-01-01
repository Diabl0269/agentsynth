// MacroSnapshotsHostGestures.cpp -- what a hand does to the modulation of a macro's ring: on the panel's knobs, as on
// any card's knob (ModuleComponent::wireCardControlGestures), and on the dot over the Snapshots button.
#include "AppUndoManager.h"
#include "MacroSnapshotsHost.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "ShortcutManager/ShortcutManager.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "UI/Controls/FineDrag/FineDrag.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardWidgets/CardControlGestures.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPopover.h"
#include "UI/Graph/ModDot/ModDotTabPanel.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ModuleComponentInternal.h"
#include "UI/Graph/ParameterHand.h"
#include "UI/MidiRemote/NodeParamMenu.h"
#include <cmath>

namespace synth::ui {

/** A drag of a knob's modulation ring. */
int MacroSnapshotsHost::channelOf(const juce::RangedAudioParameter* param) const {
    for (int axis = 0; param != nullptr && axis < kSnapAxes; ++axis)
        if (param->paramID == kSnapParamIds[axis])
            return current_.snapshots->channelFor(axis);
    return -1;
}

SnapshotsHost::NodeID MacroSnapshotsHost::firstAttenuverterOn(int channel) const {
    if (nodeId() != NodeID())
        for (const auto& info : editor_.getCachedModDisplayInfo())
            if (info.destNodeID == nodeId() && info.destChannelIndex == channel && info.attenuverterNodeID != NodeID())
                return info.attenuverterNodeID;
    return {};
}

void MacroSnapshotsHost::amountGesture(int channel, const juce::MouseEvent& e, int phase) {
    auto& graph = SnapshotPanels::graphOf(editor_);
    if (phase == 0) {
        amount_ = std::make_unique<AmountDrag>();
        amount_->attenuverter = firstAttenuverterOn(channel);
        amount_->lastY = e.getPosition().y;
        if (undo() != nullptr)
            amount_->undo = undo()->beginGesture(graph);
        amount_->hand = holdParameter(graph, amount_->attenuverter, "amount");
        return;
    }
    if (amount_ == nullptr)
        return;
    if (phase == 1) {
        const int y = e.getPosition().y;
        editor_.adjustModAmount(amount_->attenuverter, (float)(y - std::exchange(amount_->lastY, y)) *
                                                           -ModDotController::kAmountPerPixel *
                                                           (float)FineDrag::rateFor(e.mods));
        return;
    }
    amount_->hand.reset(); // before the undo step closes: a recorded take lands on top of it
    if (undo() != nullptr)
        undo()->endGesture(graph, amount_->undo);
    amount_.reset();
}

// A cable is not picked up from here with Cmd: a drag of one starts at a module's own card.
void MacroSnapshotsHost::wireKnob(juce::Slider& knob, CardControlGestures& gestures,
                                  juce::RangedAudioParameter* param) {
    const int channel = channelOf(param);
    gestures.refusesEdit = [this] { return refusesEdit(); };
    gestures.wantsModAmountGesture = [this, channel, &knob](const juce::MouseEvent& e) {
        if (firstAttenuverterOn(channel) == NodeID())
            return false;
        const auto bounds = knob.getLocalBounds().toFloat();
        const float radius = ::detail::modRingRadiusFor(bounds);
        return e.mods.isAltDown() ||
               (radius > 0.0f &&
                std::abs(::detail::modRingCentreFor(knob, bounds).getDistanceFrom(e.position) - radius) <= 5.0f);
    };
    gestures.onModAmountGesture = [this, channel](const juce::MouseEvent& e, int phase) {
        amountGesture(channel, e, phase);
    };
    gestures.onHoverChanged = [this, channel](bool entered) {
        editor_.setHoveredModTarget(entered && firstAttenuverterOn(channel) != NodeID()
                                        ? std::optional(GraphEditor::HoveredModTarget{nodeId(), channel})
                                        : std::nullopt);
    };
    gestures.wantsModDotGesture = [this, channel, &knob](const juce::MouseEvent& e) {
        if (e.mods.isCommandDown() || firstAttenuverterOn(channel) == NodeID())
            return false;
        const auto bounds = knob.getLocalBounds().toFloat();
        const auto dot = ::detail::modRingPointForNorm(
            ::detail::modRingCentreFor(knob, bounds),
            ::detail::modRingRadiusFor(bounds) + ::detail::knobLandingRadiusOffsetFor(knob), 0.0f);
        const float scale =
            juce::jlimit(1.0f, 2.0f,
                         1.0f / juce::jmax(0.01f, (card().getParentComponent() != nullptr
                                                       ? card().getParentComponent()->getTransform().getScaleFactor()
                                                       : 1.0f)));
        return dot.getDistanceFrom(e.position) <= (ModuleComponent::kKnobLandingDotDiameter * 0.5f + 4.0f) * scale;
    };
    gestures.onModDotGesture = [this, channel, &knob](const juce::MouseEvent& e, int phase) {
        editor_.getModDot().routeGesture(nodeId(), channel, knob, snapshots_->modDotButton(channel), e, phase);
    };
    gestures.onModDotCancelled = [this] { editor_.getModDot().cancel(); };
}

// ---- menus ----

void MacroSnapshotsHost::openModMenuAt(int channel) {
    auto* knob = snapshots_->knobForChannel(channel);
    if (knob == nullptr)
        return;
    auto* dot = snapshots_->modDotButton(channel);
    auto& controller = editor_.getModDot();
    controller.openPopover(nodeId(), channel, dot != nullptr ? static_cast<juce::Component&>(*dot) : *knob);
    if (auto* panel = controller.getPopover())
        panel->setReturnFocus(*knob);
}

void MacroSnapshotsHost::showParamMenu(juce::RangedAudioParameter* param,
                                       std::optional<juce::Rectangle<int>> screenArea) {
    if (nodeId() == NodeID())
        return;
    const auto name = midilearn::paramMenuName(current_.module, *param);
    const auto stillThere = [alive = midilearn::whileAlive(card()), &editor = editor_, id = nodeId()] {
        return alive() && SnapshotPanels::graphOf(editor).getNodeForId(id) != nullptr;
    };
    juce::PopupMenu menu;
    if (const int channel = channelOf(param); snapshots_->knobForChannel(channel) != nullptr) {
        juce::PopupMenu::Item item("Modulate '" + name + "'");
        item.itemID = ::detail::kModulateItemId;
        if (const auto* shortcuts = editor_.getCardKeyboard().getShortcutManager())
            if (const auto key = shortcuts->getBinding("canvasEnterCard"); key.isValid())
                item.shortcutKeyDescription = key.getTextDescriptionWithIcons();
        item.action = [this, stillThere, channel] {
            if (stillThere())
                openModMenuAt(channel);
        };
        menu.addItem(std::move(item));
    }
    midilearn::appendAutomateItem(menu, editor_, nodeId(), param->paramID, name, stillThere);
    midilearn::appendNodeMidiLearnItems(menu, editor_, nodeId(), param->paramID, name, stillThere);
    showMenu(menu, screenArea);
}

bool MacroSnapshotsHost::openModMenu(const juce::KeyPress& key, juce::Component& focused) {
    const auto* shortcuts = editor_.getCardKeyboard().getShortcutManager();
    const auto binding =
        shortcuts != nullptr ? shortcuts->getBinding("canvasEnterCard") : juce::KeyPress(juce::KeyPress::returnKey);
    if (!binding.isValid() || !ShortcutManager::keyPressMatches(binding, key) ||
        dynamic_cast<ModDotButton*>(&focused) != nullptr) // a dot answers its own Return
        return false;
    const int channel = snapshots_->channelOfControl(&focused);
    if (channel < 0)
        return false;
    openModMenuAt(channel);
    return true;
}

// ---- the dot on the button ----

bool MacroSnapshotsHost::pressDot(const juce::MouseEvent& e) {
    dotPress_.reset();
    auto& button = snapshots_->button();
    const auto at = button.getPosition().toFloat() + button.dotCentre();
    if (dot_ == nullptr || at.getDistanceFrom(e.position) > SnapshotsButton::kDotReach)
        return false;
    const int channel = snapshots_->newestSnapChannel();
    if (channel < 0)
        return false;
    dotPress_ = channel;
    editor_.getModDot().routeGesture(nodeId(), channel, button, dot_.get(), e, 0);
    return true;
}

bool MacroSnapshotsHost::dragDot(const juce::MouseEvent& e) {
    if (dotPress_.has_value())
        editor_.getModDot().dragged(e);
    return dotPress_.has_value();
}

bool MacroSnapshotsHost::releaseDot(const juce::MouseEvent& e) {
    if (!std::exchange(dotPress_, std::nullopt).has_value())
        return false;
    auto& controller = editor_.getModDot();
    const bool click = !controller.hasCrossedThreshold() && e.getNumberOfClicks() < 2;
    if (click)
        controller.cancel(); // its own click lists one input's sources; the button's dot stands for all of them
    controller.released(e);
    if (click && dot_ != nullptr)
        controller.toggleTabPanel(nodeId(), SnapshotsCard::kMacroParkedSlot, *dot_);
    return true;
}

void MacroSnapshotsHost::syncParkedDots() {
    int modulations = 0;
    for (const int channel : snapshots_->parkedChannels())
        modulations += editor_.getModDot().knobSourceCount(nodeId(), channel);
    if (modulations == 0) {
        dot_.reset();
        return;
    }
    auto& button = snapshots_->button();
    if (dot_ == nullptr) {
        dot_ = std::make_unique<ModDotButton>(SnapshotsCard::kMacroParkedSlot, button);
        dot_->onActivate = [this] {
            editor_.getModDot().toggleTabPanel(nodeId(), SnapshotsCard::kMacroParkedSlot, *dot_);
        };
        dot_->onStep = [this](float delta) {
            if (const int channel = snapshots_->newestSnapChannel(); channel >= 0)
                editor_.getModDot().step(nodeId(), channel, *dot_, delta);
        };
        card().addAndMakeVisible(*dot_);
    }
    const auto count = juce::String(modulations) + (modulations == 1 ? " modulation" : " modulations");
    if (const auto name = button.getTitle() + ", " + count; dot_->getTitle() != name) {
        dot_->setTitle(name);
        dot_->setTooltip(count + " under " + button.getTitle() + ". Click to see them, drag to set the depth.");
    }
    const auto at = button.getPosition().toFloat() + button.dotCentre();
    const auto centre = at.roundToInt();
    dot_->setBounds(juce::Rectangle<int>(ModDotButton::kSize, ModDotButton::kSize).withCentre(centre));
    dot_->setDotOffset(at - centre.toFloat());
}

} // namespace synth::ui
