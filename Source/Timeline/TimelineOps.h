#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <array>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

class AppUndoManager; // Source/AppUndoManager.h — global namespace, like every other user of it.

namespace synth {

class TempoMapData; // Transport/TempoMap.h

struct MacroFace;
struct MacroFaceHeader;

namespace planplace {
enum class Effect; // defined in AI/SongSteps/SongSteps.h, as StepKind is
}
namespace songsteps {
enum class StepKind;
}

/** One change a timelineOps op makes, as the edit plan card lists it: a bold subject and a muted detail. */
struct TimelineEffect {
    planplace::Effect effect{}; // added
    songsteps::StepKind kind{};
    juce::String part;
    juce::String detail; // names places in bars, never beats
    int op = -1;         // the op's index in the envelope it came from
};

/** @brief Outcome of validating or applying a timeline-ops envelope. */
struct TimelineOpsResult {
    /** False means NOTHING was applied — validation is all-or-nothing (see TimelineOps). */
    bool ok = true;
    /** On failure, the first problem found, naming the op that carries it ("timelineOps[2]
     *  (placeClips): …") so it can be handed straight back to a model as the correction to make.
     *  On success, a short statement of what happened. */
    juce::String message;
    /** The human-readable summary of what the batch DOES, for the chat card's preview — populated
     *  on success by both validate() and apply(), empty on failure. Deterministic: the same
     *  envelope against the same doc always produces the same string. */
    juce::String previewText;
    std::vector<TimelineEffect> effects = {}; // one per op, in op order; empty on failure
};

/** One validated effect insert of an `addInstrumentTrack` op: a factory type and its params object. */
struct InstrumentTrackInsert {
    juce::String type;
    juce::var params; // an object, or void for none
    juce::var state;  // an object, or void for none; Filter only (its Custom shapes), applied untrusted
};

/** The uuid of every node an `addInstrumentTrack` build created that an op can address. */
struct InstrumentTrackBuildResult {
    juce::String trackInUuid;
    juce::String instrumentUuid;
    std::vector<juce::String> insertUuids; // one per insert, in op order
    juce::String envelopeUuid;             // the track's own ADSR; empty for a Sampler (it has none)
    bool substitutedSampler = false;       // a pack Sampler was built in place of the planned stand-in
    juce::String defaultFilterUuid;        // the bypassed Filter an Oscillator or Wavetable track gets; empty if none
};

/** What the app supplies so a batch can build graph-side tracks. */
struct TimelineOpsHost {
    virtual ~TimelineOpsHost() = default;
    /** Builds a bound instrument track like the "Add Track -> Instrument" menu, inside the batch's transaction;
     * nullopt = nothing left behind. `envelopeParams` (an object or void) is applied to the built ADSR,
     * `instrumentParams` to the instrument. */
    virtual std::optional<InstrumentTrackBuildResult>
    addInstrumentTrack(const juce::String& name, const juce::String& instrumentType, bool poly,
                       const std::vector<InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                       const juce::var& instrumentParams) = 0;
    /** As addInstrumentTrack, for an op that named a core pack `sound` (one of the CoreSounds.h ids, whose stand-in is
     * `instrumentType`). The default ignores the sound and builds the stand-in. */
    virtual std::optional<InstrumentTrackBuildResult>
    addInstrumentTrackWithSound(const juce::String& name, const juce::String& instrumentType, bool poly,
                                const std::vector<InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                                const juce::var& instrumentParams, const juce::String& sound) {
        juce::ignoreUnused(sound);
        return addInstrumentTrack(name, instrumentType, poly, inserts, envelopeParams, instrumentParams);
    }
    /** Runs `mutation` as ONE undo step over graph, timeline and macros; returns the pushed flag. */
    virtual bool recordBatch(const std::function<void()>& mutation) = 0;
    /** The live doc an edit plan applies to inside recordBatch; null (the default) = cannot apply one. */
    virtual TimelineDoc* editableTimelineDoc() { return nullptr; }
    /** Called inside recordBatch once an edit plan has applied, with every node the plan created (creation order):
     * gives the ones with no position a spot beside what they connect to. The default places nothing. */
    virtual void placeNewModules(const std::vector<juce::AudioProcessorGraph::NodeID>& created) {
        juce::ignoreUnused(created);
    }
    /** True if this host can group an edit plan's new modules into a custom module; a plan with a "module" request
     *  is refused without one. */
    virtual bool canBuildCustomModules() const { return false; }
    /** Inside recordBatch, after placeNewModules: groups `memberUuids` (fresh, already-validated nodes) into one folded
     *  macro named `name` wearing `face`, with no undo record of its own. False = nothing was changed. */
    virtual bool buildCustomModule(const juce::String& name, const std::vector<juce::String>& memberUuids,
                                   const MacroFace& face) {
        juce::ignoreUnused(name, memberUuids, face);
        return false;
    }
    /** Inside recordBatch: puts `face` on the folded card of macro `macroId`, or with an empty id first groups the live
     *  nodes `memberUuids` into a macro named `name`. Already validated; changes nothing that is heard. False = nothing
     *  was changed. Offered by a host that canBuildCustomModules(). */
    virtual bool applyQuickControls(const juce::String& macroId, const juce::String& name,
                                    const std::vector<juce::String>& memberUuids, const MacroFace& face) {
        juce::ignoreUnused(macroId, name, memberUuids, face);
        return false;
    }
    /** Inside recordBatch: sets the header of a custom module's card: macro `macroId`, or with an empty id the macro
     *  that holds the first of `memberUuids`. False = nothing was changed. Offered by a host that
     *  canBuildCustomModules(). */
    virtual bool applyMacroHeader(const juce::String& macroId, const std::vector<juce::String>& memberUuids,
                                  const MacroFaceHeader& header) {
        juce::ignoreUnused(macroId, memberUuids, header);
        return false;
    }
    /** True if this host can make a second track with the sound of one that is there (duplicateTrackSound). */
    virtual bool canDuplicateTracks() const { return false; }
    /** Inside recordBatch, before a plan runs: a copy of `source` named `name` right below it, with its modules and
     *  automation, no clips, not muted. The app's own step for a "New track" choice, never an operation a plan can
     * name. False = nothing was added. */
    virtual bool duplicateTrackSound(TrackId source, const juce::String& name) {
        juce::ignoreUnused(source, name);
        return false;
    }
    /** Inside recordBatch after a batch applied: files each new lane under the track that plays its module. */
    virtual void assignLanesToOwners() {}
    virtual void noteAppliedGraph(const juce::var& graph) { juce::ignoreUnused(graph); }
    /** True if this host can change the project tempo; a `setTempo` op is rejected without one. */
    virtual bool canSetTempo() const { return false; }
    /** Sets the project tempo (BPM, already range-checked) inside recordBatch, so the same undo step reverts it.
     * Called only while applying, never while validating. False = the tempo was not changed. */
    virtual bool setTempo(double bpm) {
        juce::ignoreUnused(bpm);
        return false;
    }
    /** The macro set as JSON (MacroSet::toVar), for a card's Undo to snapshot; void (the default) = this host has none.
     */
    virtual juce::var macroSnapshot() const { return {}; }
    /** Puts a macroSnapshot() back, inside recordBatch. False (the default) = nothing was restored. */
    virtual bool restoreMacros(const juce::var& snapshot) {
        juce::ignoreUnused(snapshot);
        return false;
    }
    /** The song's bar lines, for the bar numbers a preview names. Null = 4/4. */
    virtual const TempoMapData* tempoMap() const { return nullptr; }
    /** Sets or clears the song key inside recordBatch (a card's Undo puts back "no key" too). False = unchanged. */
    virtual bool restoreSongKey(const std::optional<MusicalScale>& key) { return key.has_value() && setSongKey(*key); }
    /** True if this host can change the song key; a `setSongKey` op is rejected without one. */
    virtual bool canSetSongKey() const { return false; }
    /** Sets the song key (already checked: a root and one of the key scales) inside recordBatch, so the same undo step
     * reverts it. Called only while applying, never while validating. False = the key was not changed. */
    virtual bool setSongKey(const MusicalScale& key) {
        juce::ignoreUnused(key);
        return false;
    }
};

/**
 * @brief The app-side timeline tools: discrete, validated, previewable operations a model
 *        may ask for (addTrack, addInstrumentTrack, placeClips, writeLane, placeMidiClip, setTempo, setSongKey,
 * addMarker, makeSection, placeSection, clearRange), applied as ONE undo step.
 *
 * A **sibling** of a patch suggestion, never nested inside one — `"timelineOps"` is a distinct
 * envelope key from `"timeline"`, so a response may legitimately carry both side by side. Trust
 * posture is identical to a patch card: validate (untrusted) -> preview -> the user explicitly
 * clicks Apply -> apply. Nothing here is ever applied because a model asked for it.
 *
 * See TimelineOps.cpp's protocol notes (top of the file, inside `namespace synth`) for the full
 * writeup: the two-door trust boundary shared with patch suggestions, why the grammar deliberately
 * omits certain fields, and why the per-op checks reuse `TimelineValidator`'s rather than restate
 * them. Any invalid op rejects the whole envelope untouched — see `apply()`'s `@return` below.
 */
struct TimelineOps {
    /** Ops in one envelope. Bounds the batch itself, the way `kMaxTotalNotesUntrusted` bounds the
     *  whole payload rather than any one container. A single tool call has no business asking for
     *  more edits than this in one go. */
    static constexpr int kMaxOps = 64;

