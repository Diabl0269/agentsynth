// ModuleComponentModDot.cpp -- a card's side of the mod dot (docs/modules/modulation.md#drag-to-knob-modulation):
// the press claim that routes the dot's mouse events to the canvas' ModDotController, and the transparent
// Tab-stop button each modulated knob or fader gets, centred on the dot (docs/layout/module-card.md#modulation-dot),
// the Drum Kit's pad knobs as cable targets (a cable on one binds to the picked pad through a ModSlotHost slot), and
// opening the dot's panel from the control itself: Return, "Modulate '<Name>'" and Shift+F10
// (docs/modules/modulation.md#the-mod-dot-menu).

#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ModSlotHost.h"
#include "Modules/ModuleBase.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardWidgets/CardButton.h"
#include "UI/Graph/CardWidgets/CardControlGestures.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPopover.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SampleRegionHandle.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include "UI/MidiRemote/NodeParamMenu.h"
#include "UI/ModuleViews/ModReadout/ModReadoutCard.h"
#include <algorithm>
#include <set>

// True when a click on `param`'s knob lands within a few px of the landing dot GraphEditorCables.cpp
// paints there -- never inside the ring's own annulus, which wantsModAmountGestureFor has already
// claimed first. `knob`'s LOCAL bounds are used (same as wantsModAmountGestureFor) -- `e.position`
// arrives in that same local frame, so the landing point must be computed from them too, NOT from
// getModTargetKnobAnchor (which is CARD-local). The mod dot (wantsModDotGestureFor) and the cable
// pickup share this hit zone; which one a press starts is decided by the order they are asked in.
bool ModuleComponent::pressIsOnLandingDot(juce::RangedAudioParameter* param, const juce::Slider& knob,
                                          const juce::MouseEvent& e) const {
    const int destChannel = destChannelForKnob(param, knob);
    if (destChannel < 0)
        return false;
    // The dot is only 7px across; a pixel-perfect target is unfriendly, more so on a zoomed-out canvas.
    const float scale = hitToleranceScale();
    const float kPickupHitPad = 4.0f * scale;
    const float dotReach = kKnobLandingDotDiameter * 0.5f * scale + kPickupHitPad;
    if (const auto* handle = dynamic_cast<const synth::ui::SampleRegionHandle*>(&knob)) {
        // A handle's line runs through the landing spot: with nothing cabled there is no dot, so the line drags.
        const auto connections = owner.getAudioEngine().getGraph().getConnections();
        return handle->landingPoint().getDistanceFrom(e.position) <= dotReach &&
               std::any_of(connections.begin(), connections.end(), [this, destChannel](const auto& c) {
                   return c.destination.nodeID == nodeId && c.destination.channelIndex == destChannel;
               });
    }
    if (const auto* fader = dynamic_cast<const synth::ui::CardFader*>(&knob))
        return fader->landingPoint(kKnobLandingDotDiameter).getDistanceFrom(e.position) <= dotReach;
    const auto bounds = knob.getLocalBounds().toFloat();
    const float ringRadius = detail::modRingRadiusFor(bounds);
    if (ringRadius <= 0.0f)
        return false;
    const auto centre = detail::modRingCentreFor(knob, bounds);
    const float landingRadius = ringRadius + knobLandingRadiusOffset();
    const auto anchor = detail::modRingPointForNorm(centre, landingRadius, 0.0f);

    // The pad stays comfortably clear of the ring annulus (see knobLandingRadiusOffset's push-out
    // math): the dot sits well beyond the ring, so it never reaches back into the ring's +-5px zone.
    return anchor.getDistanceFrom(e.position) <= dotReach;
}

