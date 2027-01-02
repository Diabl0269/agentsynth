#include "DrumPatternCopy.h"
#include "StepLengths.h"
#include "Timeline/GrooveMath.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace synth {

namespace {

using namespace pattern_copy;

constexpr double kSwingRange = Clip::kMaxSwing - Clip::kStraightSwing;

Clip::DrumRow& rowFor(Clip& clip, int pitch) {
    auto at = std::lower_bound(clip.drumRows.begin(), clip.drumRows.end(), pitch,
                               [](const Clip::DrumRow& row, int p) { return row.pitch < p; });
    if (at == clip.drumRows.end() || at->pitch != pitch) {
        at = clip.drumRows.insert(at, Clip::DrumRow{});
        at->pitch = pitch;
    }
    return *at;
}

void dropDefaultRows(Clip& clip) {
    std::erase_if(clip.drumRows, [](const Clip::DrumRow& row) { return row.followsClip(); });
}

std::set<int> drumsIn(const Clip& clip) {
    std::set<int> pitches;
    for (const auto& note : clip.notes)
        pitches.insert(note.pitch);
    return pitches;
}

// A step counted in cells per bar means another length in another time signature; a note length does not.
void nameStep(OwnStep& step, double beatsPerBar) {
    if (step.isSet() && !step.step.isSet())
        step = {0, nearestDrumStep(step.beats(beatsPerBar))};
}

void nameSteps(Clip& clip, double beatsPerBar) {
    if (!clip.drumStep.isSet())
        clip.drumStep = nearestDrumStep(clip.stepBeats(beatsPerBar));
    nameStep(clip.swingStep, beatsPerBar);
    nameStep(clip.humaniseStep, beatsPerBar);
    for (auto& row : clip.drumRows) {
        if (row.lengthSteps > 0) {
            // The drum's pattern keeps its length in beats even when no note length equals the old step.
            const double beats = row.lengthSteps * row.lengthStep.beats(beatsPerBar);
            nameStep(row.lengthStep, beatsPerBar);
            if (const double step = row.lengthStep.beats(beatsPerBar); step > 0.0)
                row.lengthSteps = std::clamp(static_cast<int>(std::lround(beats / step)), 1, Clip::kMaxRowLengthSteps);
        }
        nameStep(row.swingStep, beatsPerBar);
    }
    for (auto& note : clip.notes) {
        nameStep(note.repeatStep, beatsPerBar);
        const double nudged = note.nudge * note.nudgeStep.beats(beatsPerBar);
        nameStep(note.nudgeStep, beatsPerBar);
        if (const double step = note.nudgeStep.beats(beatsPerBar); step > 0.0)
            note.nudge = std::clamp(nudged / step, -0.5, 0.5);
    }
}

// The grid swing counts on when nothing was drawn with swing, the one the card's own Swing knob uses.
OwnStep fillStepOf(const Clip& clip) {
    const double step = drumFillStep(clip);
    const bool triplet = std::abs(step - 1.0 / 6.0) < kSameBeat;
    return {0, {triplet ? NoteKind::triplet : NoteKind::straight, step < 0.15 ? 32 : 16}};
}

void addSwing(Clip& clip, double knob) {
    const double extra = std::clamp(knob, 0.0, 1.0) * kSwingRange;
    if (!(extra > 0.0))
        return;
    if (clip.swing <= Clip::kStraightSwing)
        clip.swingStep = fillStepOf(clip);
    clip.swing = std::min(Clip::kMaxSwing, clip.swing + extra);
    for (auto& row : clip.drumRows)
        if (row.swing >= 0.0)
            row.swing = std::min(Clip::kMaxSwing, row.swing + extra);
}

void removeSwing(Clip& clip, double knob) {
    const double extra = std::clamp(knob, 0.0, 1.0) * kSwingRange;
    clip.swing = std::max(Clip::kStraightSwing, clip.swing - extra);
    if (clip.swing - Clip::kStraightSwing < kSameBeat) {
        clip.swing = Clip::kStraightSwing;
        clip.swingStep = {};
    }
    for (auto& row : clip.drumRows)
        if (row.swing >= 0.0)
            row.swing = std::max(Clip::kStraightSwing, row.swing - extra);
}

bool onGrid(double beat, double step) noexcept { return std::abs(beat - std::round(beat / step) * step) < kSameBeat; }

// The grid the pattern is drawn on: the clip's, unless hits lie between its lines and a finer grid holds every one.
DrumStep gridFor(const Clip& clip) {
    const auto holdsAll = [&clip](const DrumStep& step) {
        return std::all_of(clip.notes.begin(), clip.notes.end(),
                           [&](const MidiNote& note) { return onGrid(note.startBeat, step.beats()); });
    };
    if (holdsAll(clip.drumStep))
        return clip.drumStep;
    DrumStep best = clip.drumStep;
    double coarsest = 0.0;
    for (const auto& step : allDrumSteps())
        if (step.beats() < clip.drumStep.beats() && step.beats() > coarsest + kSameBeat && holdsAll(step)) {
            best = step;
            coarsest = step.beats();
        }
    return best;
}

double swingDelayAt(const Clip& clip, int pitch, double beat) {
    double swing = clip.swing;
    double step = clip.swingStep.beats(kDrumSequencerBeatsPerBar);
    for (const auto& row : clip.drumRows)
        if (row.pitch == pitch && row.swing >= 0.0) {
            swing = row.swing;
            step = row.swingStep.beats(kDrumSequencerBeatsPerBar);
        }
    return step > 0.0 ? groove::swingDelayBeats(swing, beat, step, clip.lengthBeats) : 0.0;
}

// A hit between two lines moves to the nearest one and keeps its time as Nudge.
void moveToGrid(MidiNote& note, const Clip& clip, int cells) {
    const double step = clip.drumStep.beats();
    if (onGrid(note.startBeat, step))
        return;
    const double sounds = note.startBeat + note.nudge * note.nudgeStep.beats(kDrumSequencerBeatsPerBar);
    const int cell = std::clamp(static_cast<int>(std::lround(sounds / step)), 0, std::max(0, cells - 1));
    note.startBeat = cell * step;
    const double late = sounds - note.startBeat - swingDelayAt(clip, note.pitch, note.startBeat);
    note.nudge = std::clamp(late / step, -0.5, 0.5);
    note.nudgeStep = note.nudge != 0.0 ? OwnStep{0, clip.drumStep} : OwnStep{};
}

void joinSharedSteps(Clip& clip, PatternCopyReport& report) {
    const double step = clip.drumStep.beats();
    std::map<std::pair<int, long long>, std::size_t> taken;
    std::vector<MidiNote> kept;
    for (const auto& note : clip.notes) {
        const auto cell = static_cast<long long>(std::llround(note.startBeat / step));
        const auto [at, first] = taken.try_emplace({note.pitch, cell}, kept.size());
        if (first) {
            kept.push_back(note);
            continue;
        }
        auto& hit = kept[at->second];
        if (hit.muted && !note.muted) {
            hit = note; // a silent hit never swallows one that is heard
            continue;
        }
        if (note.muted)
            continue;
        hit.velocity = std::max(hit.velocity, note.velocity);
        ++report.sharedStep;
    }
    clip.notes = std::move(kept);
}

int audibleNotes(const Clip& clip) {
    return static_cast<int>(
        std::count_if(clip.notes.begin(), clip.notes.end(), [](const MidiNote& note) { return !note.muted; }));
}

} // namespace

