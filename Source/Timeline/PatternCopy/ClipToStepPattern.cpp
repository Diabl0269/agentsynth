#include "ClipToStepPattern.h"
#include "Modules/Envelope/EnvelopeTempoSync.h"
#include "Modules/Sequencer/SequencerChords.h"
#include "StepLengths.h"
#include "Timeline/ClipNoteEvents.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

namespace synth {

namespace {

using namespace pattern_copy;

constexpr double kPlayedTogether = 1.0 / 32.0; // notes this close are one chord, not two steps
constexpr double kPlayedForLine = 0.07;        // beats a note may sit from a step and still belong to it
constexpr double kSlideReach = 1.5;            // steps a slid note may ring, as the card plays it
constexpr double kLengthSlack = 1.001;
constexpr double kUsualStep = 0.25;

struct Sounding {
    double start = 0.0;
    double length = 0.0;
    int velocity = 100;
    const MidiNote* note = nullptr;
};

struct Together {
    std::vector<Sounding> notes; // lowest first, one per pitch
    double start = 0.0;
    double length = 0.0; // the lowest note's
};

double rateBeatsOf(int index) { return std::round((double)envelopeNoteDivisionBeats(index) * 384.0) / 384.0; }

// The clip's notes where they are heard: its swing, humanise, muted and shorter drums are settled by the same code that
// plays it. Repeats stay a setting, so each note comes back once.
std::vector<Sounding> soundingNotes(const Clip& source, double beatsPerBar) {
    std::map<std::int64_t, const MidiNote*> byId;
    Clip clip = source;
    clip.startBeat = 0.0;
    for (std::size_t i = 0; i < clip.notes.size(); ++i) {
        auto& note = clip.notes[i];
        note.id = NoteId{static_cast<std::int64_t>(i) + 1};
        note.repeat = 1;
        note.flam = false;
        byId[note.id.value] = &source.notes[i];
    }
    std::vector<Sounding> out;
    for (const auto& hit : clipNoteEvents(clip, beatsPerBar, 0, nullptr))
        out.push_back(
            {hit.event.startBeat, hit.event.endBeat - hit.event.startBeat, hit.event.velocity, byId.at(hit.noteId)});
    return out;
}

std::vector<Together> grouped(const std::vector<Sounding>& notes, PatternCopyReport& report) {
    std::vector<Together> out;
    for (const auto& note : notes) {
        if (out.empty() || note.start - out.back().start >= kPlayedTogether) {
            out.emplace_back();
            out.back().start = note.start;
        }
        out.back().notes.push_back(note);
    }
    for (auto& group : out) {
        auto& list = group.notes;
        std::stable_sort(list.begin(), list.end(),
                         [](const Sounding& a, const Sounding& b) { return a.note->pitch < b.note->pitch; });
        const auto twice = std::unique(list.begin(), list.end(), [](const Sounding& a, const Sounding& b) {
            return a.note->pitch == b.note->pitch;
        });
        report.sharedStep += static_cast<int>(list.end() - twice);
        list.erase(twice, list.end());
        group.length = list.front().length;
    }
    return out;
}

struct Fit {
    const std::vector<Together>& groups;
    double clipLength;
    double beatsPerBar;
    bool poly;

    int stepsFor(double rate) const { return std::max(1, static_cast<int>(std::ceil(clipLength / rate - kSameBeat))); }
    int cellOf(const Together& group, double rate) const {
        return std::min(static_cast<int>(std::lround(group.start / rate)), stepsFor(rate) - 1);
    }
    bool slidesOn(std::size_t i, double rate) const {
        if (poly || i + 1 >= groups.size())
            return false;
        const auto& next = groups[i + 1];
        const auto& from = *groups[i].notes.front().note;
        const auto& to = *next.notes.front().note;
        const double gap = next.start - groups[i].start;
        // Swing pushes a full-length note over the next one; only an overlap that was drawn is a slide.
        const bool drawn = from.nudge > 0.0 || from.startBeat + from.lengthBeats > to.startBeat + 1.0e-3;
        return drawn && groups[i].length > gap + 1.0e-3 && gap <= kSlideReach * rate && to.pitch != from.pitch;
    }
    bool isCut(std::size_t i, double rate) const {
        return groups[i].length > rate * kLengthSlack && !slidesOn(i, rate);
    }

    // Lower is better, first difference decides: notes lost, a loop of another length, notes between the steps or cut
    // short, then the Rate the card has, then a usual one.
    std::tuple<int, int, int, int, double> cost(int index, int currentIndex) const {
        const double rate = rateBeatsOf(index);
        const int steps = stepsFor(rate);
        std::set<int> taken;
        int lost = 0, bent = 0;
        for (std::size_t i = 0; i < groups.size(); ++i) {
            const auto& group = groups[i];
            const int cell = cellOf(group, rate);
            if (cell >= kMaxSequencerSteps || !taken.insert(cell).second) {
                lost += static_cast<int>(group.notes.size());
                continue;
            }
            const auto& note = *group.notes.front().note;
            const bool otherRepeat = note.repeat > 1 && std::abs(note.repeatStep.beats(beatsPerBar) - rate) > kSameBeat;
            bent += std::abs(group.start - cell * rate) > kPlayedForLine || otherRepeat ? 1 : 0;
            bent += isCut(i, rate) ? 1 : 0;
        }
        const bool sameLength = std::abs(steps * rate - clipLength) < 1.0e-3;
        return {lost, sameLength ? 0 : 1, bent, index == currentIndex ? 0 : 1, std::abs(std::log2(rate / kUsualStep))};
    }

