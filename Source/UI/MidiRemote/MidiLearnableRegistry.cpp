// MidiLearnableRegistry.cpp -- the learnable-control records and the marks drawn over them.
#include "UI/MidiRemote/MidiLearnableRegistry.h"

#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {

// The name the tooltip gives the automated parameter.
juce::String automatedNameFor(juce::AudioProcessorParameter* param, const juce::String& baseTooltip,
                              const juce::String& paramId) {
    if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
        return ranged->getName(100);
    return baseTooltip.isNotEmpty() ? baseTooltip : paramId;
}

// A control inside a hidden section (or a hidden card body view) paints no marker.
bool isChainVisible(const juce::Component& c, const juce::Component& card) {
    for (const auto* p = &c; p != nullptr && p != &card; p = p->getParentComponent())
        if (!p->isVisible())
            return false;
    return true;
}

} // namespace

void MidiLearnableRegistry::add(juce::Component& component, juce::RangedAudioParameter* param) {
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
bool MidiLearnableRegistry::rebind(juce::Component& component, juce::RangedAudioParameter* param) {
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
void MidiLearnableRegistry::setBaseTooltip(const juce::Component& component, const juce::String& tooltip) {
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
void MidiLearnableRegistry::addHosted(juce::Component& component, juce::AudioProcessorParameter& param,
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
void MidiLearnableRegistry::clearHosted() {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [](const Entry& e) { return e.hosted; }),
                   entries_.end());
}

const MidiLearnableRegistry::Entry* MidiLearnableRegistry::find(const juce::Component* component) const {
    for (const auto& e : entries_)
        if (e.component == component)
            return &e;
    return nullptr;
}

bool MidiLearnableRegistry::refreshBadges(const std::function<juce::String(const juce::String&)>& mappingLabelFor) {
    bool changed = false;
    for (auto& e : entries_) {
        const juce::String label = mappingLabelFor(e.paramId);
        const bool mapped = label.isNotEmpty();
        const juce::String tooltip = mapped ? midilearn::midiMappingTooltipLine(label) : juce::String();
        if (mapped == e.mapped && tooltip == e.tooltip)
            continue;
        e.mapped = mapped;
        e.tooltip = tooltip;
        applyTooltip(e);
        changed = true;
    }
    return changed;
}

void MidiLearnableRegistry::applyTooltip(Entry& e) {
    auto* client = dynamic_cast<juce::SettableTooltipClient*>(e.component);
    if (client == nullptr)
        return;
    juce::String text = e.baseTooltip;
    if (e.mapped)
        text = text.isNotEmpty() ? text + " - " + e.tooltip : e.tooltip;
    if (e.marker.isAutomated()) {
        const juce::String line = "Automated: " + e.automatedName;
        text = text.isNotEmpty() ? text + "\n" + line : line;
    }
    client->setTooltip(text);
}

bool MidiLearnableRegistry::refreshAutomated(const std::set<juce::String>& automatedParamIds, double nowMs,
                                             bool reducedMotion) {
    bool changed = false;
    for (auto& e : entries_) {
        const bool automated = automatedParamIds.count(e.paramId) > 0;
        if (automated == e.marker.isAutomated())
            continue;
        e.marker.setAutomated(automated, nowMs, reducedMotion);
        e.automatedName = automated ? automatedNameFor(e.param, e.baseTooltip, e.paramId) : juce::String();
        if (automated) {
            e.descriptionBeforeAutomated = e.component->getDescription();
            e.component->setDescription(e.descriptionBeforeAutomated.isNotEmpty()
                                            ? e.descriptionBeforeAutomated + ". Automated"
                                            : juce::String("Automated"));
        } else {
            e.component->setDescription(e.descriptionBeforeAutomated);
            e.descriptionBeforeAutomated = {};
        }
        applyTooltip(e);
        changed = true;
    }
    return changed;
}

void MidiLearnableRegistry::paintMidi(juce::Graphics& g, juce::Component& card, const juce::String& armedParamId,
                                      double armedSinceMs) const {
    const auto& colours = synth::theme::themeOf(card).colors;
    for (const auto& e : entries_)
        if (e.mapped)
            midilearn::paintMidiMappedBadge(g, card.getLocalArea(e.component, e.component->getLocalBounds()),
                                            colours.midiMapped);
    if (armedParamId.isEmpty())
        return;
    for (const auto& e : entries_) {
        if (e.param == nullptr || e.paramId != armedParamId)
            continue;
        // Time-bounded overall by RemoteEngine's 10 s learn timeout; repainted only by the owner's gated tick while
        // armed, never a free-running animation (docs/control/midi-remote-ui.md#the-learn-interaction).
        midilearn::paintMidiLearnArmedOutline(g, card.getLocalArea(e.component, e.component->getLocalBounds()),
                                              colours.accent, armedSinceMs);
        break;
    }
}

void MidiLearnableRegistry::paintAutomated(juce::Graphics& g, juce::Component& card) const {
    const juce::Colour textPrimary = synth::theme::themeOf(card).colors.textPrimary;
    const double now = AutomatedMarkerFade::nowMs();
    for (const auto& e : entries_) {
        const float level = e.marker.level(now);
        if (level <= 0.0f || !isChainVisible(*e.component, card))
            continue;
        paintAutomatedMarker(g, card.getLocalArea(e.component, e.component->getLocalBounds()),
                             automatedMarkerColour(textPrimary, level));
    }
}

void MidiLearnableRegistry::repaintAutomated(juce::Component& card) const {
    for (const auto& e : entries_)
        if (!e.marker.isSettled(AutomatedMarkerFade::nowMs()) || e.marker.isAutomated())
            card.repaint(
                automatedMarkerRect(card.getLocalArea(e.component, e.component->getLocalBounds())).expanded(2));
}

void MidiLearnableRegistry::repaintArmed(juce::Component& card, const juce::String& paramId) const {
    for (const auto& e : entries_)
        if (e.param != nullptr && e.paramId == paramId) {
            card.repaint(card.getLocalArea(e.component, e.component->getLocalBounds()).expanded(2));
            return;
        }
}

} // namespace synth::ui