// Wires the third card-control claim: a plain press on the landing dot of a knob that has at least one
// attenuverter routing is the mod-dot gesture. Cmd-press, and a dot with nothing to adjust, fall through
// to the cable pickup (wantsCablePickupGestureFor), exactly as before.
void ModuleComponent::wireModDotGesture(juce::Slider& knob, synth::ui::CardControlGestures& gestures,
                                        juce::RangedAudioParameter* param) {
    gestures.wantsModDotGesture = [this, param, &knob](const juce::MouseEvent& e) {
        const int destChannel = destChannelForKnob(param, knob);
        if (e.mods.isCommandDown() || firstAttenuverterForChannel(destChannel).uid == 0)
            return false;
        return destChannel >= 0 && getModTargetKnobAnchor(destChannel).has_value() &&
               pressIsOnLandingDot(param, knob, e);
    };
    gestures.onModDotGesture = [this, param, &knob](const juce::MouseEvent& e, int phase) {
        const int destChannel = destChannelForKnob(param, knob);
        owner.getModDot().routeGesture(nodeId, destChannel, knob, getModDotButton(destChannel), e, phase);
    };
    gestures.onModDotCancelled = [this] { owner.getModDot().cancel(); };
}

synth::ui::ModDotButton* ModuleComponent::getModDotButton(int destChannel) const {
    for (auto* button : modDotButtons_)
        if (button->getDestChannel() == destChannel && button->isVisible())
            return button;
    return snapshotsCard_ != nullptr ? snapshotsCard_->modDotButton(destChannel) : nullptr;
}

// A routing change re-syncs every card on the canvas, and most cards have no modulated knob: those only hide what
// they showed, without reading their targets (an EQ allocates a name per band parameter). The targets are read
// through the open JackLayoutPass when there is one, so each knob's anchor lookup does not read them again.
void ModuleComponent::syncModDotButtons() {
    if (modReadout_ != nullptr) // the same moments: the cables changed, or the card was laid out
        modReadout_->syncAvailability();
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return;
    if (!owner.getModDot().cardHasKnobSources(nodeId)) {
        for (auto* button : modDotButtons_)
            if (button->isVisible())
                button->setVisible(false);
        setEqChipBadges({});
        return;
    }
    std::set<int> live;
    std::vector<int> chipBadges; // an EQ band's channels whose cables land on its chip (its knobs are not shown)
    std::vector<ModulationTarget> fresh;
    for (const auto& target : modulationTargetsForPass(fresh)) {
        if (synth::ui::SnapshotsCard::isSnapTarget(target))
            continue; // the ring's dots are the snapshots panel's own, or the one on its button
        // The control the dot belongs to: the knob or fader.
        const int si = sliderIndexForModTarget(target);
        if (si < 0 && eqBand_ != nullptr && owner.getModDot().knobSourceCount(nodeId, target.channelIndex) > 0 &&
            getModTargetKnobAnchor(target.channelIndex).has_value())
            chipBadges.push_back(target.channelIndex);
        juce::Component* control = si >= 0 ? static_cast<juce::Component*>(sliders[si]) : nullptr;
        bool onPadKnob = false;
        if (control == nullptr) {
            control = padKnobForTarget(target).slider; // a pad cable's dot sits on the picked pad's knob only
            onPadKnob = control != nullptr;
        }
        const auto anchor = getModTargetKnobAnchor(target.channelIndex);
        if (control == nullptr || !anchor.has_value())
            continue;
        const int count = owner.getModDot().knobSourceCount(nodeId, target.channelIndex);
        if (count == 0)
            continue;
        live.insert(target.channelIndex);

        synth::ui::ModDotButton* button = nullptr;
        for (auto* b : modDotButtons_)
            if (b->getDestChannel() == target.channelIndex)
                button = b;
        if (button != nullptr && button->getKnob() != control) { // the card rebuilt its controls
            modDotButtons_.removeObject(button);
            button = nullptr;
        }
        if (button == nullptr) {
            const int channel = target.channelIndex;
            button = modDotButtons_.add(new synth::ui::ModDotButton(channel, *control));
            button->onStep = [this, channel](float delta) {
                if (auto* b = getModDotButton(channel); b != nullptr && b->getKnob() != nullptr)
                    owner.getModDot().step(nodeId, channel, *b->getKnob(), delta);
            };
            button->onActivate = [this, channel] {
                if (auto* b = getModDotButton(channel); b != nullptr && owner.getModDot().onModDotClicked)
                    owner.getModDot().onModDotClicked(nodeId, channel, *b);
            };
            addChildComponent(button);
        }

        // A pad knob's own title names the pad ("Level: Kick"), where the slot's target only has its number.
        const auto knobName =
            onPadKnob && control->getTitle().isNotEmpty() ? control->getTitle() : knobNameForModTarget(mb, target);
        const auto title = knobName + " modulation, " + juce::String(count) + (count == 1 ? " source" : " sources");
        if (button->getTitle() != title)
            button->setTitle(title);
        auto tip = "Modulation sources for " + knobName;
        if (owner.getDoubleClickPortDisconnectEnabled())
            tip += ". Double-click to remove";
        if (button->getTooltip() != tip)
            button->setTooltip(tip);
        const auto centre = anchor->roundToInt();
        button->setBounds(
            juce::Rectangle<int>(synth::ui::ModDotButton::kSize, synth::ui::ModDotButton::kSize).withCentre(centre));
        button->setDotOffset(*anchor - centre.toFloat());
        button->setVisible(true);
    }
    for (auto* button : modDotButtons_)
        if (live.count(button->getDestChannel()) == 0 && button->isVisible())
            button->setVisible(false);
    setEqChipBadges(chipBadges);
}

