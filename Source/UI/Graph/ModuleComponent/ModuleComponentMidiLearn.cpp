// Right-click MIDI Learn on a module-card control (docs/control/midi-remote-ui.md#right-click-midi-learn--coverage /
// docs/control/midi-remote-ui.md#the-learn-interaction). Three concerns live here:
//
//   REGISTRY   ModuleComponent::MidiLearnableRegistry (declared in ModuleComponent.h, defined
//              below) -- every control createControls()/the header-button block registered via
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
#include "UI/Graph/CardBody/CardLayoutQuickEdit.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

using namespace detail;

// ============================================================================
// ModuleComponent::MidiLearnableRegistry
// ============================================================================

void ModuleComponent::MidiLearnableRegistry::add(juce::Component& component, juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return; // mirrors sliderParams' own "a control built without a real parameter" no-op
    Entry e;
    e.component = &component;
    e.param = param;
    e.paramId = param->paramID;
    if (auto* tooltipClient = dynamic_cast<juce::SettableTooltipClient*>(&component))
        e.baseTooltip = tooltipClient->getTooltip();
    entries_.push_back(std::move(e));
}

// A knob that re-binds (the Drum Kit's picked-pad knobs follow the pad) keeps one entry: on a new parameter its
// mapping badge, automated marker and their tooltip lines start over, so the next tick shows the new parameter's own.
// The control's current tooltip becomes the base either way, since its owner rewrites it on every bind.
bool ModuleComponent::MidiLearnableRegistry::rebind(juce::Component& component, juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return false;
    for (auto& e : entries_) {
        if (e.component != &component)
            continue;
        if (e.paramId != param->paramID) {
            if (e.marker.isAutomated())
                e.component->setDescription(e.descriptionBeforeAutomated);
            e.param = param;
            e.paramId = param->paramID;
            e.mapped = false;
            e.tooltip = {};
            e.marker = {};
            e.automatedName = {};
            e.descriptionBeforeAutomated = {};
        }
        if (auto* tooltipClient = dynamic_cast<juce::SettableTooltipClient*>(&component))
            e.baseTooltip = tooltipClient->getTooltip();
        applyTooltip(e);
        return false;
    }
    add(component, param);
    return true;
}

// The control keeps showing its mapping on top of the new tooltip, the way it would have had the
// tooltip been set before registration.
void ModuleComponent::MidiLearnableRegistry::setBaseTooltip(const juce::Component& component,
                                                            const juce::String& tooltip) {
    for (auto& e : entries_) {
        if (e.component != &component)
            continue;
        e.baseTooltip = tooltip;
        applyTooltip(e);
    }
}

// A hosted-plugin card's knob/toggle/choice control. `param` is the live instance
// parameter (a juce::HostedAudioProcessorParameter in practice, never a RangedAudioParameter with
// a real paramID) and `paramId` is the slot's own stable id -- see CardLayout.h.
void ModuleComponent::MidiLearnableRegistry::addHosted(juce::Component& component, juce::AudioProcessorParameter& param,
                                                       const juce::String& paramId) {
    Entry e;
    e.component = &component;
    e.param = &param;
    e.paramId = paramId;
    e.hosted = true;
    if (auto* tooltipClient = dynamic_cast<juce::SettableTooltipClient*>(&component))
        e.baseTooltip = tooltipClient->getTooltip();
    entries_.push_back(std::move(e));
}

// A hosted card rebuild (layout change, instance swap) tears down every widget it created and
// builds new ones -- this must run BEFORE that teardown, or an entry is left pointing at a freed
// Component until the next add() overwrites it (docs/control/plugin-card-layout.md's rebuild
// triggers). Built-in entries are created once in createControls() and never rebuilt, so this
// never touches them.
void ModuleComponent::MidiLearnableRegistry::clearHosted() {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry& e) { return e.hosted; }),
                   entries_.end());
}

const ModuleComponent::MidiLearnableRegistry::Entry*
ModuleComponent::MidiLearnableRegistry::find(const juce::Component* component) const {
    for (const auto& e : entries_)
        if (e.component == component)
            return &e;
    return nullptr;
}

bool ModuleComponent::MidiLearnableRegistry::refreshBadges(
    const std::function<juce::String(const juce::String&)>& mappingLabelFor) {
    bool changed = false;
    for (auto& e : entries_) {
        const juce::String label = mappingLabelFor(e.paramId);
        const bool mapped = label.isNotEmpty();
        const juce::String tooltip = mapped ? "MIDI: " + label : juce::String();
        if (mapped == e.mapped && tooltip == e.tooltip)
            continue;
        e.mapped = mapped;
        e.tooltip = tooltip;
        applyTooltip(e);
        changed = true;
    }
    return changed;
}

// ============================================================================
// Registration
// ============================================================================

void ModuleComponent::registerMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param) {
    midiLearnableRegistry_.add(control, param);
}

// The card hears the control's right-click from its first bind on, like a createControls() knob.
void ModuleComponent::rebindMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param) {
    if (midiLearnableRegistry_.rebind(control, param))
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
    midiLearnableRegistry_.addHosted(control, param, paramId);
}

void ModuleComponent::clearHostedMidiLearnable() { midiLearnableRegistry_.clearHosted(); }