    int bestRate(int currentIndex) const {
        int best = std::clamp(currentIndex, 0, envelopeNoteDivisions().size() - 1);
        auto lowest = cost(best, best);
        for (int i = 0; i < envelopeNoteDivisions().size(); ++i)
            if (const auto now = cost(i, currentIndex); now < lowest) {
                lowest = now;
                best = i;
            }
        return best;
    }
};

// The chord whose notes are exactly these, built on the lowest; nullopt when none has that name.
std::optional<SequencerChord> chordOf(const std::vector<Sounding>& notes, const MusicalScale& scale) {
    std::vector<int> wanted;
    for (const auto& note : notes)
        wanted.push_back(note.note->pitch);
    for (int i = 0; i < kSequencerChordCount; ++i) {
        const auto chord = static_cast<SequencerChord>(i);
        if (chord == SequencerChord::Random)
            continue;
        const auto built = sequencerChordNotes(chord, wanted.front(), scale, 0, 0);
        std::vector<int> pitches(built.notes.begin(), built.notes.begin() + built.count);
        std::sort(pitches.begin(), pitches.end());
        if (pitches == wanted)
            return chord;
    }
    return std::nullopt;
}

SequencerStep stepFrom(const Together& group, int cell, double rate, double beatsPerBar, bool slides) {
    const auto& lowest = group.notes.front();
    const auto& note = *lowest.note;
    SequencerStep step;
    step.on = true;
    step.pitch = static_cast<std::uint8_t>(note.pitch);
    step.velocity = static_cast<std::uint8_t>(std::clamp(lowest.velocity, 1, 127));
    step.chance = static_cast<std::uint8_t>(note.chance);
    step.condHit = static_cast<std::uint8_t>(note.condHit);
    step.condOf = static_cast<std::uint8_t>(note.condOf);
    step.nudge = static_cast<float>(std::clamp((group.start - cell * rate) / rate, -0.5, 0.5));
    if (std::abs(step.nudge) < 1.0e-3f)
        step.nudge = 0.0f;
    if (const double over = note.repeatStep.beats(beatsPerBar); note.repeat > 1 && over > 0.0)
        step.repeat =
            static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(note.repeat * rate / over)), 1, 8));
    const double slot = rate / step.repeat;
    step.slide = slides;
    step.gate = slides ? 1.0f : static_cast<float>(std::clamp(group.length / slot, 0.01, 1.0));
    return step;
}

// Every step silent, keeping the Mod lane, which a clip has no say in.
SequencerPattern emptied(const SequencerPattern& current) {
    auto pattern = current;
    for (auto& step : pattern.steps) {
        SequencerStep off;
        off.on = false;
        off.filter = step.filter;
        step = off;
    }
    return pattern;
}

} // namespace

StepPatternDraft stepPatternFromClip(const Clip& clip, double beatsPerBar, const StepPatternTarget& target) {
    const double bar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    StepPatternDraft out;
    auto& report = out.report;
    out.pattern = emptied(target.current);
    const auto notes = soundingNotes(clip, bar);
    report.notes = static_cast<int>(notes.size());
    const auto groups = grouped(notes, report);
    const Fit fit{groups, clip.lengthBeats, bar, target.poly};
    out.rateIndex = fit.bestRate(target.rateIndex);
    const double rate = rateBeatsOf(out.rateIndex);
    out.steps = std::min(fit.stepsFor(rate), kMaxSequencerSteps);

    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto& group = groups[i];
        const int count = static_cast<int>(group.notes.size());
        const int cell = fit.cellOf(group, rate);
        if (cell >= kMaxSequencerSteps) {
            report.pastEnd += count;
            continue;
        }
        auto& step = out.pattern.steps[static_cast<std::size_t>(cell)];
        if (step.on) {
            report.sharedStep += count;
            continue;
        }
        const float modLane = step.filter;
        step = stepFrom(group, cell, rate, bar, fit.slidesOn(i, rate));
        step.filter = modLane;
        report.longNotesCut |= fit.isCut(i, rate);
        if (target.scale.snapPitch(step.pitch) != (int)step.pitch)
            ++report.outOfScale;
        if (count == 1)
            continue;
        const auto chord = target.poly ? chordOf(group.notes, target.scale) : std::nullopt;
        if (chord)
            step.chord = *chord;
        else
            report.chordNotes += count - 1;
    }

    // A silent step holds the note before it, so turning it on starts from a pitch that belongs.
    std::uint8_t pitch = 60;
    if (!groups.empty())
        pitch = static_cast<std::uint8_t>(groups.front().notes.front().note->pitch);
    for (auto& step : out.pattern.steps) {
        if (step.on)
            pitch = step.pitch;
        step.pitch = pitch;
    }
    return out;
}

} // namespace synth