// A double-click on a visible CV jack that drives a knob: the knob's own dot menu logic instead of disconnecting
// everything on the jack. False when the jack drives no modulated knob, so the plain disconnect applies.
bool ModuleComponent::handleModJackDoubleClick(int visibleInputIndex) {
    auto* mb = dynamic_cast<ModuleBase*>(module);
    if (mb == nullptr)
        return false;
    for (const auto& target : mb->getModulationTargets()) {
        if (mb->mapInputChannel(target.channelIndex).visibleJackIndex != visibleInputIndex)
            continue;
        if (synth::ui::knobModSources(owner, nodeId, target.channelIndex).empty())
            return false;
        auto* button = getModDotButton(target.channelIndex);
        owner.getModDot().dotDoubleClicked(nodeId, target.channelIndex,
                                           button != nullptr ? static_cast<juce::Component&>(*button) : *this);
        return true;
    }
    return false;
}

// A card's pad knobs as cable targets. The Drum Kit card shows one set of Level, Tune, Decay and Start knobs that
// re-bind to whichever pad is picked; the knob rings and offers the drop only while it shows the pad the slot is
// bound to, so picking another pad leaves the cable moving the first.
namespace {
// A control counts only while it is on the card: every ancestor up to the card is visible.
bool shownOn(const juce::Component& card, const juce::Component& control) {
    const juce::Component* c = &control;
    for (; c != nullptr && c != &card; c = c->getParentComponent())
        if (!c->isVisible())
            return false;
    return c == &card;
}
} // namespace

// The knob the slot channel of `target` rings: the registry entry of its parameter, when a pad knob shows it now.
ModuleComponent::PadKnob ModuleComponent::padKnobForTarget(const ModulationTarget& target) const {
    if (snapshotsCard_ != nullptr)
        if (auto* knob = snapshotsCard_->knobForChannel(target.channelIndex))
            return {knob, snapshotsCard_->knobBoundsOnCard(*knob)};
    auto* host = dynamic_cast<const synth::ModSlotHost*>(module);
    if (host == nullptr || target.paramId.isEmpty() ||
        host->modChannelForParam(target.paramId) != target.channelIndex ||
        dynamic_cast<const synth::HostedPluginModule*>(module) != nullptr)
        return {};
    for (const auto& entry : midiLearnableRegistry_->entries()) {
        if (entry.hosted || entry.paramId != target.paramId)
            continue;
        auto* knob = dynamic_cast<juce::Slider*>(entry.component);
        if (knob == nullptr || !shownOn(*this, *knob))
            return {};
        return {knob, getLocalArea(knob, knob->getLocalBounds())};
    }
    return {};
}