DrawnClip clipFromDrumPattern(const DrumSequencerPattern& pattern, const DrumBeatKnobs& knobs) {
    DrawnClip out;
    auto& clip = out.clip;
    clip = pattern.clip;
    clip.id = {};
    std::erase_if(clip.notes, [&](const MidiNote& note) { return note.startBeat >= clip.lengthBeats; });
    nameSteps(clip, kDrumSequencerBeatsPerBar);
    addSwing(clip, knobs.swing);
    clip.variation = std::clamp(knobs.variation, 0.0, 1.0);

    auto drums = drumsIn(clip);
    for (const auto& [pitch, amounts] : pattern.drums)
        drums.insert(pitch);
    for (const int pitch : drums) {
        const auto amounts = pattern.amountsFor(pitch);
        auto& row = rowFor(clip, pitch);
        row.density = combinedDrumDensity(amounts.density, knobs.density);
        row.chance = std::clamp(static_cast<double>(amounts.chance) * knobs.chance, 0.0, 1.0);
    }
    dropDefaultRows(clip);
    out.report.notes = audibleNotes(clip);
    return out;
}

DrumPatternDraft drumPatternFromClip(const Clip& source, double beatsPerBar, const DrumBeatKnobs& knobs) {
    DrumPatternDraft out;
    auto& clip = out.pattern.clip;
    auto& report = out.report;
    clip = source;
    clip.startBeat = 0.0;
    clip.ccLanes.clear();
    std::erase_if(clip.notes, [&](const MidiNote& note) { return note.startBeat >= clip.lengthBeats; });
    report.notes = audibleNotes(clip);

    nameSteps(clip, beatsPerBar > 0.0 ? beatsPerBar : kDrumSequencerBeatsPerBar);
    clip.drumStep = gridFor(clip);
    clip.stepsPerBar = Clip::kDefaultStepsPerBar;
    const double step = clip.drumStep.beats();
    const double longest = kMaxDrumSequencerSteps * std::max(0.25, step);
    clip.lengthBeats = std::min(clip.lengthBeats, longest);
    std::erase_if(clip.notes, [&](const MidiNote& note) {
        const bool past = note.startBeat >= clip.lengthBeats;
        report.pastEnd += past && !note.muted ? 1 : 0;
        return past;
    });

    const int cells = static_cast<int>(std::ceil(clip.lengthBeats / step - kSameBeat));
    for (auto& note : clip.notes)
        moveToGrid(note, clip, cells);
    joinSharedSteps(clip, report);
    removeSwing(clip, knobs.swing);
    report.ownVariation = std::abs(clip.variation - knobs.variation) > 0.005;
    clip.variation = 0.0; // the card's knob plays the part

    auto drums = drumsIn(clip);
    for (const auto& row : clip.drumRows)
        drums.insert(row.pitch);
    for (const int pitch : drums) {
        auto& row = rowFor(clip, pitch);
        DrumAmounts amounts;
        amounts.density = static_cast<float>(std::clamp(row.density - (knobs.density - kDrumDensityAsDrawn), 0.0, 1.0));
        amounts.chance =
            static_cast<float>(knobs.chance > 0.0 ? std::clamp(row.chance / knobs.chance, 0.0, 1.0) : row.chance);
        row.density = kDrumDensityAsDrawn;
        row.chance = 1.0;
        if (!(amounts == DrumAmounts{}))
            out.pattern.drums[pitch] = amounts;
    }
    dropDefaultRows(clip);
    return out;
}

} // namespace synth
