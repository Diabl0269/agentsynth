#include "TimelineSnapshot.h"
#include "AudioClipEdgeDeclick.h"
#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/ControllerLanes.h"
#include "Timeline/DrumCellGrid.h"
#include "Timeline/GrooveMath.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TrackFolders.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace synth {

namespace {

using groove::kHumaniseTimingSteps;
using groove::kHumaniseVelocity;
using groove::swingDelayBeats;
using groove::unitFromHash;

// Copies at most `capacity - 1` bytes and always NUL-terminates. Truncation is by BYTE, not by
// codepoint — the fields this is used for (node uuids, param ids, bundle-relative asset paths) are
// ASCII by construction, and the audio thread only ever strcmps the result against another such
// copy (or hands it to the streamer's message-thread resolver).
void copyFixedString(char* dest, const juce::String& source, std::size_t capacity) noexcept {
    const auto* utf8 = source.toRawUTF8();
    const auto length = std::strlen(utf8);
    const auto copied = std::min<std::size_t>(length, capacity - 1);
    std::memcpy(dest, utf8, copied);
    std::memset(dest + copied, 0, capacity - copied);
}

void copyFixedString(char* dest, const juce::String& source) noexcept {
    copyFixedString(dest, source, (std::size_t)TimelineSnapshot::kMaxStringBytes);
}

bool noteEventLess(const TimelineSnapshot::NoteEvent& a, const TimelineSnapshot::NoteEvent& b) noexcept {
    return a.startBeat < b.startBeat;
}

// dB -> linear, with juce::Decibels' own -100 dB floor (anything at or below it is exactly silent).
// Spelled out here rather than pulled from juce_audio_basics so this translation unit keeps its
// juce_core-only dependency, and so the floor is visible at the one place it is applied.
float gainFromDecibels(double gainDb) noexcept {
    if (!std::isfinite(gainDb) || gainDb <= -100.0)
        return 0.0f;
    return (float)std::pow(10.0, gainDb * 0.05);
}

constexpr double kEps = 1.0e-6;
constexpr double kFlamLeadSteps = 0.15; // the grace hit sits this far (in steps) before the hit

// Everything the expansion of one clip's notes shares.
struct ClipGrid {
    const Clip& clip;
    double bar;
    int linkIndex; // this clip's place among the track's clips of its link group
    const TempoMapData* meter;
    std::map<double, DrumCellGrid> cellsByStep; // built once per step size a setting uses

    // One step of the grid a setting was written on. The clip's own grid is a view and is read only for a setting that
    // carries none, so changing it never moves a hit.
    double stepOf(const OwnStep& own) const noexcept { return own.isSet() ? own.beats(bar) : clip.stepBeats(bar); }