// The pad knob under `localPoint`: its slot channel when its pad has one, else a stand-in naming the registry entry
// that the drop turns into a claim. A pad knob on a kit with every slot taken still answers, so the drop can say why it
// was refused.
std::optional<ModuleComponent::Port> ModuleComponent::padSlotPortForPoint(juce::Point<int> localPoint) const {
    auto* host = dynamic_cast<const synth::ModSlotHost*>(module);
    if (host == nullptr || dynamic_cast<const synth::HostedPluginModule*>(module) != nullptr)
        return std::nullopt;
    const auto& entries = midiLearnableRegistry_->entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (entry.hosted || !DrumKitModule::isPadParamId(entry.paramId) || entry.component == nullptr ||
            !shownOn(*this, *entry.component))
            continue;
        const auto area = getLocalArea(entry.component, entry.component->getLocalBounds());
        if (!area.contains(localPoint))
            continue;
        const int channel = host->modChannelForParam(entry.paramId);
        return Port{area, channel >= 0 ? channel : kUnboundPadKnobChannelBase - (int)i, /*isInput*/ true,
                    /*isMidi*/ false};
    }
    return std::nullopt;
}

// Found by asking the drop's own hit test at the middle of each control on show, so the list and a drop never disagree.
std::vector<ModuleComponent::Port> ModuleComponent::modTargetPorts() const {
    std::vector<Port> ports;
    const auto probe = [&](const juce::Component* control) {
        if (control == nullptr || !shownOn(*this, *control))
            return;
        const auto port = getModTargetPortForPoint(getLocalArea(control, control->getLocalBounds()).getCentre());
        if (port.has_value() &&
            std::none_of(ports.begin(), ports.end(), [&port](const Port& p) { return p.index == port->index; }))
            ports.push_back(*port);
    };
    for (auto* slider : sliders)
        probe(slider);
    if (thresholdControl != nullptr)
        probe(thresholdControl);
    for (const auto& entry : midiLearnableRegistry_->entries())
        probe(entry.component);
    return ports;
}

// ---- The modulation menu from the control itself ----

namespace {
// The key that steps into the selected card opens a focused knob's menu: Return goes one level in, either way.
constexpr const char* kStepInAction = "canvasEnterCard";
} // namespace

// The knob or fader `component` is (or, for a mod dot's Tab stop, belongs to), with the parameter
// it drives and the CV channel that modulates it (-1 when nothing does). A plugin or Drum Kit pad knob has a channel
// only once it holds a slot: while one can still be claimed it carries its parameter instead, and the panel claims on
// the first source.
ModuleComponent::ModControl ModuleComponent::modControlFor(juce::Component* component) {
    if (auto* dot = dynamic_cast<synth::ui::ModDotButton*>(component))
        component = dot->getKnob();
    if (const int snap = snapshotsCard_ != nullptr ? snapshotsCard_->channelOfControl(component) : -1; snap >= 0)
        return {snapshotsCard_->knobForChannel(snap), snapshotsCard_->paramForChannel(snap), snap, {}, {}};
    if (component == nullptr || !isParentOf(component))
        return {};
    auto* slider = dynamic_cast<juce::Slider*>(component);
    if (slider == nullptr)
        return {};
    const int index = sliders.indexOf(slider);
    auto* param = index >= 0 ? sliderParams[index] : nullptr;
    ModControl control{slider, param, destChannelForKnob(param, *slider), {}, {}};
    if (auto* slots = dynamic_cast<synth::ModSlotHost*>(module)) {
        for (const auto& entry : midiLearnableRegistry_->entries())
            if (entry.component == slider && entry.param != nullptr && slots->canModulateParam(entry.paramId)) {
                control.slotParamId = entry.paramId;
                control.slotParamName = entry.param->getName(100);
                break;
            }
    }
    return control;
}

void ModuleComponent::openModMenu(const ModControl& target) {
    if (!target.canOpen())
        return;
    auto* dot = getModDotButton(target.channel);
    auto& controller = owner.getModDot();
    // Beside the dot as a click on it opens it; a knob with no source yet has no dot, so beside the knob itself.
    controller.openPopover(nodeId, target.channel,
                           dot != nullptr ? static_cast<juce::Component&>(*dot) : *target.control,
                           {target.slotParamId, target.slotParamName});
    if (auto* panel = controller.getPopover())
        panel->setReturnFocus(*target.control); // Esc goes back to where the keyboard was
}

