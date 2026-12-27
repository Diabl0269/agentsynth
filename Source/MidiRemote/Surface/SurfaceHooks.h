#pragma once

// What a protocol surface asks the app for beyond the graph. Any of them may be unset.

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "Transport/TransportDoc.h"

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_graphics/juce_graphics.h>
#include <optional>
#include <vector>

namespace synth::midi {

/** One on-card parameter of a module; `paramIndexHint` is the hosted-plugin fallback (-1 for our own modules). */
struct SurfaceModuleParam {
    juce::String paramId;
    int paramIndexHint = -1;

    bool operator==(const SurfaceModuleParam&) const = default;
};

/** A module as its card shows it; `params` in on-card order. */
struct SurfaceModule {
    juce::String title;
    juce::Colour colour;
    std::vector<SurfaceModuleParam> params;

    bool operator==(const SurfaceModule&) const = default;
};

/** A view value and the range it can take now. */
struct SurfaceScale {
    double value = 1.0;
    double min = 1.0;
    double max = 1.0;
};

struct SurfaceMarker {
    double beat = 0.0;
    juce::String text;
};

struct SurfaceHooks {
    using NodeID = juce::AudioProcessorGraph::NodeID;

    std::function<void(NodeID)> selectNode;
    std::function<bool(NodeID)> isNodeSelected;
    std::function<void(TrackId)> toggleTrackArm;
    std::function<bool(TrackId)> isTrackArmed;
    std::function<void(const juce::String& actionId)> runAction;
    std::function<bool()> isPlaying;
    std::function<bool()> isRecording;

    // ---- Control mode: the selected module ----
    /** The module that is selected, or invalid when none or several are. Asked every tick. */
    std::function<NodeID()> selectedModule;
    /** Empty for a node with no card (yet). */
    std::function<std::optional<SurfaceModule>(NodeID)> describeModule;
    /** Scrolls the canvas to a module picked from the device. */
    std::function<void(NodeID)> revealModule;

    // ---- Control mode: the timeline and the transport ----
    std::function<SurfaceScale()> timelineZoom; // pixels per beat
    std::function<SurfaceScale()> trackHeight;  // the shared row height scale
    std::function<void(double factor)> zoomTimelineHorizontal;
    std::function<void(double factor)> zoomTimelineVertical;
    /** How far the loop knobs reach, in beats. */
    std::function<double()> arrangementLengthBeats;
    std::function<juce::String(double beat)> positionText; // "bar.beat"
    /** Sorted by beat. */
    std::function<std::vector<SurfaceMarker>()> markers;
    /** The loop as last asked for, valid at once after setLoop. */
    std::function<synth::TransportDoc()> transportState;
    std::function<void(double startBeat, double endBeat, bool enabled)> setLoop;
};

} // namespace synth::midi