    /** Longest track/clip name an op may supply. Keeps `previewText` — which is rendered into a
     *  chat card — bounded by the grammar rather than by the sender's restraint. */
    static constexpr int kMaxNameChars = 128;

    /** Largest `"midBase64"` STRING a `placeMidiClip` op may supply, checked against the
     *  still-encoded string BEFORE decoding — cheap enough (a length check) to reject an oversized
     *  blob without ever allocating a buffer for it. 256 KiB of base64 is already a generously large
     *  MIDI file; a bigger one is not a note surface any more. */
    static constexpr int kMaxMidBlobBytes = 262144;

    /** Most effect inserts one `addInstrumentTrack` op may ask for. */
    static constexpr int kMaxInstrumentInserts = 8;

    /** The instrument types `addInstrumentTrack` accepts -- the "Add Track -> Instrument" menu's own. */
    static const std::array<const char*, 7> kAuthorableInstrumentTypes;

    /** True for Sampler, Drum Kit, Pluck and Mallet: no ADSR/VCA is built for it, and no poly mode. */
    static bool instrumentOwnsItsEnvelope(const juce::String& instrument);

    static bool instrumentSupportsPolyTrack(const juce::String& instrument);

    /**
     * @brief True if `payload` carries a `"timelineOps"` key at all.
     *
     * See TimelineOps.cpp for why this is keyed on presence rather than well-formedness.
     */
    static bool carriesOps(const juce::var& payload);

