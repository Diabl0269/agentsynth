// Right-click MIDI Learn on a module-card control (docs/control/midi-remote-ui.md#right-click-midi-learn--coverage /
// docs/control/midi-remote-ui.md#the-learn-interaction). Three concerns live here:
//
//   REGISTRY   synth::ui::MidiLearnableRegistry (UI/MidiRemote/MidiLearnableRegistry.h) -- every control
//   createControls()/the header-button block registered via
//              registerMidiLearnable(), and the ONE identity lookup mouseDown() uses for a
//              right-click on anything other than a generic slider (which is already matched
//              against `sliders` for the "Automate" item; see showAutomateMenuForSlider in
//              ModuleComponentInteraction.cpp).
//   MENU       appendMidiLearnMenuItems() builds the doc-exact block by calling the surface-
//              agnostic synth::ui::midilearn::appendMidiLearnMenuItems()
//              (Source/UI/MidiRemote/MidiLearnMenu.h) with this card's own callbacks;
//              showAutomateMenuForSlider (sliders) and showMidiLearnOnlyMenu (everything else)
//              both call it, then both route through showContextMenuHook_ so a test can capture
//              the result headlessly.
//   BADGES     refreshMidiLearnBadges(), called once per module from the existing gated 15 Hz
//              timerCallback (never a new timer -- Source/UI/CLAUDE.md's envelope-playhead
//              precedent), and paintMidiLearnOverlays(), called from paint() -- both now painted
//              via the shared synth::ui::midilearn paint helpers.
//
// The armed-control "breathing outline" also lives in paintMidiLearnOverlays(): repainted only by
// the SAME gated 15 Hz tick while armed (setMidiLearnArmedParam), confined to
// repaint(controlBounds) -- never a new AnimationDriver or a third exception to the two-exception
// time-bounded-animation rule (docs/layout/animation.md#the-time-bounded-animation-rule). It is
// bounded overall by RemoteEngine's own 10 s learn timeout, which is what clears the armed param
// via setMidiLearnArmedParam({}) on cancel/bind/timeout.

#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/ModSlotHost.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/CardBody/CardLayoutQuickEdit.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include "UI/MidiRemote/NodeParamMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

using namespace detail;

// ============================================================================
// Registration
// ============================================================================

void ModuleComponent::registerMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param) {
    midiLearnableRegistry_->add(control, param);
}

// The card hears the control's right-click from its first bind on, like a createControls() knob.
void ModuleComponent::rebindMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param) {
    if (midiLearnableRegistry_->rebind(control, param))
        control.addMouseListener(this, false);
    refreshMidiLearnBadges();
    // A pad knob that now shows another pad takes its ring and mod dot along (padKnobForTarget answers per pad).
    if (dynamic_cast<synth::ModSlotHost*>(module) != nullptr) {
        syncModDotButtons();
        repaint();
    }
}

void ModuleComponent::registerHostedMidiLearnable(juce::Component& control, juce::AudioProcessorParameter& param,
                                                  const juce::String& paramId) {
    midiLearnableRegistry_->addHosted(control, param, paramId);
}

void ModuleComponent::clearHostedMidiLearnable() { midiLearnableRegistry_->clearHosted(); }

// Test/inspection: every registered control's parameter id and hosted flag, in registration order.
std::vector<ModuleComponent::MidiLearnableEntryForTest> ModuleComponent::midiLearnableEntriesForTest() const {
    std::vector<MidiLearnableEntryForTest> out;
    for (const auto& e : midiLearnableRegistry_->entries())
        out.push_back({e.paramId, e.hosted});
    return out;
}

// The pick-target overlay's view of this card: every registered control with its parameter,
// so the overlay never needs to know what a card is. Hosted controls are included the same as
// built-in ones -- e.paramId is the identity to key on either way.
void ModuleComponent::collectPickCandidates(std::vector<synth::ui::PickCandidate>& out) const {
    for (const auto& e : midiLearnableRegistry_->entries())
        if (e.param != nullptr)
            out.push_back({e.component, synth::midi::PickTarget::parameter(nodeId, e.paramId)});
}

// ============================================================================
// Menu
// ============================================================================

// A card-body control (a toggle, combo, switch or stepper) also gets the layout items.
void ModuleComponent::showMidiLearnOnlyMenu(juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return;
    juce::PopupMenu menu;
    for (const auto& entry : midiLearnableRegistry_->entries()) // a Drum Kit pad knob with a modulation slot
        if (entry.param == param)
            appendModulateItem(menu, modControlFor(entry.component), entry.component->getTitle());
    appendMidiLearnMenuItems(menu, param->paramID, synth::ui::midilearn::paramMenuName(module, *param));
    synth::appendCardLayoutMenuItems(menu, owner, undoManager, nodeId, cardBody_.get(), param->paramID);
    if (menu.getNumItems() == 0)
        return;
    showContextMenuHook_(menu);
}

// Hosted-plugin toggle/choice controls -- same menu, keyed on a plain paramId + display
// name rather than a RangedAudioParameter (a hosted parameter isn't one).
void ModuleComponent::showMidiLearnOnlyMenu(const juce::String& paramId, const juce::String& displayName) {
    juce::PopupMenu menu;
    appendMidiLearnMenuItems(menu, paramId, displayName);
    if (menu.getNumItems() == 0)
        return; // no host wired (headless build, or GraphEditor's callbacks never set) -- nothing to show
    showContextMenuHook_(menu);
}

