#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <optional>

class MainComponent;

/**
 * Bringing a Standard MIDI File onto the timeline, from a drop on the clip lanes or from File > Import MIDI.
 * A friend of MainComponent; message thread only.
 */
struct MainComponentMidiImport {
    /** File > Import MIDI: asks for a file, then imports it at the playhead onto the selected MIDI track. */
    static void prompt(MainComponent& mc);
    /**
     * Imports `file` at `startBeat` as ONE undo step. The file's Nth part becomes a clip on the Nth MIDI
     * track from `target` downwards, and a part past the last one on a new MIDI track; with no `target`, all of them
     * get new tracks.
     * A file that cannot be imported changes nothing and says why in the status bar.
     */
    static void importFile(MainComponent& mc, const juce::File& file, std::optional<synth::TrackId> target,
                           double startBeat);
    /** The body of Add Track > MIDI's undo step (call inside a recorded combined change); invalid at the track limit.
     */
    static synth::TrackId buildMidiTrack(MainComponent& mc, int index, const juce::String& name);
};