    /**
     * @brief Validates the envelope WITHOUT applying it — the preview step.
     *
     * Mutates nothing: not `doc`, not `graph`, not `envelope`. On success `previewText` summarises
     * what an apply would do ("Adds midi track \"Bass\"; places 1 clip (8 notes) at 0-4 on
     * \"Bass\"; writes 12 points to Filter cutoff over beats 0-16").
     *
     * @param doc   the live document; read for cap headroom and for resolving `placeClips` targets.
     * @param graph the LIVE graph — a `writeLane` op's `(nodeUuid, paramId)` must resolve against
     *              it, and the resolved parameter's real range is what bounds the values.
     */
    /** @param host null fails any `addInstrumentTrack`, `setTempo` or `setSongKey` op; only its presence (and
     * canSetTempo/canSetSongKey) is read here. */
    static TimelineOpsResult validate(const juce::var& envelope, const TimelineDoc& doc,
                                      const juce::AudioProcessorGraph& graph, const TimelineOpsHost* host = nullptr);

    /**
     * @brief Validates again, then applies the WHOLE batch as ONE undo step.
     *
     * Wrapped in one `AppUndoManager::recordTimelineChange`, or `host->recordBatch` (graph +
     * timeline + macros) when it carries an `addInstrumentTrack` or `setTempo` op: one Cmd+Z reverts all of it.
     *
     * See TimelineOps.cpp for per-op behaviour (addTrack/placeClips/writeLane/placeMidiClip),
     * documented beside each op's own implementation there.
     *
     * @return `ok == false` with the doc completely untouched if anything about the envelope is
     *         invalid. `ok == true` when the batch applied; `message` says whether an undo step was
     *         pushed (a batch that asks for exactly the state already in place changes nothing and
     *         correctly leaves no undo entry).
     */
    static TimelineOpsResult apply(const juce::var& envelope, TimelineDoc& doc, const juce::AudioProcessorGraph& graph,
                                   AppUndoManager& undo, TimelineOpsHost* host = nullptr);

    /** Runs an already-validated batch inside the CALLER's open transaction; on failure the caller restores `doc`. */
    static TimelineOpsResult applyInsideTransaction(const juce::var& envelope, TimelineDoc& doc,
                                                    const juce::AudioProcessorGraph& graph, TimelineOpsHost* host);
};

} // namespace synth