    // The cells that setting counts in; the reference stays good for the life of this object.
    const DrumCellGrid& cellsOf(const OwnStep& own) {
        const double step = stepOf(own);
        const auto found = cellsByStep.find(step);
        return found != cellsByStep.end()
                   ? found->second
                   : cellsByStep.emplace(step, DrumCellGrid(clip.startBeat, clip.lengthBeats, step, meter))
                         .first->second;
    }
};

struct Swing {
    double amount;
    const DrumCellGrid& cells;
};

const Clip::DrumRow* findDrumRow(const Clip& clip, int pitch) noexcept {
    for (const auto& row : clip.drumRows)
        if (row.pitch == pitch)
            return &row;
    return nullptr;
}

// The events of one occurrence of a note: its hit (or `repeat` hits spread over a step) and an optional grace hit.
// `occurrenceStart` is clip-relative and before swing, nudge and humanise.
void appendOccurrence(std::vector<TimelineSnapshot::NoteEvent>& out, const ClipGrid& grid, const MidiNote& note,
                      double occurrenceStart, int repetition, const Swing& swing, int cycle, int cyclesPerPass) {
    const Clip& clip = grid.clip;
    const std::uint64_t hash =
        TimelineSnapshot::mixHash(static_cast<std::uint64_t>(note.id.value), static_cast<std::uint64_t>(repetition));
    double start = occurrenceStart + swingDelayBeats(swing.amount, occurrenceStart, swing.cells, clip.lengthBeats) +
                   note.nudge * grid.stepOf(note.nudgeStep);
    int velocity = note.velocity;
    if (clip.humanise > 0.0) {
        start += unitFromHash(hash, 0) * kHumaniseTimingSteps * clip.humanise * grid.stepOf(clip.humaniseStep);
        velocity = std::clamp(
            velocity + static_cast<int>(std::lround(unitFromHash(hash, 24) * kHumaniseVelocity * clip.humanise)), 1,
            127);
    }
    start = std::max(0.0, start);
    if (start >= clip.lengthBeats)
        return;

    const double clipEnd = clip.startBeat + clip.lengthBeats;
    TimelineSnapshot::NoteEvent event;
    event.pitch = note.pitch;
    event.velocity = velocity;
    event.channel = note.channel;
    event.rollSeed = static_cast<std::uint32_t>(hash);
    event.chance = static_cast<std::uint8_t>(note.chance);
    event.condHit = static_cast<std::uint8_t>(note.condHit);
    event.condOf = static_cast<std::uint8_t>(note.condOf);
    event.cycle = cycle + grid.linkIndex * cyclesPerPass;
    event.cyclesPerPass = cyclesPerPass;

    const int repeats = std::max(1, note.repeat);
    const double repeatStep = grid.stepOf(note.repeatStep);
    const double slot = repeatStep / static_cast<double>(repeats);
    const double hitLength = repeats > 1 ? std::min(note.lengthBeats, slot) : note.lengthBeats;
    if (note.flam) {
        const double lead = kFlamLeadSteps * repeatStep;
        if (start - lead >= 0.0) {
            auto grace = event;
            grace.velocity = std::max(1, static_cast<int>(std::lround(0.6 * velocity)));
            grace.startBeat = clip.startBeat + start - lead;
            grace.endBeat = std::min(grace.startBeat + std::min(note.lengthBeats, lead), clipEnd);
            out.push_back(grace);
        }
    }
    for (int j = 0; j < repeats; ++j) {
        const double hitStart = start + static_cast<double>(j) * slot;
        if (hitStart >= clip.lengthBeats)
            break;
        event.startBeat = clip.startBeat + hitStart;
        event.endBeat = std::min(event.startBeat + hitLength, clipEnd);
        out.push_back(event);
    }
}

// One note of a clip with a per-drum length shorter than the clip: only the cells inside the length play, and the
// pattern repeats every length across the clip. Where cells start again at bar lines a repeat is still that many cells
// on, and one that lands in a cell too short to hold it is dropped.
void appendRowRepeats(std::vector<TimelineSnapshot::NoteEvent>& out, ClipGrid& grid, const MidiNote& note,
                      const Clip::DrumRow& row, const Swing& swing) {
    const auto& cells = grid.cellsOf(row.lengthStep);
    const int source = cells.cellOf(note.startBeat);
    if (source >= row.lengthSteps)
        return; // stored past the drum's length: kept in the clip, never played
    const int cyclesPerPass = std::max(1, (cells.count() + row.lengthSteps - 1) / row.lengthSteps);
    for (int r = 0; source + r * row.lengthSteps < cells.count(); ++r) {
        const auto occurrence = cells.moved(note.startBeat, r * row.lengthSteps);
        if (occurrence && *occurrence < grid.clip.lengthBeats)
            appendOccurrence(out, grid, note, *occurrence, r, swing, r, cyclesPerPass);
    }
}

// One controller's run across a track's clips (sorted by start): a later clip takes over from an earlier one, and the
// jump between two clips is a Hold, never a ramp towards a clip that has not started.
std::vector<CcPoint> trackControllerRun(const Track& track, int controller) {
    std::vector<CcPoint> run;
    const int hold = static_cast<int>(BreakpointCurve::Hold);
    for (const auto& clip : track.clips) {
        const auto* lane = clip.muted ? nullptr : findCcLane(clip.ccLanes, controller);
        if (lane == nullptr)
            continue;
        auto points = ccBefore({*lane}, clip.lengthBeats).front().points;
        if (points.front().beat > 0.0)
            points.insert(points.begin(), {0.0, points.front().value, 0.0f, hold});
        points.back().curve = hold;
        while (!run.empty() && run.back().beat >= clip.startBeat)
            run.pop_back();
        if (!run.empty())
            run.back().curve = hold;
        for (auto p : points) {
            p.beat += clip.startBeat;
            run.push_back(p);
        }
    }
    return run;
}

void appendTrackControllers(TimelineSnapshot& snapshot, const Track& track, TimelineSnapshot::TrackInfo& info) {
    info.firstCcLane = static_cast<int>(snapshot.ccLanes.size());
    if (track.kind == TrackKind::Midi) {
        std::set<int> controllers;
        for (const auto& clip : track.clips)
            for (const auto& lane : clip.ccLanes)
                controllers.insert(lane.controller);
        for (const int controller : controllers) {
            const auto run = trackControllerRun(track, controller);
            if (run.empty())
                continue;
            snapshot.ccLanes.push_back(
                {controller, static_cast<int>(snapshot.ccPoints.size()), static_cast<int>(run.size())});
            for (const auto& p : run)
                snapshot.ccPoints.push_back({p.beat, p.value, p.tension, p.curve});
        }
    }
    info.numCcLanes = static_cast<int>(snapshot.ccLanes.size()) - info.firstCcLane;
}

// Flattens one clip's notes onto the end of `out`, applying the clip's mute, solo, swing and per-hit drum settings
// (see TimelineSnapshot::notePlays). The run is stable-sorted by start afterwards: swing, nudge, repeats, flams and
// repeated drum patterns all move events out of the stored order.
void appendClipNotes(std::vector<TimelineSnapshot::NoteEvent>& out, const Clip& clip, double beatsPerBar, int linkIndex,
                     const TempoMapData* meter) {
    const auto runStart = out.size();
    const auto& mutedPitches = clip.mutedPitches;
    const auto& soloPitches = clip.soloPitches;
    const double bar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    ClipGrid grid{clip, bar, linkIndex, meter, {}};
    // A condition counts bars of the clip, or the song's own bars where their length changes inside it.
    const auto& swingCells = grid.cellsOf(clip.swingStep);
    const bool songBars = swingCells.restartsAtBars();
    const int barCycles = songBars ? static_cast<int>(swingCells.bars().size())
                                   : std::max(1, static_cast<int>(std::ceil(clip.lengthBeats / bar - kEps)));

    for (const auto& note : clip.notes) {
        // Notes are sorted by (startBeat, pitch), so the first one at or past the clip
        // end means every remaining note is too.
        if (note.startBeat >= clip.lengthBeats)
            break;
        // A muted note is skipped, never emitted silent: dropping it keeps the run
        // free of events no consumer would know to ignore. `continue`, not `break` --
        // mute is not part of the sort key, so a muted note says nothing about the
        // ones after it.
        if (note.muted)
            continue;
        // Drum-machine mute/solo is applied here and never written onto the note, so
        // un-muting a row restores exactly the notes that were there.
        if (std::binary_search(mutedPitches.begin(), mutedPitches.end(), note.pitch))
            continue;
        if (!soloPitches.empty() && !std::binary_search(soloPitches.begin(), soloPitches.end(), note.pitch))
            continue;

        const auto* row = findDrumRow(clip, note.pitch);
        const Swing swing = (row != nullptr && row->swing >= 0.0) ? Swing{row->swing, grid.cellsOf(row->swingStep)}
                                                                  : Swing{clip.swing, swingCells};
        if (row != nullptr && row->lengthSteps > 0 &&
            grid.cellsOf(row->lengthStep).start(row->lengthSteps) < clip.lengthBeats - kEps)
            appendRowRepeats(out, grid, note, *row, swing);
        else
            appendOccurrence(out, grid, note, note.startBeat, 0, swing,
                             songBars ? swingCells.barOf(note.startBeat)
                                      : static_cast<int>(std::floor(note.startBeat / bar + kEps)),
                             barCycles);
    }
    std::stable_sort(out.begin() + static_cast<std::ptrdiff_t>(runStart), out.end(), noteEventLess);
}

// The clip's place among the track's clips of the same non-zero link group (in clip order, muted ones counted), so
// linked copies of one pattern continue each other's condition cycle.
int linkIndexOf(const Track& track, std::size_t clipIndex) noexcept {
    const auto group = track.clips[clipIndex].linkGroup;
    if (group == 0)
        return 0;
    int index = 0;
    for (std::size_t i = 0; i < clipIndex; ++i)
        if (track.clips[i].linkGroup == group)
            ++index;
    return index;
}
// A frozen track's rendered copy as one more Audio entry, bound to the channel strip it plays into (the strip's own
// player finds it by that uuid, docs/timeline/freeze.md). It carries the track's folded mute and solo, so folder mute,
// solo elsewhere and the track's own M/S silence it exactly as they silence the live chain. The track's own entry stays
// as it is: when the engine cannot use the file it keeps the chain running, and the track plays live.
void appendFrozenPlayer(TimelineSnapshot& snapshot, const Track& track, const TimelineSnapshot::TrackInfo& source) {
    TimelineSnapshot::TrackInfo player;
    player.trackId = -track.id.value;
    player.kind = static_cast<int>(TrackKind::Audio);
    player.muted = source.muted;
    player.soloed = source.soloed;
    copyFixedString(player.bindingUuid, track.freeze.stripUuid);
    player.firstAudioClip = static_cast<int>(snapshot.audioClips.size());
    if (track.freeze.assetRef.getNumBytesAsUTF8() < (std::size_t)TimelineSnapshot::kMaxAssetRefBytes) {
        TimelineSnapshot::AudioClipInfo clip;
        clip.clipId = frozenPlayerClipId(track.id.value);
        clip.startBeat = track.freeze.startBeat;
        clip.lengthBeats = track.freeze.lengthBeats;
        copyFixedString(clip.assetRef, track.freeze.assetRef, (std::size_t)TimelineSnapshot::kMaxAssetRefBytes);
        clip.sourceBpm = track.freeze.bpm;
        snapshot.audioClips.push_back(clip);
    }
    player.numAudioClips = static_cast<int>(snapshot.audioClips.size()) - player.firstAudioClip;
    player.firstNote = static_cast<int>(snapshot.notes.size());
    player.firstLane = static_cast<int>(snapshot.lanes.size());
    snapshot.tracks.push_back(player);
}

} // namespace

