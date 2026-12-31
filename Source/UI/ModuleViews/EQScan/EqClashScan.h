// EqClashScan.h -- what the All EQs window's "Scan song" asks of the app: play the whole song silently, faster than
// realtime, and tell where the edited EQ's channel clashes with the other tracks
// (docs/architecture/channel-listening.md#scanning-the-whole-song). The window knows no engine; the app hands it one of
// these (MainComponentClashScan).
#pragma once

#include "AudioEngine/Listening/ClashPlace.h"
#include <juce_events/juce_events.h>
#include <vector>

namespace synth {
class TempoMapData;
}

namespace synth::ui {

/** Broadcasts a change whenever an answer may have changed. MESSAGE THREAD only. */
class EqClashScan : public juce::ChangeBroadcaster {
public:
    enum class State {
        Idle,     // never scanned, or cancelled before a first result
        Scanning, // the older result, if any, still answers
        Done,
        Stale // the song may sound different now; the places are the older ones
    };
    virtual State state() const = 0;
    /** 0 to 1 while Scanning. */
    virtual double progress() const = 0;

    /** Scans every EQ and track at once. Does nothing while Scanning or while problem() is not empty. Live sound stops
     *  until it ends; it ends itself, without a new result, before any edit, transport action or project change. */
    virtual void start() = 0;
    /** The live engine is itself again when this returns. An older result stays. */
    virtual void cancel() = 0;
    /** Why start() is refused right now, a plain sentence for the button's tooltip; empty when it is not. */
    virtual juce::String problem() const = 0;
    /** What to say beside the result ("Solo is on: only soloed tracks were scanned"), or empty. */
    virtual juce::String note() const = 0;

    // ---- The latest finished scan. EQs and strips are named by their node uuids ----
    /** False for an EQ added after the scan, and before the first one. */
    virtual bool scannedEq(const juce::String& eqUuid) const = 0;
    /** The EQ was scanned and its own channel made no sound anywhere in the song. */
    virtual bool wasSilent(const juce::String& eqUuid) const = 0;
    /** In song order; asking again is cheap. Ask for single tracks only (CompareChannels::tracks), one strip each. */
    virtual std::vector<synth::ClashPlace> placesFor(const juce::String& eqUuid,
                                                     const juce::String& stripUuid) const = 0;
    /** The tempo and bars the places were counted in; null before the first scan. */
    virtual const synth::TempoMapData* scannedMap() const = 0;
    /** Where the scanned song ends; 0 before the first scan. */
    virtual double scannedEndBeat() const = 0;

    // ---- Going to a place ----
    /** Loops the place's bars and moves the playhead to their start; playback neither starts nor stops. */
    virtual void goTo(const synth::ClashPlace& place) = 0;
    /** goTo() went there last and its loop is still set. */
    virtual bool isAt(const synth::ClashPlace& place) const = 0;
    /** For a playhead in the window; it stands still while Scanning. */
    virtual double playheadBeat() const = 0;

    // ---- For the app ----
    /** Another project is about to load: cancels, and forgets the result. */
    virtual void closeForAnotherProject() = 0;
    /** The app's timer tick: broadcasts when an answer has changed since the last one. */
    virtual void refresh() {}
};

} // namespace synth::ui
