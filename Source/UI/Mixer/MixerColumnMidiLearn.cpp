// Right-click MIDI Learn on a mixer column's controls
// docs/control/midi-remote-ui.md#right-click-midi-learn--coverage): the fader, pan, Mute and every
// send-row level knob are ordinary ChannelStripModule parameters, so this reuses the exact
// registry/menu/badge/armed-outline shape the module card uses
// (Source/UI/Graph/ModuleComponent/ModuleComponentMidiLearn.cpp), via the surface-agnostic helpers
// in Source/UI/MidiRemote/MidiLearnMenu.h -- MixerColumnComponent keeps its OWN small registry
// (MidiLearnableEntry) rather than sharing ModuleComponent's, since the two components have no
// common base to hang a shared registry off (Source/UI/CLAUDE.md's "keep per-surface state next
// to the surface that owns its lifetime" reasoning).
//
// Learn/forget/query all route through the SAME GraphEditor-owned callbacks ModuleComponent
// already uses (owner_->onMidiLearnRequested etc., wired once in
// Source/MainComponent/MainComponentSetup.cpp) -- a mixer column's nodeId_ IS the same
// AudioProcessorGraph::NodeID as its strip's canvas ModuleComponent, so there is no second
// MidiLearnController entry point to add for parameter targets (unlike the transport bar's action
// targets, which have no node and need MidiLearnController::armAction() instead --
// TimelineTransportBarMidiLearn.cpp).
//
// Solo IS covered here too, but as a node command rather than a parameter --
// ChannelStripModule::soloed_ is engine state (an std::atomic<bool>), not a
// juce::RangedAudioParameter (Source/Modules/ChannelStripModule.h), so it has nothing for a
// Target::Parameter to point at. Its registry entry (isSolo=true, param=null) routes through
// MixerPanelComponent's onSoloMidiLearnRequested/onSoloMidiForgetRequested/onQuerySoloMidiMapping
// instead of GraphEditor's node-keyed parameter callbacks -- Solo has no graph parameter identity
// for those to key on, so it needs its own small seam rather than sharing MidiLearnController::
// arm()/forget()/queryMappings() (see MidiLearnController::armNodeCommand() and friends).
//
// Also the strip's own menus: the Stereo pan mode, and the Output chip -- the menu of the device's outputs, its named
// undo step, the fallback shown when the chosen pair is not playing, and what its row reads out
// (docs/mixer/output-pairs.md).

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/OutputPair.h"
#include "Mixer/StereoPanMode.h"
#include "MixerColumnComponent.h"
#include "Modules/ChannelStripModule.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/MenuSwitchRow.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>

namespace synth::ui {

// ============================================================================
// Registration
// ============================================================================

void MixerColumnComponent::registerMidiLearnable(juce::Component& control, juce::RangedAudioParameter* param) {
    if (param == nullptr)
        return; // mirrors synth::ui::MidiLearnableRegistry::add's own no-op

    if (std::find(midiLearnListenerTargets_.begin(), midiLearnListenerTargets_.end(), &control) ==
        midiLearnListenerTargets_.end()) {
        control.addMouseListener(this, false);
        midiLearnListenerTargets_.push_back(&control);
    }

    MidiLearnableEntry e;
    e.component = &control;
    e.param = param;
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&control))
        e.baseTooltip = client->getTooltip();
    midiLearnableEntries_.push_back(e);
}

// Mirrors registerMidiLearnable() above for the Solo node command entry -- param stays
// null (isSolo=true is what mouseDown()/refreshMidiLearnBadges() key on instead).
void MixerColumnComponent::registerSoloMidiLearnable() {
    if (std::find(midiLearnListenerTargets_.begin(), midiLearnListenerTargets_.end(), &soloButton_) ==
        midiLearnListenerTargets_.end()) {
        soloButton_.addMouseListener(this, false);
        midiLearnListenerTargets_.push_back(&soloButton_);
    }

    MidiLearnableEntry e;
    e.component = &soloButton_;
    e.isSolo = true;
    e.targetName = "Solo";
    e.baseTooltip = soloButton_.getTooltip();
    midiLearnableEntries_.push_back(e);
}

