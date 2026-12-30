#include "DrumCandidates.h"
#include "Modules/Envelope/NoteLength.h"
#include "Timeline/ClipNoteEvents.h"
#include "Timeline/DrumCellGrid.h"
#include "Timeline/GrooveMath.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <utility>

namespace synth {

namespace {

constexpr double kBeatEps = 1.0e-6;
constexpr double kAddedVelocityShare = 0.6; // of the drum's average loudness
constexpr double kAddedLengthShare = 0.5;   // of a step, so an added hit ends before a drawn one that follows
constexpr double kAddedStepShare = 0.5;     // of a drum's empty steps can fill up at 100% Density

struct Drum {
    std::vector<double> starts; // where it was drawn, in order, muted hits included
    double velocitySum = 0.0;
    int audible = 0;
    int channel = 1;
};

std::map<int, Drum> drumsOf(const Clip& clip) {
    std::map<int, Drum> drums;
    for (const auto& note : clip.notes) {
        if (note.startBeat >= clip.lengthBeats)
            continue;
        auto& drum = drums[note.pitch];
        drum.starts.push_back(note.startBeat);
        if (note.muted)
            continue;
        drum.velocitySum += note.velocity;
        drum.channel = note.channel;
        ++drum.audible;
    }
    return drums;
}

bool hasHitAt(const Drum& drum, double beat) noexcept {
    const auto near = std::lower_bound(drum.starts.begin(), drum.starts.end(), beat - kBeatEps);
    return near != drum.starts.end() && std::abs(*near - beat) < kBeatEps;
}

double addedScore(const Drum& drum, int pitch, double beat, double bar, double step) noexcept {
    const bool echoes = hasHitAt(drum, beat - bar) || hasHitAt(drum, beat + bar) || hasHitAt(drum, beat - bar * 0.5) ||
                        hasHitAt(drum, beat + bar * 0.5);
    return addedHitScore(std::fmod(beat, bar), bar, echoes, hasHitAt(drum, beat + step), drumHitKey(pitch, beat));
}

// How far the drum's own pattern reaches before it repeats.
double patternEnd(const Clip& clip, int pitch, double bar) {
    for (const auto& row : clip.drumRows)
        if (row.pitch == pitch && row.lengthSteps > 0) {
            const double step = row.lengthStep.isSet() ? row.lengthStep.beats(bar) : clip.stepBeats(bar);
            return std::min(clip.lengthBeats, row.lengthSteps * step);
        }
    return clip.lengthBeats;
}

// The likeliest empty steps of every drum as notes, so the clip's own swing, humanise, mute, solo and per-drum length
// reach them through the same expansion as the drawn hits.
std::vector<MidiNote> addedNotes(const Clip& clip, const std::map<int, Drum>& drums, double bar, double step,
                                 const TempoMapData* meter) {
    std::vector<MidiNote> notes;
    const DrumCellGrid cells(clip.startBeat, clip.lengthBeats, step, meter);
    for (const auto& [pitch, drum] : drums) {
        if (drum.audible == 0)
            continue;
        std::set<int> taken;
        for (const double start : drum.starts)
            taken.insert(cells.cellOf(start));
        std::vector<std::pair<double, double>> empty; // score, beat
        const double end = patternEnd(clip, pitch, bar);
        for (int cell = 0; cell < cells.count() && cells.start(cell) < end - kBeatEps; ++cell)
            if (taken.count(cell) == 0)
                empty.emplace_back(addedScore(drum, pitch, cells.start(cell), bar, step), cells.start(cell));
        std::sort(empty.begin(), empty.end(), std::greater<>());
        empty.resize(static_cast<std::size_t>(std::ceil(kAddedStepShare * static_cast<double>(empty.size()))));
        for (const auto& [score, beat] : empty) {
            MidiNote note;
            note.id = NoteId{static_cast<std::int64_t>((drumHitKey(pitch, beat) >> 2) | 1u)};
            note.startBeat = beat;
            note.lengthBeats = step * kAddedLengthShare;
            note.pitch = pitch;
            note.channel = drum.channel;
            note.velocity = std::clamp(
                static_cast<int>(std::lround(kAddedVelocityShare * drum.velocitySum / drum.audible)), 1, 127);
            notes.push_back(note);
        }
    }
    std::stable_sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b) {
        return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
    });
    return notes;
}

