#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth::ui {

// One captured clip, relative to the earliest selected clip's start at copy time (see copySelectedClips()).
// Notes are already clip-relative in the doc; addNote() reassigns their ids on paste.
struct TimelineClipboardClip {
    synth::ClipRow originalRow; // a track, or one of its take lanes
    // The track kind this clip needs on paste, derived at COPY time from the payload
    // (non-empty assetRef -> Audio, else Midi) rather than from the track it sat on: the
    // payload is what decides where it can be played, and it is also what
    // TimelineDoc::moveClipToTrack checks.
    synth::TrackKind requiredKind = synth::TrackKind::Midi;
    double relativeStartBeat = 0.0;
    double lengthBeats = 4.0;
    juce::String name;
    std::vector<synth::MidiNote> notes; // each note's own muted flag travels with it
    std::vector<synth::CcLane> ccLanes;
    bool muted = false;
    // Audio fields, drum machine settings and the piano roll scale: captured and restored so a paste yields the
    // same clip.
    juce::String assetRef;
    double gainDb = 0.0;
    double fadeInBeats = 0.0;
    double fadeOutBeats = 0.0;
    double fadeInCurve = 0.0, fadeOutCurve = 0.0;
    double sourceStartSeconds = 0.0;
    double sourceBpm = 0.0;       // the tempo a warped audio clip follows the song from; 0 plays at its own speed
    double pitchSemitones = 0.0;  // an audio clip's pitch shift
    synth::TakeLaneId pickedLane; // the take lane the sound came from: the row copied from, else Clip::pickedLane
    int stepsPerBar = synth::Clip::kDefaultStepsPerBar;
    synth::DrumStep drumStep;
    double swing = synth::Clip::kStraightSwing;
    double humanise = 0.0;
    double variation = 0.0;
    synth::OwnStep swingStep, humaniseStep;
    int drumStyle = synth::Clip::kNoDrumStyle;
    std::vector<synth::Clip::DrumRow> drumRows;
    std::vector<int> mutedPitches, soloPitches;
    std::optional<synth::MusicalScale> scale; // the piano roll's scale choice
    bool scaleVisible = false;
    std::optional<std::pair<int, int>> noteRange;            // the piano roll's saved note range
    std::optional<synth::Clip::StretchOrigin> stretchOrigin; // where a stretched audio clip's sound came from
    std::shared_ptr<const synth::melody::HumTake> humTake;   // the hummed take a converted clip keeps
};
} // namespace synth::ui