void MixerColumnComponent::collectPickCandidates(std::vector<PickCandidate>& out) const {
    for (const auto& e : midiLearnableEntries_) {
        if (e.isSolo)
            out.push_back(
                {e.component, synth::midi::PickTarget::nodeCommandTarget(nodeId_, synth::NodeCommandKind::toggleSolo)});
        else if (e.param != nullptr)
            out.push_back({e.component, synth::midi::PickTarget::parameter(nodeId_, e.param->paramID)});
    }
}

juce::RangedAudioParameter*
MixerColumnComponent::findMidiLearnableParamForTest(const juce::Component* component) const {
    for (const auto& e : midiLearnableEntries_)
        if (e.component == component)
            return e.param;
    return nullptr;
}

bool MixerColumnComponent::isMidiLearnBadgeMappedForTest(const juce::Component* component) const {
    for (const auto& e : midiLearnableEntries_)
        if (e.component == component)
            return e.mapped;
    return false;
}

// ============================================================================
// Right-click dispatch
// ============================================================================

void MixerColumnComponent::mouseDown(const juce::MouseEvent& e) {
    if (e.eventComponent == this)
        return; // a click on the column's own background -- mouseUp() handles select-on-click

    if (!e.mods.isPopupMenu())
        return; // left-click on a registered control is the control's own business (drag, toggle, ...)

    const MidiLearnableEntry* entry = nullptr;
    for (const auto& candidate : midiLearnableEntries_)
        if (candidate.component == e.eventComponent) {
            entry = &candidate;
            break;
        }
    if (entry == nullptr)
        return; // not a registered control

    if (entry->isSolo)
        showSoloMidiLearnMenu();
    else if (entry->param != nullptr)
        showParamMidiLearnMenu(*entry->param);
}

// Split out of mouseDown() above so each menu-building branch stays well under the function-size
// cap -- see the two callers for when each one applies.
void MixerColumnComponent::showParamMidiLearnMenu(juce::RangedAudioParameter& param) {
    if (graphEditor_ == nullptr)
        return; // headless build: nothing is wired
    juce::PopupMenu menu;
    appendAutomateMenuItem(menu, param);
    if (param.paramID == "pan" && stereoStrip() != nullptr) {
        appendStereoPanModeItems(menu);
        menu.addSeparator();
    }
    if (!graphEditor_->onMidiLearnRequested) {
        synth::ui::asksynthy::appendControlItem(menu, param.getName(100), header_.getDisplayName(),
                                                "strip:" + juce::String(nodeId_.uid) + ":" + param.paramID);
        if (menu.getNumItems() > 0)
            showContextMenuHook_(menu);
        return; // the MIDI Remote host isn't wired (headless build)
    }

    juce::String label;
    if (graphEditor_->onQueryMidiMappingsForNode) {
        const auto mappings = graphEditor_->onQueryMidiMappingsForNode(nodeId_);
        const auto found = mappings.find(param.paramID);
        if (found != mappings.end())
            label = found->second;
    }

    // Same reasoning as ModuleComponent::appendMidiLearnMenuItems: the popup's actions run
    // asynchronously (showMenuAsync), so `this` must be re-checked rather than captured raw --
    // MixerPanelComponent::rebuild() can destroy this column between the click and the choice.
    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);
    const juce::String paramId = param.paramID;
    GraphEditor* graphEditor = graphEditor_;

    synth::ui::midilearn::MenuContent content;
    content.targetName = param.getName(100);
    content.mappingLabel = label;
    content.learn = [safeThis, graphEditor, paramId] {
        if (safeThis != nullptr && graphEditor->onMidiLearnRequested)
            graphEditor->onMidiLearnRequested(safeThis->nodeId_, paramId);
    };
    content.forget = [safeThis, graphEditor, paramId] {
        if (safeThis != nullptr && graphEditor->onMidiForgetRequested)
            graphEditor->onMidiForgetRequested(safeThis->nodeId_, paramId);
    };
    if (graphEditor_->onEditMidiAssignmentRequested) {
        content.editAssignment = [safeThis, graphEditor, paramId] {
            if (safeThis != nullptr && graphEditor->onEditMidiAssignmentRequested)
                graphEditor->onEditMidiAssignmentRequested(safeThis->nodeId_, paramId);
        };
    }

    synth::ui::midilearn::appendMidiLearnMenuItems(menu, content);
    // After the MIDI block, as on every card knob: the item sits in the same place on every control's menu.
    synth::ui::asksynthy::appendControlItem(menu, param.getName(100), header_.getDisplayName(),
                                            "strip:" + juce::String(nodeId_.uid) + ":" + param.paramID);
    if (menu.getNumItems() == 0)
        return;
    showContextMenuHook_(menu);
}