using HitId = std::pair<std::int64_t, int>; // the note and its repetition
using HitIndex = std::map<HitId, int>;      // into DrumCandidates::hits

// Adds the hits behind `clipEvents` to `out`, one per note and repetition, unranked.
HitIndex appendHits(DrumCandidates& out, const std::vector<ClipNoteEvent>& clipEvents, bool drawn) {
    HitIndex index;
    std::map<HitId, std::vector<ClipNoteEvent>> grouped;
    for (const auto& event : clipEvents)
        grouped[{event.noteId, event.repetition}].push_back(event);
    for (const auto& [id, events] : grouped) {
        const auto& first = events.front();
        DrumCandidateHit hit;
        hit.rule.key = drumHitKey(first.event.pitch, first.drawnStart);
        hit.startBeat = first.event.startBeat;
        hit.firstEvent = static_cast<int>(out.events.size());
        hit.numEvents = static_cast<int>(events.size());
        hit.pitch = first.event.pitch;
        hit.drawn = drawn;
        hit.drawnStart = first.drawnStart;
        hit.swing = first.swing;
        hit.offBeatCell = first.offBeatCell;
        for (const auto& event : events)
            out.events.push_back(event.event);
        index[id] = static_cast<int>(out.hits.size());
        out.hits.push_back(hit);
    }
    return index;
}

// A straight pattern stores no swing grid, and the grid on screen must not become one.
void swingByFillStep(Clip& clip, double step) {
    if (clip.swingStep.isSet() || clip.swing > Clip::kStraightSwing)
        return;
    const bool triplet = std::abs(step - 1.0 / 6.0) < kBeatEps;
    clip.swingStep.step = {triplet ? NoteKind::triplet : NoteKind::straight, step < 0.15 ? 32 : 16};
}

// Orders each drum's drawn and added hits by how much they matter and spreads the thresholds evenly over them.
void rankHits(DrumCandidates& out, const std::map<int, Drum>& drums, double bar, double step) {
    std::map<std::pair<int, bool>, std::vector<std::pair<double, std::size_t>>> ranked;
    for (std::size_t i = 0; i < out.hits.size(); ++i) {
        const auto& hit = out.hits[i];
        const auto last = static_cast<std::size_t>(hit.firstEvent + hit.numEvents - 1);
        const double score =
            hit.drawn ? drawnHitScore(std::fmod(hit.drawnStart, bar), bar, out.events[last].velocity, hit.rule.key)
                      : addedScore(drums.at(hit.pitch), hit.pitch, hit.drawnStart, bar, step);
        ranked[{hit.pitch, hit.drawn}].emplace_back(score, i);
    }
    for (auto& [group, hits] : ranked) {
        std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        const int count = static_cast<int>(hits.size());
        for (int rank = 0; rank < count; ++rank)
            out.hits[hits[static_cast<std::size_t>(rank)].second].rule.threshold =
                group.second ? drawnHitThreshold(rank, count) : addedHitThreshold(rank, count);
    }
}

struct RankedClip {
    std::vector<ClipNoteEvent> drawn, added;
    HitIndex drawnIndex, addedIndex;
    DrumCandidates ranked;
};

// The drawn hits go through exactly what a plain clip does; only the added ones need a swing grid of their own.
RankedClip rankClip(const Clip& clip, double bar, double beatsPerBar, int linkIndex, const TempoMapData* meter) {
    const double step = drumFillStep(clip);
    const auto drums = drumsOf(clip);
    Clip fill = clip;
    swingByFillStep(fill, step);
    fill.notes = addedNotes(clip, drums, bar, step, meter);
    RankedClip out;
    out.drawn = clipNoteEvents(clip, beatsPerBar, linkIndex, meter);
    out.added = clipNoteEvents(fill, beatsPerBar, linkIndex, meter);
    out.drawnIndex = appendHits(out.ranked, out.drawn, true);
    out.addedIndex = appendHits(out.ranked, out.added, false);
    rankHits(out.ranked, drums, bar, step);
    out.ranked.lengthBeats = clip.lengthBeats;
    return out;
}

} // namespace

double drumFillStep(const Clip& clip) {
    const double grid = groove::feelGridOf(clip);
    for (const double triplet : groove::kFeelTripletGrids)
        if (std::abs(grid - triplet) < kBeatEps)
            return 1.0 / 6.0;
    return grid > 0.0 ? std::min(grid, 0.25) : 0.25;
}

