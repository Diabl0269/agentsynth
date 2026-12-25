#pragma once

// MidiLearnableRegistry: every learnable control of one module's parameters on one component (a module card, or a
// folded macro's face for one member) and the marks drawn over them: the MIDI-mapped badge, the armed outline and the
// automated marker, with the tooltip and screen-reader lines that go with them. Entries are non-owning: the component
// owning the controls drops the registry with them. Message thread only.

#include "UI/Layout/AutomatedMarker.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include <vector>

namespace synth::ui {

class MidiLearnableRegistry {
public:
    struct Entry {
        juce::Component* component = nullptr;
        juce::AudioProcessorParameter* param = nullptr; // base class: ranged (built-in) or hosted
        juce::String paramId;                           // ranged: param->paramID; hosted: the slot's stable paramId
        bool hosted = false;                            // true for a plugin-card knob/toggle/choice
        bool mapped = false;                            // badge cache, written only by refreshBadges() below
        juce::String tooltip;                           // assignment text, e.g. "MIDI: Knob 1 on Launchkey Mini MK3"
        juce::String baseTooltip;                       // component's own tooltip at registration (e.g. "Bypass")
        synth::ui::AutomatedMarkerFade marker;          // the "has an automation lane" glyph's fade
        juce::String automatedName;                     // what the tooltip says is automated; set with the marker
        juce::String descriptionBeforeAutomated;        // restored when the lane goes
    };

    void add(juce::Component& component, juce::RangedAudioParameter* param);
    /** Points `component`'s entry at `param` (adds one if missing); true when it added. */
    bool rebind(juce::Component& component, juce::RangedAudioParameter* param);
    /** Hosted-card counterpart of add() -- see the .cpp for why `param`/`paramId` differ. */
    void addHosted(juce::Component& component, juce::AudioProcessorParameter& param, const juce::String& paramId);
    /** Drops every hosted entry; call before a hosted card rebuild destroys its widgets. */
    void clearHosted();
    const Entry* find(const juce::Component* component) const;
    /** A tooltip given to `component` after it registered; no-op for an unregistered one. */
    void setBaseTooltip(const juce::Component& component, const juce::String& tooltip);
    const std::vector<Entry>& entries() const { return entries_; }

    /** Mapped display label for `paramId` ("Knob 1 on Launchkey Mini"), or empty if unmapped.
     *  Refreshes every entry's badge/tooltip cache; returns whether anything changed. */
    bool refreshBadges(const std::function<juce::String(const juce::String&)>& mappingLabelFor);

    /** Moves every entry's automated marker towards its parameter's state, and rewrites the control's tooltip
     *  and screen-reader description to match. Returns whether any entry changed target. */
    bool refreshAutomated(const std::set<juce::String>& automatedParamIds, double nowMs, bool reducedMotion);
    /** The control's tooltip: its own text, then the MIDI mapping, then the "Automated: ..." line. */
    static void applyTooltip(Entry& entry);
    std::vector<Entry>& mutableEntries() { return entries_; }

    /** Badges on the mapped controls and the armed outline round `armedParamId`'s, in `card`'s coordinates. */
    void paintMidi(juce::Graphics& g, juce::Component& card, const juce::String& armedParamId,
                   double armedSinceMs) const;
    /** The automated markers at their current fade. */
    void paintAutomated(juce::Graphics& g, juce::Component& card) const;
    /** Repaints the corners of `card` that a marker fade touches. */
    void repaintAutomated(juce::Component& card) const;
    /** Repaints the armed outline's area round `paramId`'s control. */
    void repaintArmed(juce::Component& card, const juce::String& paramId) const;

private:
    std::vector<Entry> entries_;
};

} // namespace synth::ui