// "Automate '<Param>'" on the fader, pan and send-level knobs -- the same
// GraphEditor::onAutomateParameterRequested route a canvas knob's right-click uses
// (MainComponent::automateParameter: creates the lane if needed and shows it under its track).
// The Channel Strip has no canvas card, so this is the only way to START a lane on one of its
// parameters from a track with no lanes yet (the track header's fold arrow only shows once one exists).
void MixerColumnComponent::appendAutomateMenuItem(juce::PopupMenu& menu, juce::RangedAudioParameter& param) {
    if (!graphEditor_->onAutomateParameterRequested)
        return;
    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);
    GraphEditor* graphEditor = graphEditor_;
    const juce::String paramId = param.paramID;
    menu.addItem("Automate '" + param.getName(100) + "'", [safeThis, graphEditor, paramId] {
        if (safeThis != nullptr && graphEditor->onAutomateParameterRequested)
            graphEditor->onAutomateParameterRequested(safeThis->nodeId_, paramId);
    });
    menu.addSeparator();
}

// Solo's own menu -- same shape as showParamMidiLearnMenu() above, but through
// MixerPanelComponent's onSoloMidiLearnRequested/onSoloMidiForgetRequested/onQuerySoloMidiMapping
// (set by MixerPanelComponent::rebuild(), forwarding MainComponent's single wiring) rather than
// GraphEditor's parameter-keyed callbacks -- Solo has no paramId for those to key on.
void MixerColumnComponent::showSoloMidiLearnMenu() {
    if (!onSoloMidiLearnRequested)
        return; // the MIDI Remote host isn't wired (headless build)

    const juce::String label = onQuerySoloMidiMapping ? onQuerySoloMidiMapping() : juce::String();

    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);

    synth::ui::midilearn::MenuContent content;
    content.targetName = "Solo";
    content.mappingLabel = label;
    content.learn = [safeThis] {
        if (safeThis != nullptr && safeThis->onSoloMidiLearnRequested)
            safeThis->onSoloMidiLearnRequested();
    };
    content.forget = [safeThis] {
        if (safeThis != nullptr && safeThis->onSoloMidiForgetRequested)
            safeThis->onSoloMidiForgetRequested();
    };

    juce::PopupMenu menu;
    synth::ui::midilearn::appendMidiLearnMenuItems(menu, content);
    synth::ui::asksynthy::appendControlItem(menu, "Solo", header_.getDisplayName(),
                                            "strip:" + juce::String(nodeId_.uid) + ":solo");
    if (menu.getNumItems() == 0)
        return;
    showContextMenuHook_(menu);
}

synth::ui::asksynthy::ControlRef MixerColumnComponent::controlOwner() const {
    synth::ui::asksynthy::ControlRef ref;
    ref.owner = synth::ui::asksynthy::ControlRef::Owner::strip;
    ref.canvas = graphEditor_;
    ref.node = nodeId_.uid;
    ref.ownerName = header_.getDisplayName();
    return ref;
}

std::optional<synth::ui::asksynthy::ControlRef> MixerColumnComponent::controlAt(const juce::Component& within) const {
    for (const auto* c = &within; c != nullptr && c != this; c = c->getParentComponent())
        for (const auto& e : midiLearnableEntries_)
            if (e.component == c) {
                auto ref = controlOwner();
                ref.name = e.isSolo ? juce::String("Solo") : e.param != nullptr ? e.param->getName(100) : e.targetName;
                ref.control = e.isSolo ? juce::String("solo") : e.param != nullptr ? e.param->paramID : e.targetName;
                return ref;
            }
    return std::nullopt;
}

// ============================================================================
// Armed state (the breathing outline)
// ============================================================================

void MixerColumnComponent::setMidiLearnArmedParam(const juce::String& paramId) {
    if (midiLearnArmedParamId_ == paramId)
        return;
    const auto repaintFor = [this](const juce::String& id) {
        if (id.isEmpty())
            return;
        for (const auto& e : midiLearnableEntries_)
            if (e.param != nullptr && e.param->paramID == id) {
                repaint(getLocalArea(e.component, e.component->getLocalBounds()).expanded(2));
                return;
            }
    };
    repaintFor(midiLearnArmedParamId_);
    midiLearnArmedParamId_ = paramId;
    midiLearnArmedSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    repaintFor(midiLearnArmedParamId_);
}