bool ModuleComponent::openModMenuFromKey(const juce::KeyPress& key, juce::Component& focused) {
    const auto* shortcuts = owner.getCardKeyboard().getShortcutManager();
    const bool matches = shortcuts != nullptr
                             ? ShortcutManager::keyPressMatches(shortcuts->getBinding(kStepInAction), key) &&
                                   shortcuts->getBinding(kStepInAction).isValid()
                             : key == juce::KeyPress(juce::KeyPress::returnKey);
    // A mod dot answers its own Return; a part of a control (a value box being typed in) is not the control.
    if (!matches || dynamic_cast<synth::ui::ModDotButton*>(&focused) != nullptr)
        return false;
    const auto target = modControlFor(&focused);
    if (!target.canOpen())
        return false;
    openModMenu(target);
    return true;
}

void ModuleComponent::appendModulateItem(juce::PopupMenu& menu, const ModControl& target, const juce::String& name) {
    if (!target.canOpen())
        return;
    juce::PopupMenu::Item item("Modulate '" + name + "'");
    item.itemID = detail::kModulateItemId;
    if (const auto* shortcuts = owner.getCardKeyboard().getShortcutManager())
        if (const auto key = shortcuts->getBinding(kStepInAction); key.isValid())
            item.shortcutKeyDescription = key.getTextDescriptionWithIcons();
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    juce::Component::SafePointer<juce::Component> control(target.control);
    item.action = [safeThis, control] {
        if (safeThis != nullptr && control != nullptr)
            safeThis->openModMenu(safeThis->modControlFor(control));
    };
    menu.addItem(std::move(item));
}

// The control a parameter's menu stands for: its knob or fader.
void ModuleComponent::appendModulateItem(juce::PopupMenu& menu, juce::RangedAudioParameter* param) {
    const int channel = destChannelForBoundParam(param);
    juce::Slider* control = sliders[sliderParams.indexOf(param)]; // null when no slider shows it
    if (control == nullptr && snapshotsCard_ != nullptr)
        control = snapshotsCard_->knobForChannel(channel);
    appendModulateItem(menu, ModControl{control, param, channel, {}, {}},
                       synth::ui::midilearn::paramMenuName(module, *param));
}

// Shift+F10 with a knob (or its dot) focused: that knob's right-click menu beside it, not the card's. A Macros card's
// XY pad and button are no sliders: they open the menu a right click on them opens, beside them too.
bool ModuleComponent::showFocusedControlMenu() {
    auto target = modControlFor(currentKeyboardFocus());
    auto* slider = dynamic_cast<juce::Slider*>(target.control);
    if (slider == nullptr) {
        auto* focused = currentKeyboardFocus();
        if (focused == nullptr || !isParentOf(focused))
            return false;
        if (showCurveMenuFor(*focused))
            return true;
        const auto area = focused->getScreenBounds();
        if (dynamic_cast<synth::ui::CardButton*>(focused) != nullptr) {
            const auto* entry = midiLearnableRegistry_->find(focused);
            auto* ranged = entry != nullptr ? dynamic_cast<juce::RangedAudioParameter*>(entry->param) : nullptr;
            if (ranged != nullptr)
                showAutomateMenuForSlider(ranged, area);
            return ranged != nullptr;
        }
        if (focused->getComponentID() != "XY pad")
            return false;
        menuAnchor_ = area;
        const bool shown = showMacroWidgetMenu(*focused);
        menuAnchor_.reset();
        return shown;
    }

    const auto area = slider->getScreenBounds();
    if (target.param != nullptr) {
        showAutomateMenuForSlider(target.param, area);
        return true;
    }
    const auto* entry = midiLearnableRegistry_->find(slider);
    if (entry == nullptr || entry->param == nullptr)
        return false;
    menuAnchor_ = area;
    if (sliders.contains(slider) && entry->hosted)
        showHostedKnobMenu(entry->paramId, entry->param->getName(100));
    else if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(entry->param))
        showMidiLearnOnlyMenu(ranged);
    menuAnchor_.reset();
    return true;
}
