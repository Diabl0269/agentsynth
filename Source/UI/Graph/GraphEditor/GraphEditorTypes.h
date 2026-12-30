// GraphEditorTypes.h
//
// Nested value types GraphEditor exposed as GraphEditor::X, kept in their own header to keep
// GraphEditor.h small. GraphEditor.h
// pulls this in and re-exposes each type via a `using` alias, so every existing `GraphEditor::X`
// spelling (callers, tests) keeps compiling unchanged.
#pragma once

#include "UI/Graph/CableColour.h"
#include <cstdint>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class MacroCardComponent;
class ModuleComponent;

namespace graph_editor_types {

// ---- Locate Master -------------------------------------------------------------------------
// Once Master and Audio Output exist (New Patch seeds an Audio
// Output), auto-arrange or a drag can leave them anywhere on the canvas. This is the
// lightweight canvas-only stopgap — the durable answer is the mixer panel
// (docs/mixer/mixer.md), not built here.
enum class LocateMasterResult {
    NoTarget,   // neither node exists yet — graceful no-op
    Master,     // Master was selected and brought into view
    AudioOutput // no Master yet; fell back to Audio Output
};

/** Raw-channel wiring for a single cable: the channel each end starts at, and how many
 *  consecutive per-voice channels the cable covers (1 = an ordinary mono wire).
 *  Voice v connects sourceChannel(v) -> destChannel(v). */
struct PolyLink {
    int sourceRawChannel = 0;
    int destRawChannel = 0;
    int voiceCount = 1;
    // 1 for a voice-to-voice fan; 0 when a single mono source is broadcast to every voice of
    // the destination fan, so all N wires leave the same source channel.
    int sourceStride = 1;
    // Gap between the destination's consecutive raw channels: 1 for every fan except a collapsed
    // jack whose second leg sits on a split block (the Channel Strip's kRightBase).
    int destStride = 1;

    int sourceChannel(int voice) const noexcept { return sourceRawChannel + voice * sourceStride; }
    int destChannel(int voice) const noexcept { return destRawChannel + voice * destStride; }
};

// ---- Cables ---------------------------------------------------------------------------------
// A "cable" is one wire as the USER sees it, which is not the same thing as a graph edge: an
// attenuverter chain is two edges plus a hidden node, and a poly bus is N edges. Both render as a
// single wire, so anything that identifies, hit-tests, or colours a cable has to key on this
// logical view rather than on juce::AudioProcessorGraph::Connection.

/** Stable identity for a user-visible cable. Survives repaints; used to tell whether the
 *  hovered cable actually changed (so hover does not repaint on every mouse move). */
struct CableId {
    uint32_t srcUid = 0;
    int srcPort = 0;
    uint32_t dstUid = 0;
    int dstPort = 0;
    uint32_t attenUid = 0; // non-zero only for an attenuverter chain

    bool operator==(const CableId& o) const noexcept {
        return srcUid == o.srcUid && srcPort == o.srcPort && dstUid == o.dstUid && dstPort == o.dstPort &&
               attenUid == o.attenUid;
    }
    bool operator!=(const CableId& o) const noexcept { return !(*this == o); }
};

/** One drawn wire, with everything paint() and hit-testing need. Produced by
 *  buildVisibleCables() so the canvas and the mouse agree on where cables are — if these
 *  were computed separately they would drift and clicks would miss the wire. */
struct VisibleCable {
    enum class Kind {
        Direct,            // a plain audio or MIDI graph edge
        AttenuverterChain, // source -> attenuverter -> destination, drawn as one wire + knob
        ModRouting         // DirectCV / PolyBus mod routing
    };

    CableId id;
    Kind kind = Kind::Direct;
    juce::Point<float> p1, p2; // canvas coords
    synth::ui::CableSignal signal = synth::ui::CableSignal::Audio;
    synth::ui::ModuleCategory sourceCategory = synth::ui::ModuleCategory::Utility;
    bool isBypassed = false;
    float activity = 0.0f;    // drives brightness / width
    bool isPolyBus = false;   // RoutingKind::PolyBus — drives the "xN" bundle badge
    int voiceCount = 1;       // PolyBus bundle size (badge)
    float attenAmount = 0.0f; // AttenuverterChain knob value, -1..1
    // Its look (activity, bypass, amount) has changed since the memo was built: drawn over the canvas' static layer on
    // every frame, never into its picture
    // (docs/layout/rendering.md#an-idle-canvas-with-moving-flow-dots-draws-one-picture).
    bool drawnLive = false;