DrumCandidates buildDrumCandidates(const Clip& source, double beatsPerBar) {
    const double bar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    const double step = drumFillStep(source);
    Clip clip = source;
    clip.startBeat = 0.0;
    swingByFillStep(clip, step);

    DrumCandidates out;
    out.lengthBeats = clip.lengthBeats;
    appendHits(out, clipNoteEvents(clip, bar, 0, nullptr), true);
    const auto drums = drumsOf(clip);
    clip.notes = addedNotes(clip, drums, bar, step, nullptr);
    appendHits(out, clipNoteEvents(clip, bar, 0, nullptr), false);
    rankHits(out, drums, bar, step);
    std::stable_sort(out.hits.begin(), out.hits.end(), [](const DrumCandidateHit& a, const DrumCandidateHit& b) {
        return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
    });
    return out;
}

DrumCandidates drumClipHits(const Clip& clip, double beatsPerBar, const TempoMapData* meter) {
    return rankClip(clip, beatsPerBar > 0.0 ? beatsPerBar : 4.0, beatsPerBar, 0, meter).ranked;
}

bool hasOwnDrumAmounts(const Clip& clip) noexcept {
    return clip.variation > 0.0 || std::any_of(clip.drumRows.begin(), clip.drumRows.end(), [](const auto& row) {
               return row.density != kDrumDensityAsDrawn || row.chance != 1.0;
           });
}

std::uint32_t drumClipSeed(ClipId id) noexcept {
    return static_cast<std::uint32_t>(TimelineSnapshot::mixHash(static_cast<std::uint64_t>(id.value), 0x6472756dull));
}

void appendDrumClipNotes(TimelineSnapshot& snapshot, const Clip& clip, double beatsPerBar, int linkIndex,
                         const TempoMapData* meter) {
    const auto [drawn, added, drawnIndex, addedIndex, ranked] =
        rankClip(clip, beatsPerBar > 0.0 ? beatsPerBar : 4.0, beatsPerBar, linkIndex, meter);

    std::map<int, Clip::DrumRow> rows;
    for (const auto& row : clip.drumRows)
        rows[row.pitch] = row;
    const auto rowOf = [&rows](int pitch) {
        const auto found = rows.find(pitch);
        return found != rows.end() ? found->second : Clip::DrumRow{};
    };
    const int firstHit = static_cast<int>(snapshot.drumHits.size());
    for (const auto& hit : ranked.hits)
        snapshot.drumHits.push_back({hit.rule.threshold, hit.rule.key, rowOf(hit.pitch).density, clip.variation,
                                     drumClipSeed(clip.id), hit.numEvents > 1});

    const auto firstNote = static_cast<std::ptrdiff_t>(snapshot.notes.size());
    const auto append = [&](const std::vector<ClipNoteEvent>& events, const HitIndex& index) {
        for (const auto& hit : events) {
            auto event = hit.event;
            event.drumHit = firstHit + index.at({hit.noteId, hit.repetition});
            event.chance = static_cast<std::uint8_t>(combinedDrumChance(event.chance, rowOf(event.pitch).chance, 1.0));
            snapshot.notes.push_back(event);
        }
    };
    append(drawn, drawnIndex);
    const auto firstAdded = static_cast<std::ptrdiff_t>(snapshot.notes.size());
    append(added, addedIndex);
    // Stable: hits that tie keep the drawn ones first, in the order a plain clip has them.
    std::inplace_merge(snapshot.notes.begin() + firstNote, snapshot.notes.begin() + firstAdded, snapshot.notes.end(),
                       noteEventLess);
}

double addedSwingDelay(const DrumCandidateHit& hit, double extraSwing, double lengthBeats) noexcept {
    if (!(extraSwing > 0.0) || hit.offBeatCell <= 0.0)
        return 0.0;
    const double range = Clip::kMaxSwing - Clip::kStraightSwing;
    const double total = std::min(Clip::kMaxSwing, hit.swing + extraSwing * range);
    const double wholeDelay = (total - Clip::kStraightSwing) * 2.0 * hit.offBeatCell;
    if (hit.drawnStart + wholeDelay >= lengthBeats)
        return 0.0;
    return std::max(0.0, total - hit.swing) * 2.0 * hit.offBeatCell;
}

} // namespace synth
