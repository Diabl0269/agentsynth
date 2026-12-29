#include "ClipNoteEvents.h"
#include "Timeline/DrumCellGrid.h"
#include "Timeline/GrooveMath.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace synth {

namespace {

using groove::kHumaniseTimingSteps;
using groove::kHumaniseVelocity;
using groove::swingDelayBeats;
using groove::unitFromHash;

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
void appendOccurrence(std::vector<ClipNoteEvent>& out, const ClipGrid& grid, const MidiNote& note,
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
    ClipNoteEvent hit;
    hit.noteId = note.id.value;
    hit.repetition = repetition;
    hit.drawnStart = occurrenceStart;
    hit.swing = swing.amount;
    hit.offBeatCell =
        swing.cells.isOffBeat(occurrenceStart) ? swing.cells.length(swing.cells.cellOf(occurrenceStart)) : 0.0;
    auto& event = hit.event;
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
            auto graceHit = hit;
            auto& grace = graceHit.event;
            grace.velocity = std::max(1, static_cast<int>(std::lround(0.6 * velocity)));
            grace.startBeat = clip.startBeat + start - lead;
            grace.endBeat = std::min(grace.startBeat + std::min(note.lengthBeats, lead), clipEnd);
            out.push_back(graceHit);
        }
    }
    for (int j = 0; j < repeats; ++j) {
        const double hitStart = start + static_cast<double>(j) * slot;
        if (hitStart >= clip.lengthBeats)
            break;
        event.startBeat = clip.startBeat + hitStart;
        event.endBeat = std::min(event.startBeat + hitLength, clipEnd);
        out.push_back(hit);
    }
}

// One note of a clip with a per-drum length shorter than the clip: only the cells inside the length play, and the
// pattern repeats every length across the clip. Where cells start again at bar lines a repeat is still that many cells
// on, and one that lands in a cell too short to hold it is dropped.
void appendRowRepeats(std::vector<ClipNoteEvent>& out, ClipGrid& grid, const MidiNote& note, const Clip::DrumRow& row,
                      const Swing& swing) {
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

} // namespace

bool noteEventLess(const TimelineSnapshot::NoteEvent& a, const TimelineSnapshot::NoteEvent& b) noexcept {
    return a.startBeat < b.startBeat;
}

std::vector<ClipNoteEvent> clipNoteEvents(const Clip& clip, double beatsPerBar, int linkIndex,
                                          const TempoMapData* meter) {
    std::vector<ClipNoteEvent> out;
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
    std::stable_sort(out.begin(), out.end(),
                     [](const ClipNoteEvent& a, const ClipNoteEvent& b) { return noteEventLess(a.event, b.event); });
    return out;
}

void appendClipNotes(std::vector<TimelineSnapshot::NoteEvent>& out, const Clip& clip, double beatsPerBar, int linkIndex,
                     const TempoMapData* meter) {
    const auto events = clipNoteEvents(clip, beatsPerBar, linkIndex, meter);
    for (const auto& hit : events)
        out.push_back(hit.event);
}

} // namespace synth
