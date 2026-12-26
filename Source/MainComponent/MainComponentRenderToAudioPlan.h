#pragma once

// The job a render to audio (or a freeze) runs: shared by MainComponentRenderToAudio.cpp and the freeze unit.

#include "MainComponent/MainComponentRenderToAudio.h"
#include "MainComponent/MainComponentTypes.h"
#include "Transport/TempoMap.h"
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace synth::maincomponent {
struct AudioTake;
}

// One track being rendered: where its sound comes from and what to put on the new audio track.
struct MainComponentRenderToAudio::Item {
    synth::TrackId source;
    juce::String sourceName;
    juce::String trackName; // the new track's name; empty: "<source> audio"
    juce::uint32 colour = 0;
    double startBeat = 0.0;
    double endBeat = 0.0;
    juce::AudioProcessorGraph::NodeID
        strip;                // the channel strip, or the track's own "Track Audio" node when channelless
    bool channelless = false; // a flatten of an audio track no mixer channel carries
    synth::maincomponent::AudioTake
        file;                   // where this item's strip render lands in the project (shared by items on one strip)
    bool fileOwner = false;     // the first item on a strip moves the file; later ones reuse its asset
    double offsetSeconds = 0.0; // the clip's start within the rendered file
    double fadeInBeats = 0.0;   // the clip's edge fades where the render is not silent (RenderEdgeDeclick.h)
    double fadeOutBeats = 0.0;
    std::optional<synth::TrackId> dropTrack; // the existing Audio track the render lands on, else a new one
    double dropStartBeat = 0.0;
    std::shared_ptr<void> hold; // the span's RenderSpan::hold, released when this item goes
};

// The whole job, shared by the runner's completion and the commit queued after it.
struct MainComponentRenderToAudio::Plan {
    std::vector<Item> items;
    double startBeat = 0.0; // the union of the items' spans: the one range the session renders
    double endBeat = 0.0;
    double secondsPerBeat = 0.5;
    synth::TempoMapData tempo;
    juce::File scratch;
    bool freeze = false; // a freeze (the track keeps its clips and plays the render) rather than new audio tracks
    /** Set for a flatten: the finished file is handed here (ok, its take) and nothing is added to the project. */
    MainComponentRenderToAudio::FlattenDone onFlattened;
};
