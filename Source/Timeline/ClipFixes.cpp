#include "Timeline/ClipFixes.h"

#include "Timeline/ClipKey.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Timeline/Melody/TakeRefix.h"
#include "Transport/TempoMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace synth::clipfix {

namespace {

constexpr double kFallbackSecondsPerBeat = 0.5;
// A clip without a take may be fast on purpose: a short note is a stray only next to clearly longer ones ...
constexpr double kStrayShareOfMedian = 1.0 / 3.0;
// ... and far notes are slips only when they are few, not one half of an octave bass line.
constexpr double kMostSlips = 0.25;
constexpr double kLegatoOverlap = 0.25;
constexpr double kNearGrid = 0.3;         // of a step
constexpr std::size_t kNotesPerMiss = 12; // one note in this many may lie further off
constexpr std::array<double, 3> kGrids{1.0, 0.5, 0.25};

double secondsBetween(const Context& context, double from, double to) {
    return context.secondsAt ? context.secondsAt(to) - context.secondsAt(from) : (to - from) * kFallbackSecondsPerBeat;
}

double endOf(const MidiNote& note) { return note.startBeat + note.lengthBeats; }

double medianOf(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    return n == 0 ? 0.0 : 0.5 * (values[(n - 1) / 2] + values[n / 2]);
}

melody::MelodyNote melodyNote(const MidiNote& note) {
    return {note.startBeat, note.lengthBeats, note.pitch, note.velocity};
}

// Set apart from what Convert writes in a way a melody note cannot show.
bool isTouched(const MidiNote& note) {
    const MidiNote plain;
    return note.muted || note.channel != 1 || note.chance != plain.chance || note.repeat != plain.repeat ||
           note.flam != plain.flam || note.nudge != plain.nudge || note.condHit != plain.condHit ||
           note.condOf != plain.condOf;
}

MidiNote midiNote(const melody::MelodyNote& note) {
    MidiNote midi;
    midi.startBeat = note.startBeat;
    midi.lengthBeats = note.lengthBeats;
    midi.pitch = note.pitch;
    midi.velocity = std::clamp(note.velocity, 1, 127);
    midi.channel = 1;
    return midi;
}

std::vector<melody::ClipMelodyNote> clipNotes(const Clip& clip) {
    std::vector<melody::ClipMelodyNote> notes;
    for (const auto& note : clip.notes)
        notes.push_back({melodyNote(note), isTouched(note)});
    return notes;
}

Plan planFrom(const Clip& clip, const melody::RefixResult& refix, const melody::TakeFixSettings& settings) {
    Plan plan;
    plan.skipped = refix.skipped;
    for (const auto& move : refix.moves) {
        const auto& note = clip.notes[move.clip];
        const midifn::Change change{
            note.id, move.to.startBeat, move.to.lengthBeats, move.to.pitch, std::clamp(move.to.velocity, 1, 127),
            false};
        if (midifn::detail::differs(change, note))
            plan.changes.push_back(change);
    }
    for (const auto index : refix.gone) {
        auto change = midifn::detail::keep(clip.notes[index]);
        change.remove = true;
        plan.changes.push_back(change);
    }
    for (const auto& note : refix.fresh)
        plan.add.push_back(midiNote(note));
    auto take = std::make_shared<melody::HumTake>(*clip.humTake);
    take->settings = settings;
    plan.take = std::move(take);
    return plan;
}

// -- A clip without a take: the notes themselves, in start order ------------

std::vector<bool> strays(const std::vector<MidiNote>& notes, const Context& context) {
    std::vector<double> lengths;
    for (const auto& note : notes)
        lengths.push_back(secondsBetween(context, note.startBeat, endOf(note)));
    const double limit = std::min(melody::kStrayNoteSec, medianOf(lengths) * kStrayShareOfMedian);
    std::vector<bool> result;
    for (const double length : lengths)
        result.push_back(length < limit);
    return result;
}

// A stray right against a longer note of its pitch is a piece of that note; the other strays go.
std::vector<MidiNote> cleanedUp(std::vector<MidiNote> notes, const Context& context) {
    const auto stray = strays(notes, context);
    std::vector<bool> gone = stray;
    for (std::size_t i = 0; i < notes.size(); ++i) {
        if (!stray[i])
            continue;
        for (std::size_t j = 0; j < notes.size(); ++j) {
            if (stray[j] || notes[j].pitch != notes[i].pitch)
                continue;
            const bool after = notes[j].startBeat <= notes[i].startBeat;
            const auto& first = after ? notes[j] : notes[i];
            const auto& second = after ? notes[i] : notes[j];
            if (secondsBetween(context, endOf(first), second.startBeat) >= melody::kJoinGapSec)
                continue;
            const double start = first.startBeat, end = std::max(endOf(first), endOf(second));
            notes[j].startBeat = start;
            notes[j].lengthBeats = end - start;
            break;
        }
    }
    std::vector<MidiNote> kept;
    for (std::size_t i = 0; i < notes.size(); ++i)
        if (!gone[i])
            kept.push_back(notes[i]);
    return kept;
}

void foldOctaves(std::vector<MidiNote>& notes) {
    std::vector<double> pitches;
    for (const auto& note : notes)
        pitches.push_back(note.pitch);
    const double median = medianOf(std::move(pitches));
    const auto isFar = [median](const MidiNote& note) {
        return std::abs(note.pitch - median) > melody::kOctaveJumpSemitones;
    };
    if ((double)std::count_if(notes.begin(), notes.end(), isFar) > kMostSlips * (double)notes.size())
        return;
    for (auto& note : notes)
        if (isFar(note))
            note.pitch = std::clamp(note.pitch - 12 * (int)std::lround((note.pitch - median) / 12.0), 0, 127);
}

Plan planNotes(const Clip& clip, const Fixes& fixes, const Context& context) {
    auto notes = clip.notes;
    if (fixes.cleanUp)
        notes = cleanedUp(std::move(notes), context);
    if (fixes.octaves && isMelody(clip))
        foldOctaves(notes);
    if (fixes.key && context.key.has_value())
        for (auto& note : notes)
            note.pitch = context.key->snapPitch(note.pitch);
    if (fixes.grid) {
        const double grid = suitedGrid(clip), amount = std::clamp(context.gridAmount, 0.0, 1.0);
        for (auto& note : notes)
            note.startBeat += amount * (std::round(note.startBeat / grid) * grid - note.startBeat);
    }
    Plan plan;
    for (const auto& was : clip.notes) {
        const auto now = std::find_if(notes.begin(), notes.end(), [&](const auto& note) { return note.id == was.id; });
        auto change = midifn::detail::keep(now != notes.end() ? *now : was);
        change.remove = now == notes.end();
        if (midifn::detail::differs(change, was))
            plan.changes.push_back(change);
    }
    return plan;
}

} // namespace

