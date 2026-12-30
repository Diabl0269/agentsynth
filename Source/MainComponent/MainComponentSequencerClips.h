#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipSequencerLink.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

class MainComponent;
class ModuleComponent;

/**
 * A sequencer card's pattern as a clip on the timeline, and a clip as a card's pattern: always a copy, one undo step,
 * and never both playing. A friend of MainComponent; message thread only.
 * docs/modules/drum-sequencer.md#put-in-the-song.
 */
struct MainComponentSequencerClips {
    using NodeID = juce::AudioProcessorGraph::NodeID;
    using Target = synth::ui::ClipSequencerLink::Target;

    /** Where a dragged button was let go; no track means a new one. */
    struct Place {
        std::optional<synth::TrackId> track;
        double startBeat = 0.0;
    };

    /** Ties the cards' button and the clip lanes to the functions below; called once, while the app is built. */
    static void wire(MainComponent& mc);

    /** The picked pattern of `sequencer` becomes a clip and its Run goes off. Without a `place` it goes at the playhead
     *  on the track that plays what the card plays, or on a new track cabled to that. With clips in the way it goes
     *  after them. With a `button` the clip grows out of it. */
    static void putInSong(MainComponent& mc, NodeID sequencer, const std::optional<Place>& place,
                          juce::Component* button);

    /** The cards `clip` fits (Drum Sequencers for a Drum Kit's track, else Sequencers and Poly Sequencers), then new
     *  ones; or why there are none. */
    static synth::ui::ClipSequencerLink::Targets targetsFor(MainComponent& mc, synth::ClipId clip);

    /** `clip` replaces the picked pattern of `target` and is muted. With `reveal` the canvas moves to the card. */
    static void copyToSequencer(MainComponent& mc, synth::ClipId clip, const Target& target, bool reveal);

private:
    static std::optional<synth::TrackId> trackPlayingWith(MainComponent& mc, NodeID sequencer);
    static synth::TrackId newTrackFor(MainComponent& mc, NodeID sequencer, const juce::String& name);
    /** What a track's notes go to first: its instrument, else whatever its Track In is cabled to; invalid when none. */
    static NodeID playedBy(MainComponent& mc, synth::TrackId track);
    static ModuleComponent* sequencerCardAt(MainComponent& mc, juce::Point<int> screen);
    static void dropOnCard(MainComponent& mc, synth::ClipId clip, juce::Point<int> screen);
    static void wireClipToSequencer(MainComponent& mc);
};