// Mirrors setMidiLearnArmedParam() above for the Solo entry (isSolo, no paramId to key on).
void MixerColumnComponent::setMidiLearnArmedSolo(bool armed) {
    if (midiLearnArmedSolo_ == armed)
        return;
    midiLearnArmedSolo_ = armed;
    if (midiLearnArmedSolo_)
        midiLearnArmedSoloSinceMs_ = juce::Time::getMillisecondCounterHiRes();
    repaint(getLocalArea(&soloButton_, soloButton_.getLocalBounds()).expanded(2));
}

// ============================================================================
// Badges + armed outline (paint)
// ============================================================================

void MixerColumnComponent::refreshMidiLearnBadges() {
    // Solo's mapped flag comes from onQuerySoloMidiMapping (no GraphEditor callback to key on --
    // it has no paramId), so this runs regardless of whether the parameter callback below is wired.
    bool changed = false;
    const auto update = [&](MidiLearnableEntry& e, const juce::String& label) {
        const bool mapped = label.isNotEmpty();
        if (mapped == e.mapped && label == e.label)
            return;
        e.mapped = mapped;
        e.label = label;
        applyEntryTooltip(e);
        changed = true;
    };
    for (auto& e : midiLearnableEntries_)
        if (e.isSolo)
            update(e, onQuerySoloMidiMapping ? onQuerySoloMidiMapping() : juce::String());

    if (graphEditor_ != nullptr && graphEditor_->onQueryMidiMappingsForNode) {
        const auto mappings = graphEditor_->onQueryMidiMappingsForNode(nodeId_);
        for (auto& e : midiLearnableEntries_) {
            if (e.isSolo || e.param == nullptr)
                continue;
            const auto found = mappings.find(e.param->paramID);
            // A mapped parameter whose assignment has no words still shows the dot.
            const bool mapped = found != mappings.end();
            auto label = mapped ? found->second : juce::String();
            if (mapped && label.isEmpty())
                label = "assigned";
            update(e, label);
        }
    }

    if (changed)
        repaint();
}

void MixerColumnComponent::applyEntryTooltip(const MidiLearnableEntry& entry) {
    if (entry.component == &fader_.getSlider()) {
        fader_.setMidiMappingLabel(entry.label); // the fader keeps its own text (shortcut keys), so it joins the line
        return;
    }
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(entry.component))
        client->setTooltip(synth::ui::midilearn::tooltipWithMidiMapping(entry.baseTooltip, entry.label));
}

void MixerColumnComponent::setControlTooltip(juce::Component& control, const juce::String& base) {
    for (auto& e : midiLearnableEntries_) {
        if (e.component != &control)
            continue;
        e.baseTooltip = base;
        applyEntryTooltip(e);
        return;
    }
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&control))
        client->setTooltip(base);
}

void MixerColumnComponent::clearMidiLearnableEntries() {
    for (auto& e : midiLearnableEntries_) {
        e.label = {};
        applyEntryTooltip(e);
    }
    midiLearnableEntries_.clear();
}

// Called from refreshMeter()'s existing 10 Hz tick -- paintMidiLearnArmedOutline() computes
// its alpha from wall time on every paint(), so the outline only visibly "breathes" if something
// keeps asking for a repaint while armed; nothing did before this (setMidiLearnArmedParam/
// setMidiLearnArmedSolo above each repaint exactly once, on the arm/clear edge). Confined to the
// armed control's own bounds, same as every other MIDI Learn repaint here -- never the whole
// column, and bounded overall by RemoteEngine's 10 s learn timeout, not by this tick
// (Source/UI/CLAUDE.md's no-unconditional-repaint rule: this is a no-op whenever nothing is armed).
void MixerColumnComponent::repaintArmedMidiLearnOutline() {
    if (midiLearnArmedSolo_) {
        repaint(getLocalArea(&soloButton_, soloButton_.getLocalBounds()).expanded(2));
        ++midiLearnArmedRepaintCount_;
    }
    if (midiLearnArmedParamId_.isEmpty())
        return;
    for (const auto& e : midiLearnableEntries_) {
        if (e.param == nullptr || e.param->paramID != midiLearnArmedParamId_)
            continue;
        repaint(getLocalArea(e.component, e.component->getLocalBounds()).expanded(2));
        ++midiLearnArmedRepaintCount_;
        break;
    }
}