Plan plan(const Clip& clip, const Fixes& fixes, const Context& context) {
    if (clip.humTake == nullptr)
        return planNotes(clip, fixes, context);
    auto settings = clip.humTake->settings;
    settings.cleanUp |= fixes.cleanUp;
    settings.fixOctaves |= fixes.octaves;
    if (fixes.key && context.key.has_value()) {
        settings.key = context.key;
        settings.correctTuning = true;
    }
    if (fixes.grid) {
        // A take already on a grid (converted snapped, or an amount used before) stays on that one.
        if (settings.gridAmount <= 0.0)
            settings.gridBeats = suitedGrid(clip);
        settings.gridAmount = std::clamp(context.gridAmount, 0.0, 1.0);
    }
    return planFrom(clip, melody::refixTake(*clip.humTake, settings, clipNotes(clip)), settings);
}

Plan planOriginal(const Clip& clip) {
    if (clip.humTake == nullptr)
        return {};
    melody::TakeFixSettings asSung;
    asSung.gridBeats = clip.humTake->settings.gridBeats;
    return planFrom(clip, melody::restoreTake(*clip.humTake, asSung, clipNotes(clip)), asSung);
}

bool apply(TimelineDoc& doc, ClipId id, const Plan& plan) {
    if (doc.getClip(id) == nullptr || plan.empty())
        return false;
    // Removals first, so a clip at its note limit has room for the notes that come back.
    for (const auto& change : plan.changes)
        if (change.remove)
            doc.removeNote(change.id);
    for (const auto& change : plan.changes) {
        if (change.remove)
            continue;
        doc.moveNote(change.id, change.startBeat, change.pitch);
        doc.resizeNote(change.id, change.lengthBeats);
        doc.setNoteVelocity(change.id, change.velocity);
    }
    for (const auto& note : plan.add)
        doc.addNote(id, note);
    if (plan.take != nullptr)
        doc.setClipHumTake(id, plan.take);
    return true;
}