std::atomic<int>& TimelineSnapshot::liveInstanceCount() noexcept {
    static std::atomic<int> count{0};
    return count;
}

TimelineSnapshot::TimelineSnapshot() { liveInstanceCount().fetch_add(1, std::memory_order_relaxed); }

TimelineSnapshot::~TimelineSnapshot() { liveInstanceCount().fetch_sub(1, std::memory_order_relaxed); }

std::unique_ptr<TimelineSnapshot> TimelineSnapshot::buildFrom(const TimelineDoc& doc, double beatsPerBar,
                                                              const InputStatusProvider& inputStatus,
                                                              const TempoMapData* meter) {
    auto snapshot = std::make_unique<TimelineSnapshot>();
    snapshot->revision = doc.getRevision();

    const auto& docTracks = doc.getTracks();
    snapshot->tracks.reserve(docTracks.size());

    for (const auto& track : docTracks) {
        // A folder row plays nothing: its mute and solo reach the members here (docs/timeline/track-folders.md).
        if (track.kind == TrackKind::Folder)
            continue;
        TrackInfo info;
        info.trackId = track.id.value;
        info.kind = static_cast<int>(track.kind);
        info.muted = isMutedWithFolder(doc, track);
        info.soloed = isSoloedWithFolder(doc, track);
        info.armed = track.armed;
        copyFixedString(info.bindingUuid, track.bindingUuid);
        if (track.kind == TrackKind::Audio) {
            info.monitorMode = static_cast<int>(track.monitorMode);
            if (track.audioInput.kind == AudioInputChoice::Kind::Device) {
                info.inputFirstChannel = track.audioInput.firstChannel;
                info.inputNumChannels = track.audioInput.numChannels;
                info.inputDeviceHash = track.audioInput.deviceName.hashCode();
                if (track.audioInput.inputName.isNotEmpty() && inputStatus) {
                    // Found by name on whatever is open, so the device it was picked on does not matter.
                    const auto resolved = resolveAudioInput(track.audioInput, inputStatus());
                    info.inputFirstChannel = resolved.firstChannel;
                    info.inputNumChannels = resolved.nameMissing ? 0 : resolved.numChannels;
                    info.inputDeviceHash = 0;
                }
            }
        }

        // Audio tracks render now (TimelineAudioSourceModule), so a soloed one is part of the
        // same document-wide predicate a soloed MIDI track is — solo would otherwise mean "solo,
        // except audio", which is not what any DAW's solo button does. Automation tracks stay out:
        // nothing plays them.
        if ((track.kind == TrackKind::Midi || track.kind == TrackKind::Audio) && info.soloed)
            snapshot->anySoloed = true;

        // -- notes: flatten every clip into one sorted run -----------------------
        // MIDI tracks only. One Clip type covers both kinds in the doc, so the track's kind
        // is what decides which half of a clip is flattened; a note left on an audio track is inert
        // rather than half-played, and the same clip's assetRef is inert on a MIDI track.
        info.firstNote = static_cast<int>(snapshot->notes.size());

        if (track.kind == TrackKind::Midi) {
            for (std::size_t clipIndex = 0; clipIndex < track.clips.size(); ++clipIndex) {
                const auto& clip = track.clips[clipIndex];
                // A muted clip is excluded whole, before anything else is looked at — see the
                // flatten policy on TimelineSnapshot.
                if (clip.muted)
                    continue;

                const auto runStart = snapshot->notes.size();
                appendClipNotes(snapshot->notes, clip, beatsPerBar, linkIndexOf(track, clipIndex), meter);

                // Each clip contributes an already-sorted run (its notes are sorted and shifted by
                // one constant), so folding it into the track's run is a stable merge, never a sort.
                // Clips may overlap, which is why concatenation would not be enough.
                const auto trackStart = static_cast<std::size_t>(info.firstNote);
                if (runStart > trackStart && snapshot->notes.size() > runStart)
                    std::inplace_merge(snapshot->notes.begin() + static_cast<std::ptrdiff_t>(trackStart),
                                       snapshot->notes.begin() + static_cast<std::ptrdiff_t>(runStart),
                                       snapshot->notes.end(), noteEventLess);
            }
        }

        info.numNotes = static_cast<int>(snapshot->notes.size()) - info.firstNote;
        appendTrackControllers(*snapshot, track, info);

        // -- audio clips -----------------------------------------------------------
        // Audio tracks only, and no merge step: the doc keeps a track's clips sorted by
        // (startBeat, id) already, so copying them in order yields a run sorted by startBeat.
        // Overlapping clips are legal (they SUM at playback — see TimelineAudioSourceModule), which
        // is exactly why the sort key is the start alone and no clipping/truncation happens here.
        info.firstAudioClip = static_cast<int>(snapshot->audioClips.size());

        if (track.kind == TrackKind::Audio) {
            // A soloed take plays alone in place of its set's comp clips (docs/timeline/take-comping.md#the-lanes).
            for (const auto& clip : clipsAsPlayed(track)) {
                // Same exclusion as the note half: a muted clip gets no AudioClipInfo entry at
                // all, so the streamer never even assigns it a stream, let alone reads its file.
                if (clip.muted)
                    continue;

                AudioClipInfo clipInfo;
                clipInfo.clipId = clip.id.value;
                clipInfo.startBeat = clip.startBeat;
                clipInfo.lengthBeats = clip.lengthBeats;
                // Checked BEFORE copying: silently truncating an over-long assetRef would point
                // the streamer at a different, wrong path rather than merely failing to match, so
                // an over-long one is dropped instead — the clip becomes inert, same as an empty
                // assetRef on a MIDI clip.
                if (clip.assetRef.getNumBytesAsUTF8() < (std::size_t)kMaxAssetRefBytes)
                    copyFixedString(clipInfo.assetRef, clip.assetRef, (std::size_t)kMaxAssetRefBytes);
                // A drag's live values (TimelineDoc::setClipMixPreview) play in place of the stored ones, so the
                // drag is heard before its release commits them; the crossfade below then sees the previewed fades.
                const auto& preview = doc.getClipMixPreview();
                const bool previewed = preview.has_value() && preview->clip == clip.id;
                clipInfo.gainLinear = gainFromDecibels(previewed ? preview->gainDb : clip.gainDb);
                clipInfo.fadeInBeats = previewed ? preview->fadeInBeats : clip.fadeInBeats;
                clipInfo.fadeOutBeats = previewed ? preview->fadeOutBeats : clip.fadeOutBeats;
                clipInfo.fadeInCurve = previewed ? preview->fadeInCurve : clip.fadeInCurve;
                clipInfo.fadeOutCurve = previewed ? preview->fadeOutCurve : clip.fadeOutCurve;
                clipInfo.sourceStartSeconds = clip.sourceStartSeconds;
                clipInfo.sourceBpm = clip.sourceBpm;
                clipInfo.pitchSemitones = clip.pitchSemitones;
                snapshot->audioClips.push_back(clipInfo);
            }

            // Where two clips overlap partway, the later one fades in and the earlier one out over the overlap.
            // Only the played fades are raised; the doc's stay as the user set them.
            const auto runStart = snapshot->audioClips.begin() + info.firstAudioClip;
            std::vector<CrossfadeSpan> spans;
            std::vector<CrossfadeFades> own;
            for (auto it = runStart; it != snapshot->audioClips.end(); ++it) {
                spans.push_back({it->startBeat, it->lengthBeats, it->assetRef[0] != '\0'});
                own.push_back({it->fadeInBeats, it->fadeOutBeats, it->fadeInCurve, it->fadeOutCurve});
            }
            const auto effective = crossfadedFades(spans, own);
            for (std::size_t i = 0; i < effective.size(); ++i) {
                (runStart + (std::ptrdiff_t)i)->fadeInBeats = effective[i].fadeInBeats;
                (runStart + (std::ptrdiff_t)i)->fadeOutBeats = effective[i].fadeOutBeats;
                (runStart + (std::ptrdiff_t)i)->fadeInCurve = effective[i].fadeInCurve;
                (runStart + (std::ptrdiff_t)i)->fadeOutCurve = effective[i].fadeOutCurve;
            }
            // Edges that cut into a file get a few-ms ramp; the frozen player below is left alone on purpose.
            planClipEdges(snapshot->audioClips.data() + info.firstAudioClip,
                          static_cast<int>(snapshot->audioClips.size()) - info.firstAudioClip);
        }

        info.numAudioClips = static_cast<int>(snapshot->audioClips.size()) - info.firstAudioClip;

        // -- lanes ---------------------------------------------------------------
        info.firstLane = static_cast<int>(snapshot->lanes.size());

        for (const auto& lane : track.lanes) {
            LaneInfo laneInfo;
            laneInfo.laneId = lane.id.value;
            copyFixedString(laneInfo.nodeUuid, lane.nodeUuid);
            copyFixedString(laneInfo.paramId, lane.paramId);
            laneInfo.minValue = lane.range.minValue;
            laneInfo.maxValue = lane.range.maxValue;
            laneInfo.defaultValue = lane.range.defaultValue;
            laneInfo.recordMode = lane.recordMode;
            laneInfo.paramIndexHint = lane.paramIndexHint;

            laneInfo.firstPoint = static_cast<int>(snapshot->points.size());
            for (const auto& breakpoint : lane.points) {
                Point point;
                point.beat = breakpoint.beat;
                point.value = breakpoint.value;
                point.tension = breakpoint.tension;
                point.curve = breakpoint.curve;
                snapshot->points.push_back(point);
            }
            laneInfo.numPoints = static_cast<int>(snapshot->points.size()) - laneInfo.firstPoint;

            snapshot->lanes.push_back(laneInfo);
        }

        info.numLanes = static_cast<int>(snapshot->lanes.size()) - info.firstLane;

        snapshot->tracks.push_back(info);
        if (track.freeze.active())
            appendFrozenPlayer(*snapshot, track, info);
    }

    // Solo follows the input: a soloed Audio track recording "Another track" solos its source too, or the source's
    // clips would be suppressed and the take recorded silence (docs/timeline/tracks.md#the-input-row).
    for (const auto& track : docTracks) {
        if (track.kind != TrackKind::Audio || !isSoloedWithFolder(doc, track) ||
            track.audioInput.kind != AudioInputChoice::Kind::Track)
            continue;
        for (auto& info : snapshot->tracks)
            if (info.trackId == track.audioInput.sourceTrack.value)
                info.soloed = true;
    }

    return snapshot;
}