    // The logical destination, RAW channel (matches ModulationTarget::channelIndex /
    // ModulationRouting::destChannelIndex — NOT dstPort, a visible jack index) — set for every
    // cable kind, since it also doubles as the hover-correlation key. landsOnKnob is true only when
    // an AttenuverterChain cable's p2 was re-anchored onto its target knob's ring start point
    // instead of the gutter jack (docs/layout/cables.md#knob-landing) — DirectCV/PolyBus and a
    // hidden-page knob keep landsOnKnob false and p2 at the jack.
    uint32_t destNodeId = 0;
    int destChannel = 0;
    bool landsOnKnob = false;
    // p2 is the parked end of a knob-only target whose knob is out of view (on the tab button or pad tile that brings
    // it back); it draws the landing dot too, and the dot is a pickup point.
    bool parkedEnd = false;
    // The parked end sits on a Snapshots button. Kept here because a removed cable outlives its card.
    bool endsOnSnapshotsButton = false;
};

// ---- Macro auto-port preference ---------------------------------------------------------------
// Tri-state; GraphEditorMacroPrompts.cpp's requestGroupSelectionIntoMacro() explains the persistence.
enum class MacroAutoPortPreference { Unset, AutoCreatePorts, LeaveCablesAsIs };

// ---- Macro port recolour ----------------------------------------------------------------------
// The two surfaces that draw a macro port's jack; card/widget are null when the macro is
// collapsed/absent.
struct MacroPortRecolourTargets {
    MacroCardComponent* card = nullptr;
    ModuleComponent* widget = nullptr;
};

// ---- Hover correlation ------------------------------------------------------------------------
// The modulation target (destination node + RAW channel) correlated with a hover in EITHER
// direction: hovering a cable that lands on a knob, or hovering the knob/ring itself. Cable paint
// treats it like the hovered cable id; ModuleComponent's ring paint reads it back to highlight the
// ring. One shared piece of state, since both directions mean "this routing is what the user is
// looking at". docs/modules/modulation.md#modulation-rings-on-knobs.
struct HoveredModTarget {
    juce::AudioProcessorGraph::NodeID nodeId;
    int channel = 0;
    bool operator==(const HoveredModTarget& o) const noexcept { return nodeId == o.nodeId && channel == o.channel; }
};

// ---- Alignment guides -------------------------------------------------------------------------
// During drag previews, guide positions stored for visual feedback.
struct AlignmentGuide {
    juce::Point<float> start; // line start point (canvas coords)
    juce::Point<float> end;   // line end point (canvas coords)
    int type;                 // 0=left,1=right,2=top,3=bottom,4=centerX,5=centerY
};

// ---- Drum Kit card hooks -----------------------------------------------------------------------
// Set by MainComponent; the card owns no timeline.
struct DrumKitCardHooks {
    // The instrument picker's "Get more sounds..." row (Sampler and Drum Kit): opens Settings > Sound packs.
    std::function<void()> openSoundPacks;
    // A card's "Find in sound browser" (Sampler, Drum Kit, Wavetable): the Sounds view, searching for `query`.
    std::function<void(const juce::String& query)> findInSounds;
    // Is a track playing the kit, and a press of the card's "Drum machine" button while one does (with none the card
    // opens a Drum Sequencer itself).
    std::function<bool(juce::AudioProcessorGraph::NodeID)> hasTrack;
    std::function<void(juce::AudioProcessorGraph::NodeID)> openDrumMachine;
    // Does the MIDI of any track reach the kit, so the card's clip knobs have clips to move.
    std::function<bool(juce::AudioProcessorGraph::NodeID)> clipsPlay;
    // Hiding the pad on `note`: runs `proceed` at once, or after the person confirms when its drum has hits in a clip.
    std::function<void(juce::AudioProcessorGraph::NodeID, int note, const juce::String& padName,
                       std::function<void()> proceed)>
        confirmHidePad;
    // The "Put in the song" button of a sequencer card (any of the three): its pattern becomes a clip on the timeline,
    // growing out of `button`.
    std::function<void(juce::AudioProcessorGraph::NodeID, juce::Component& button)> putPatternInSong;
    // The user's settings: a pad's colour picker favourites, and the "cable to a pad's instrument" preference.
    std::function<juce::PropertiesFile*()> userSettings;
};

} // namespace graph_editor_types