// Right-click on a hosted-plugin KNOB -- "Automate '<Param>'" (mirrors
// showAutomateMenuForSlider's own item for a built-in knob) plus the shared MIDI Learn block.
void ModuleComponent::showHostedKnobMenu(const juce::String& paramId, const juce::String& displayName) {
    if (module == nullptr)
        return;

    juce::PopupMenu menu;
    for (auto* slider : sliders)
        if (const auto* entry = midiLearnableRegistry_->find(slider); entry != nullptr && entry->paramId == paramId)
            appendModulateItem(menu, modControlFor(slider), displayName);
    synth::ui::midilearn::appendAutomateItem(menu, owner, nodeId, paramId, displayName,
                                             synth::ui::midilearn::whileAlive(*this));
    appendMidiLearnMenuItems(menu, paramId, displayName);
    showContextMenuHook_(menu);
}

void ModuleComponent::appendMidiLearnMenuItems(juce::PopupMenu& menu, juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return;
    appendMidiLearnMenuItems(menu, param->paramID, synth::ui::midilearn::paramMenuName(module, *param));
}

void ModuleComponent::appendMidiLearnMenuItems(juce::PopupMenu& menu, const juce::String& paramId,
                                               const juce::String& displayName) {
    if (module != nullptr)
        synth::ui::midilearn::appendNodeMidiLearnItems(menu, owner, nodeId, paramId, displayName,
                                                       synth::ui::midilearn::whileAlive(*this));
}

// The registered control that is, or holds, `control`, named for the ask-about key ("Cutoff on Filter").
juce::String ModuleComponent::askLabelFor(const juce::Component* control) const {
    for (const auto* c = control; c != nullptr && c != this; c = c->getParentComponent())
        if (const auto* entry = midiLearnableRegistry_->find(c); entry != nullptr && entry->param != nullptr) {
            const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(entry->param);
            return synth::ui::asksynthy::controlLabel(
                ranged != nullptr ? synth::ui::midilearn::paramMenuName(module, *ranged) : entry->param->getName(100),
                synth::ui::midilearn::nodeOwnerName(owner, nodeId));
        }
    return {};
}

juce::String synth::ui::asksynthy::cardControlLabel(juce::Component* focused) {
    if (focused == nullptr)
        return {};
    if (auto* card = focused->findParentComponentOfClass<ModuleComponent>())
        return card->askLabelFor(focused);
    return {};
}

// ============================================================================
// Armed state (the breathing outline)
// ============================================================================

void ModuleComponent::setMidiLearnArmedParam(const juce::String& paramId) {
    if (midiLearnArmedParamId_ == paramId)
        return;
    // Repaint whatever WAS armed (to clear its outline) as well as whatever now is.
    const auto clearBounds = [this](const juce::String& id) {
        if (id.isEmpty())
            return;
        for (const auto& e : midiLearnableRegistry_->entries())
            if (e.param != nullptr && e.paramId == id) {
                repaint(getLocalArea(e.component, e.component->getLocalBounds()).expanded(2));
                return;
            }
    };
    clearBounds(midiLearnArmedParamId_);
    midiLearnArmedParamId_ = paramId;
    midiLearnArmedSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    clearBounds(midiLearnArmedParamId_);
}

// ============================================================================
// Badges + armed outline (paint)
// ============================================================================

void ModuleComponent::refreshMidiLearnBadges() {
    if (module == nullptr || !owner.onQueryMidiMappingsForNode)
        return;
    const auto mappings = owner.onQueryMidiMappingsForNode(nodeId);
    const bool changed = midiLearnableRegistry_->refreshBadges([&mappings](const juce::String& paramId) {
        const auto found = mappings.find(paramId);
        return found != mappings.end() ? found->second : juce::String();
    });
    if (changed)
        repaint();
}

void ModuleComponent::paintMidiLearnOverlays(juce::Graphics& g) {
    midiLearnableRegistry_->paintMidi(g, *this, midiLearnArmedParamId_, midiLearnArmedSinceMs_);
}

// Test/inspection readers of the registry (declared in ModuleComponent.h, which only forward-declares it).
juce::RangedAudioParameter* ModuleComponent::findMidiLearnableParamForTest(const juce::Component* component) const {
    const auto* entry = midiLearnableRegistry_->find(component);
    return entry != nullptr ? dynamic_cast<juce::RangedAudioParameter*>(entry->param) : nullptr;
}

std::optional<ModuleComponent::MidiLearnableEntryForTest>
ModuleComponent::findMidiLearnableEntryForTest(const juce::Component* component) const {
    const auto* entry = midiLearnableRegistry_->find(component);
    if (entry == nullptr)
        return std::nullopt;
    return MidiLearnableEntryForTest{entry->paramId, entry->hosted};
}

bool ModuleComponent::isMidiLearnBadgeMappedForTest(const juce::Component* component) const {
    const auto* entry = midiLearnableRegistry_->find(component);
    return entry != nullptr && entry->mapped;
}

bool ModuleComponent::isAutomatedMarkerShownForTest(const juce::Component* component) const {
    const auto* entry = midiLearnableRegistry_->find(component);
    return entry != nullptr && entry->marker.isAutomated();
}

float ModuleComponent::automatedMarkerLevelForTest(const juce::Component* component) const {
    const auto* entry = midiLearnableRegistry_->find(component);
    return entry != nullptr ? entry->marker.level(synth::ui::AutomatedMarkerFade::nowMs()) : 0.0f;
}