bool TimelineSnapshot::selfCheck() const noexcept {
    const auto noteCount = static_cast<int>(notes.size());
    const auto laneCount = static_cast<int>(lanes.size());
    const auto pointCount = static_cast<int>(points.size());
    const auto audioClipCount = static_cast<int>(audioClips.size());

    for (const auto& track : tracks) {
        if (track.firstNote < 0 || track.numNotes < 0 || track.firstNote + track.numNotes > noteCount)
            return false;
        if (track.firstLane < 0 || track.numLanes < 0 || track.firstLane + track.numLanes > laneCount)
            return false;
        if (track.firstAudioClip < 0 || track.numAudioClips < 0 ||
            track.firstAudioClip + track.numAudioClips > audioClipCount)
            return false;
        if (track.bindingUuid[kMaxStringBytes - 1] != '\0')
            return false;

        for (int i = track.firstNote + 1; i < track.firstNote + track.numNotes; ++i)
            if (notes[static_cast<std::size_t>(i)].startBeat < notes[static_cast<std::size_t>(i - 1)].startBeat)
                return false;

        for (int i = track.firstAudioClip; i < track.firstAudioClip + track.numAudioClips; ++i) {
            const auto& clip = audioClips[static_cast<std::size_t>(i)];
            if (clip.assetRef[kMaxAssetRefBytes - 1] != '\0')
                return false;
            if (i > track.firstAudioClip && clip.startBeat < audioClips[static_cast<std::size_t>(i - 1)].startBeat)
                return false;
        }
    }

    for (const auto& track : tracks)
        if (track.firstCcLane < 0 || track.numCcLanes < 0 ||
            track.firstCcLane + track.numCcLanes > static_cast<int>(ccLanes.size()))
            return false;
    for (const auto& lane : ccLanes) {
        if (lane.firstPoint < 0 || lane.numPoints <= 0 ||
            lane.firstPoint + lane.numPoints > static_cast<int>(ccPoints.size()))
            return false;
        for (int i = lane.firstPoint + 1; i < lane.firstPoint + lane.numPoints; ++i)
            if (ccPoints[static_cast<std::size_t>(i)].beat < ccPoints[static_cast<std::size_t>(i - 1)].beat)
                return false;
    }

    for (const auto& lane : lanes) {
        if (lane.firstPoint < 0 || lane.numPoints < 0 || lane.firstPoint + lane.numPoints > pointCount)
            return false;
        if (lane.nodeUuid[kMaxStringBytes - 1] != '\0' || lane.paramId[kMaxStringBytes - 1] != '\0')
            return false;

        for (int i = lane.firstPoint + 1; i < lane.firstPoint + lane.numPoints; ++i)
            if (points[static_cast<std::size_t>(i)].beat < points[static_cast<std::size_t>(i - 1)].beat)
                return false;
    }

    return true;
}

} // namespace synth