void MixerColumnComponent::paintMidiLearnOverlays(juce::Graphics& g) {
    const juce::Colour badgeColour = synth::theme::themeOf(*this).colors.midiMapped;
    const juce::Colour armedColour = synth::theme::themeOf(*this).colors.accent;

    for (const auto& e : midiLearnableEntries_) {
        if (!e.mapped)
            continue;
        // `e.component` is a direct child for the fader/pan/mute/solo entries but TWO
        // levels deep for a send-row knob (column -> sendList_ -> knob) -- getLocalArea(component,
        // component's own local bounds) walks the parent chain regardless of depth, unlike
        // component->getBounds() (one level: bounds in its IMMEDIATE parent's frame only). Passing
        // component->getParentComponent() as the source while still handing it component's own
        // local bounds (the pre-fix code) mixed two different coordinate frames and put every
        // badge/outline at this column's own top-left corner instead of on the control.
        const auto bounds = getLocalArea(e.component, e.component->getLocalBounds());
        // A send knob scrolled out of its section (or in a hidden one) shows no badge.
        if (sendViewport_.isParentOf(e.component) &&
            (!sendViewport_.isVisible() || !sendViewport_.getBounds().contains(bounds.getCentre())))
            continue;
        synth::ui::midilearn::paintMidiMappedBadge(g, bounds, badgeColour);
    }

    if (midiLearnArmedSolo_) {
        const auto bounds = getLocalArea(&soloButton_, soloButton_.getLocalBounds());
        synth::ui::midilearn::paintMidiLearnArmedOutline(g, bounds, armedColour, midiLearnArmedSoloSinceMs_);
    }

    if (midiLearnArmedParamId_.isEmpty())
        return;

    for (const auto& e : midiLearnableEntries_) {
        if (e.param == nullptr || e.param->paramID != midiLearnArmedParamId_)
            continue;
        const auto bounds = getLocalArea(e.component, e.component->getLocalBounds());
        synth::ui::midilearn::paintMidiLearnArmedOutline(g, bounds, armedColour, midiLearnArmedSinceMs_);
        break;
    }
}

// ============================================================================
// Stereo pan mode (docs/mixer/mixer.md#stereo-pan-mode): two ticked items on the pan knob's right-click menu and on the
// channel menu the strip's Shift+F10 opens, one undo step per change, and the knob's tooltip and screen-reader
// description naming the mode. A Mono strip has no mode, so it shows neither.
// ============================================================================
ChannelStripModule* MixerColumnComponent::stereoStrip() const {
    if (graph_ == nullptr)
        return nullptr;
    auto* node = graph_->getNodeForId(nodeId_);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    return strip != nullptr && strip->getShape() == ChannelStripModule::Shape::Stereo ? strip : nullptr;
}

void MixerColumnComponent::appendStereoPanModeItems(juce::PopupMenu& menu) {
    const auto* strip = stereoStrip();
    if (strip == nullptr)
        return;
    const auto mode = strip->getStereoPanMode();
    // The column can be rebuilt (and freed) between the click and the choice, so the action re-checks it.
    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);
    const auto choose = [safeThis](synth::StereoPanMode chosen) {
        return [safeThis, chosen] {
            if (safeThis != nullptr)
                safeThis->setStereoPanMode(chosen);
        };
    };
    menu.addSectionHeader("Stereo pan");
    menu.addItem("Move the whole sound", true, mode == synth::StereoPanMode::Whole,
                 choose(synth::StereoPanMode::Whole));
    menu.addItem("Balance (turn the other side down)", true, mode == synth::StereoPanMode::Balance,
                 choose(synth::StereoPanMode::Balance));
}

// Recorded like a rename: the strip's whole extra state before and after, so undo restores the mode and the audio
// thread glides to it through the matrix smoothers (ChannelStripModule::applyGainAndPan).
bool MixerColumnComponent::setStereoPanMode(synth::StereoPanMode mode) {
    auto* strip = stereoStrip();
    if (strip == nullptr || undoManager_ == nullptr || strip->getStereoPanMode() == mode)
        return false;
    const auto before = strip->getExtraState();
    strip->setStereoPanMode(mode);
    const auto after = strip->getExtraState();
    undoManager_->recordNodeExtraStateChange(*graph_, nodeId_, before, after);
    refreshPanTooltip();
    if (onMutated)
        onMutated();
    return true;
}