double suitedGrid(const Clip& clip) {
    std::vector<double> starts;
    if (clip.humTake != nullptr) {
        auto take = *clip.humTake;
        take.settings = {};
        take.settings.cleanUp = true;
        for (const auto& note : melody::takeMelody(take))
            starts.push_back(note.startBeat);
    } else {
        for (const auto& note : clip.notes)
            starts.push_back(note.startBeat);
    }
    std::sort(starts.begin(), starts.end());
    for (const double grid : kGrids) {
        std::size_t misses = 0;
        bool ownSteps = true;
        for (std::size_t i = 0; i < starts.size(); ++i) {
            const double step = std::round(starts[i] / grid);
            misses += std::abs(starts[i] - step * grid) > kNearGrid * grid ? 1u : 0u;
            // Notes of one chord share a step; notes played one after the other must not.
            ownSteps = ownSteps && (i == 0 || std::round(starts[i - 1] / grid) != step ||
                                    starts[i] - starts[i - 1] < kGrids.back() * 0.5);
        }
        if (ownSteps && misses <= starts.size() / kNotesPerMiss)
            return grid;
    }
    return kGrids.back();
}

Context contextFor(const Clip& clip, const std::optional<MusicalScale>& songKey, const TempoMapData* tempo) {
    Context context;
    context.key = resolveClipKey(clip, songKey).key;
    if (tempo != nullptr)
        context.secondsAt = [tempo, start = clip.startBeat](double beat) {
            return tempo->secondsFromBeat(start + beat);
        };
    return context;
}

bool isMelody(const Clip& clip) {
    auto notes = clip.notes;
    std::sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.startBeat < b.startBeat; });
    for (std::size_t i = 1; i < notes.size(); ++i) {
        const double shared = endOf(notes[i - 1]) - notes[i].startBeat;
        if (shared > kLegatoOverlap * std::min(notes[i - 1].lengthBeats, notes[i].lengthBeats))
            return false;
    }
    return !notes.empty();
}

std::vector<melody::CutNote> notesForKeys(const Clip& clip, const Context& context) {
    std::vector<melody::CutNote> notes;
    if (clip.humTake != nullptr) {
        for (std::size_t i = 0; i < clip.humTake->notes.size(); ++i) {
            const auto [start, end] = clip.humTake->heardSpan(i);
            if (end - start >= melody::kStrayNoteSec)
                notes.push_back(clip.humTake->notes[i]);
        }
        return notes;
    }
    const auto stray = strays(clip.notes, context);
    for (std::size_t i = 0; i < clip.notes.size(); ++i)
        if (!stray[i])
            notes.push_back({secondsBetween(context, 0.0, clip.notes[i].startBeat),
                             secondsBetween(context, 0.0, endOf(clip.notes[i])), (float)clip.notes[i].pitch, -20.0f});
    return notes;
}

} // namespace synth::clipfix