// Test/inspection: every registered control's parameter id and hosted flag, in registration order.
std::vector<ModuleComponent::MidiLearnableEntryForTest> ModuleComponent::midiLearnableEntriesForTest() const {
    std::vector<MidiLearnableEntryForTest> out;
    for (const auto& e : midiLearnableRegistry_.entries())
        out.push_back({e.paramId, e.hosted});
    return out;
}

// The pick-target overlay's view of this card: every registered control with its parameter,
// so the overlay never needs to know what a card is. Hosted controls are included the same as
// built-in ones -- e.paramId is the identity to key on either way.
void ModuleComponent::collectPickCandidates(std::vector<synth::ui::PickCandidate>& out) const {
    for (const auto& e : midiLearnableRegistry_.entries())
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
    for (const auto& entry : midiLearnableRegistry_.entries()) // a Drum Kit pad knob with a modulation slot
        if (entry.param == param)
            appendModulateItem(menu, modControlFor(entry.component), entry.component->getTitle());
    appendMidiLearnMenuItems(menu, param->paramID, param->getName(100));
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

    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    const auto nodeIdCopy = nodeId;

    juce::PopupMenu menu;
    for (auto* slider : sliders)
        if (const auto* entry = midiLearnableRegistry_.find(slider); entry != nullptr && entry->paramId == paramId)
            appendModulateItem(menu, modControlFor(slider), displayName);
    menu.addItem("Automate '" + displayName + "'", [safeThis, nodeIdCopy, paramId] {
        if (safeThis == nullptr)
            return;
        if (safeThis->owner.onAutomateParameterRequested)
            safeThis->owner.onAutomateParameterRequested(nodeIdCopy, paramId);
    });
    appendMidiLearnMenuItems(menu, paramId, displayName);
    showContextMenuHook_(menu);
}

void ModuleComponent::appendMidiLearnMenuItems(juce::PopupMenu& menu, juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return;
    appendMidiLearnMenuItems(menu, param->paramID, param->getName(100));
}

void ModuleComponent::appendMidiLearnMenuItems(juce::PopupMenu& menu, const juce::String& paramId,
                                               const juce::String& displayName) {
    if (paramId.isEmpty() || module == nullptr || !owner.onMidiLearnRequested)
        return; // headless build, mid-teardown, or MainComponent never wired the MIDI Remote host

    juce::String label;
    if (owner.onQueryMidiMappingsForNode) {
        const auto mappings = owner.onQueryMidiMappingsForNode(nodeId);
        const auto found = mappings.find(paramId);
        if (found != mappings.end())
            label = found->second;
    }

    // The popup's actions run asynchronously (showMenuAsync), so `this` must be re-checked rather
    // than captured raw -- same reasoning as showAutomateMenuForSlider's own comment.
    juce::Component::SafePointer<ModuleComponent> safeThis(this);

    synth::ui::midilearn::MenuContent content;
    content.targetName = displayName;
    content.mappingLabel = label;
    content.learn = [safeThis, paramId] {
        if (safeThis != nullptr)
            safeThis->armMidiLearnFor(paramId);
    };
    content.forget = [safeThis, paramId] {
        if (safeThis != nullptr)
            safeThis->forgetMidiFor(paramId);
    };
    if (owner.onEditMidiAssignmentRequested) {
        content.editAssignment = [safeThis, paramId] {
            if (safeThis != nullptr && safeThis->owner.onEditMidiAssignmentRequested)
                safeThis->owner.onEditMidiAssignmentRequested(safeThis->nodeId, paramId);
        };
    }
    synth::ui::midilearn::appendMidiLearnMenuItems(menu, content);
}

void ModuleComponent::armMidiLearnFor(const juce::String& paramId) {
    if (owner.onMidiLearnRequested)
        owner.onMidiLearnRequested(nodeId, paramId);
}

void ModuleComponent::forgetMidiFor(const juce::String& paramId) {
    if (owner.onMidiForgetRequested)
        owner.onMidiForgetRequested(nodeId, paramId);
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
        for (const auto& e : midiLearnableRegistry_.entries())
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
    const bool changed = midiLearnableRegistry_.refreshBadges([&mappings](const juce::String& paramId) {
        const auto found = mappings.find(paramId);
        return found != mappings.end() ? found->second : juce::String();
    });
    if (changed)
        repaint();
}

void ModuleComponent::paintMidiLearnOverlays(juce::Graphics& g) {
    const juce::Colour badgeColour = synth::theme::themeOf(*this).colors.midiMapped;
    const juce::Colour armedColour = synth::theme::themeOf(*this).colors.accent;

    for (const auto& e : midiLearnableRegistry_.entries()) {
        if (e.mapped)
            synth::ui::midilearn::paintMidiMappedBadge(g, getLocalArea(e.component, e.component->getLocalBounds()),
                                                       badgeColour);
    }

    if (midiLearnArmedParamId_.isEmpty())
        return;

    for (const auto& e : midiLearnableRegistry_.entries()) {
        if (e.param == nullptr || e.paramId != midiLearnArmedParamId_)
            continue;
        // Time-bounded overall by RemoteEngine's 10 s learn timeout (setMidiLearnArmedParam({})
        // on cancel/bind/timeout); repainted only by the existing gated 15 Hz timerCallback while
        // armed -- never a free-running animation (docs/control/midi-remote-ui.md#the-learn-interaction).
        synth::ui::midilearn::paintMidiLearnArmedOutline(g, getLocalArea(e.component, e.component->getLocalBounds()),
                                                         armedColour, midiLearnArmedSinceMs_);
        break;
    }
}