// The tooltip names the mode on a Stereo strip, so a user who hears a hard pan sum both sides can see why; the same
// words go to the screen reader as the knob's description.
void MixerColumnComponent::refreshPanTooltip() {
    juce::String lead = "Pan";
    juce::String description;
    shownStereoPanMode_ = -1;
    if (const auto* strip = stereoStrip()) {
        shownStereoPanMode_ = static_cast<int>(strip->getStereoPanMode());
        const bool whole = strip->getStereoPanMode() == synth::StereoPanMode::Whole;
        lead = whole ? "Pan (moves the whole sound)" : "Pan (balance)";
        description = whole ? "Moves the whole sound" : "Balance: turns the other side down";
    }
    setControlTooltip(*panSlider_, formatShortcutHint(lead + ": drag to change (Shift for fine)", panShortcutText_));
    panSlider_->setDescription(description);
}

// The mode also changes without this column choosing it (Cmd+Z, a project load, another column's menu for the same
// strip), so the 10 Hz column tick re-reads it; the tooltip is rebuilt only when it differs from what it names.
void MixerColumnComponent::refreshPanTooltipIfModeChanged() {
    const auto* strip = stereoStrip();
    const int mode = strip != nullptr ? static_cast<int>(strip->getStereoPanMode()) : -1;
    if (mode != shownStereoPanMode_)
        refreshPanTooltip();
}

// ---- The Output chip ----

namespace {
// The chip is a third of the strip, so it names the pair alone ("Main", "3/4", "7"); the menu and tooltip say more.
juce::String chipText(const synth::OutputPair& pair) {
    return pair.isMain() ? juce::String("Main") : synth::outputPairLabel(pair);
}

bool listed(const std::vector<synth::OutputPair>& pairs, const synth::OutputPair& pair) {
    return std::find(pairs.begin(), pairs.end(), pair) != pairs.end();
}
} // namespace

// The same text button Master's pan-law chip is (the bottom row's sibling): clicking opens a menu, the panel keeps
// the keys, so the chip itself takes no focus.
void MixerColumnComponent::setUpOutputButton() {
    addChildComponent(outputButton_);
    outputButton_.setClickingTogglesState(false);
    outputButton_.setWantsKeyboardFocus(false);
    outputButton_.setTriggeredByPopupMenuClicks(true);
    outputButton_.onClick = [this] { showOutputMenu(); };
}

ChannelStripModule* MixerColumnComponent::outputStrip() const {
    if (graph_ == nullptr || audioEngine_ == nullptr || !audioEngine_->canRouteOutputPairs())
        return nullptr;
    auto* node = graph_->getNodeForId(nodeId_);
    return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
}

// Re-read on every bind and on the 10 Hz tick: an undo, a project load or a device that lost the pair changes what the
// chip must say without this column choosing it. A pair that is not playing shows in the warning colour with the
// reason in its tooltip, so a lost route is never silent.
void MixerColumnComponent::refreshOutputButton() {
    auto* strip = outputStrip();
    const bool shown = strip != nullptr;
    if (shown != outputButton_.isVisible()) {
        outputButton_.setVisible(shown);
        resized();
    }
    if (!shown) {
        shownOutputKey_.clear();
        return;
    }
    const auto pair = strip->getOutputPair();
    const bool live = audioEngine_->isOutputPairLive(pair);
    const auto key = synth::outputPairStateText(pair) + (live ? "" : "!") + header_.getDisplayName();
    if (key == shownOutputKey_)
        return;
    shownOutputKey_ = key;
    outputButton_.setButtonText(chipText(pair));
    if (live)
        outputButton_.removeColour(juce::TextButton::textColourOffId);
    else
        outputButton_.setColour(juce::TextButton::textColourOffId, synth::theme::themeOf(*this).colors.warning);
    outputButton_.setTitle("Output");
    outputButton_.setComponentID("mixerOutput:" + header_.getDisplayName()); // one id per strip, for test mode
    outputButton_.setDescription(describeOutput());
    outputButton_.setTooltip(live ? "Output: " + synth::outputPairLabel(pair) +
                                        ". Click to choose where this channel plays"
                                  : "Output: " + synth::outputPairLabel(pair) +
                                        " is not available, so this channel plays on Main 1/2. Click to choose");
}

juce::String MixerColumnComponent::describeOutput() const {
    auto* strip = outputStrip();
    if (strip == nullptr)
        return {};
    const auto pair = strip->getOutputPair();
    juce::String text = header_.getDisplayName() + " output, " + synth::outputPairLabel(pair);
    if (!audioEngine_->isOutputPairLive(pair))
        text << ", not available, playing on Main 1/2";
    return text;
}

// Every pair the device has, the chosen one ticked. A chosen pair the device lacks stays listed (ticked, with the
// reason) so the menu shows where the setting went; one that is only switched off in the Audio tab can be picked
// again, which switches its outputs back on.
// The switch beside an output pair: the device's outputs on or off. A device other than the one the menu listed makes
// it unavailable.
static synth::ui::MenuSwitch outputSwitch(AudioEngine& engine, const synth::OutputPair& pair) {
    const auto deviceName = [&engine] {
        auto* device = engine.getDeviceManager().getCurrentAudioDevice();
        return device != nullptr ? device->getName() : juce::String();
    };
    MenuSwitch control;
    control.read = [&engine, pair, deviceName, listedOn = deviceName()] {
        MenuSwitchState state;
        state.available = deviceName() == listedOn && listed(engine.availableOutputPairs(), pair);
        state.on = state.available && engine.isDeviceOutputPairOn(pair);
        state.canFlip = !state.on || engine.canTurnOffDeviceOutputPair(pair);
        return state;
    };
    control.flip = [&engine, pair](bool on) { engine.setDeviceOutputPairOn(pair, on); };
    control.tooltip = "Use this pair of outputs on your audio interface";
    control.blockedTip = "The last output that is on cannot be turned off";
    if (!pair.isMain()) // Main is where an off pair plays
        control.offPickedTip = "Off in Audio settings: playing on Main 1/2";
    return control;
}

void MixerColumnComponent::appendOutputItems(juce::PopupMenu& menu) {
    auto* strip = outputStrip();
    if (strip == nullptr)
        return;
    const auto wanted = strip->getOutputPair();
    const auto pairs = audioEngine_->availableOutputPairs();
    // No switches in the plugin (its host owns the outputs) or with no device open.
    const bool switches =
        audioEngine_->canRouteOutputPairs() && audioEngine_->getDeviceManager().getCurrentAudioDevice() != nullptr;
    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);
    int itemId = 1;
    for (const auto& pair : pairs) {
        juce::String text = synth::outputPairLabel(pair);
        const auto pick = [safeThis, pair] {
            if (safeThis != nullptr)
                safeThis->setOutputPair(pair);
        };
        if (switches) {
            addMenuSwitchRow(menu, itemId++, text, pair == wanted, outputSwitch(*audioEngine_, pair), pick);
            continue;
        }
        if (pair == wanted && !audioEngine_->isOutputPairLive(pair))
            text << " (off in Audio settings: playing on Main 1/2)";
        menu.addItem(text, true, pair == wanted, pick);
    }
    if (!listed(pairs, wanted))
        menu.addItem(synth::outputPairLabel(wanted) + " (not on this device: playing on Main 1/2)", false, true,
                     nullptr);
}

void MixerColumnComponent::showOutputMenu() {
    if (outputStrip() == nullptr)
        return;
    juce::PopupMenu menu;
    menu.addSectionHeader("Output");
    appendOutputItems(menu);
    if (showOutputMenuHook_) {
        showOutputMenuHook_(menu);
        return;
    }
    // Anchored to the chip itself, so a second click on the chip closes the menu instead of reopening it.
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&outputButton_));
}

// Recorded like the pan mode: the strip's extra state before and after, under a name the undo history shows. Picking
// the pair already chosen records nothing but still asks the engine to open its outputs (the way back from "off in
// Audio settings").
bool MixerColumnComponent::setOutputPair(const synth::OutputPair& pair) {
    auto* strip = outputStrip();
    if (strip == nullptr || undoManager_ == nullptr)
        return false;
    const bool changed = !(strip->getOutputPair() == pair);
    const auto before = strip->getExtraState();
    audioEngine_->setStripOutputPair(nodeId_, pair);
    if (changed)
        undoManager_->recordNodeExtraStateChange(*graph_, nodeId_, before, strip->getExtraState(),
                                                 "Set " + header_.getDisplayName() + " output to " +
                                                     synth::outputPairLabel(pair));
    refreshOutputButton();
    if (changed && onMutated)
        onMutated();
    return changed;
}

} // namespace synth::ui
