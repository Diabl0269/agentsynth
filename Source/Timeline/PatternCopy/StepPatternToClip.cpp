#include "StepPatternToClip.h"
#include "StepLengths.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace synth {

namespace {

using namespace pattern_copy;

constexpr double kShortestNote = 1.0 / 96.0;
constexpr double kSlideOverlap = 1.0 / 32.0; // enough for a mono synth to glide, too short to hear as two notes
constexpr double kSlideReach = 0.5;          // steps a slid note rings past its own, as the card plays it
constexpr float kModLaneRest = 0.5f;

struct Hit {
    double start = 0.0;
    int step = 0;
    int index = 0; // which repeat
};

struct Writer {
    const SequencerPattern& pattern;
    const SequencerSettings& settings;
    const MusicalScale& scale;
    int steps;
    std::vector<Hit> hits; // sorted by start
    DrawnClip out{};

    int rootOf(const SequencerStep& step) const noexcept {
        return scale.snapPitch(std::clamp((int)step.pitch + settings.transpose, 0, 127));
    }

    SequencerChordNotes notesOf(int index) const {
        const auto& step = pattern.steps[(std::size_t)index];
        if (settings.poly)
            return sequencerChordNotes(step.chord, rootOf(step), scale, pattern.seed, index);
        SequencerChordNotes one;
        one.notes[0] = rootOf(step);
        one.count = 1;
        return one;
    }

    void collectHits() {
        for (int k = 0; k < steps; ++k) {
            const auto& step = pattern.steps[(std::size_t)k];
            const int repeats = std::clamp((int)step.repeat, 1, 8);
            for (int j = 0; step.on && j < repeats; ++j)
                hits.push_back({(k + (double)step.nudge + (double)j / repeats) * settings.rateBeats, k, j});
        }
        std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.start < b.start; });
    }

    const Hit* hitAfter(double start) const {
        const auto next =
            std::find_if(hits.begin(), hits.end(), [start](const Hit& hit) { return hit.start > start + kSameBeat; });
        return next != hits.end() ? &*next : nullptr;
    }

    // How long the hit rings: its Gate, a slide into the next note, and never past the note that ends it.
    double lengthOf(const Hit& hit, int pitch) const {
        const auto& step = pattern.steps[(std::size_t)hit.step];
        const int repeats = std::clamp((int)step.repeat, 1, 8);
        const double slot = settings.rateBeats / repeats;
        const bool slides = step.slide && !settings.poly && hit.index == repeats - 1;
        double length =
            slides ? slot + kSlideReach * settings.rateBeats : slot * (double)step.gate * (double)settings.gateAmount;
        if (const auto* next = hitAfter(hit.start)) {
            const bool sameNote = rootOf(pattern.steps[(std::size_t)next->step]) == pitch;
            length = std::min(length, next->start - hit.start + (slides && !sameNote ? kSlideOverlap : 0.0));
        }
        return std::max(kShortestNote, length);
    }

    MidiNote noteFor(const SequencerStep& step) const {
        MidiNote note;
        note.velocity = std::clamp((int)std::lround((double)step.velocity * (double)settings.velocityAmount), 1, 127);
        note.chance = std::clamp((int)std::lround((double)step.chance * (double)settings.chanceAmount), 0, 100);
        note.condHit = step.condHit;
        note.condOf = step.condOf;
        note.channel = kSequencerMidiChannel;
        return note;
    }

    void add(MidiNote note, const SequencerChordNotes& pitches, const Hit& hit) {
        for (int i = 0; i < pitches.count; ++i) {
            note.pitch = pitches.notes[(std::size_t)i];
            note.lengthBeats = lengthOf(hit, note.pitch);
            out.clip.notes.push_back(note);
        }
    }

    void writeStep(int index, const DrumStep& stored) {
        const auto& step = pattern.steps[(std::size_t)index];
        const auto pitches = notesOf(index);
        const int repeats = std::clamp((int)step.repeat, 1, 8);
        const bool slides = step.slide && !settings.poly;
        auto note = noteFor(step);
        if (stored.isSet() && !(slides && repeats > 1)) {
            note.startBeat = index * settings.rateBeats;
            note.repeat = repeats;
            note.nudge = std::clamp((double)step.nudge, -0.5, 0.5);
            if (repeats > 1)
                note.repeatStep = {0, stored};
            if (note.nudge != 0.0)
                note.nudgeStep = {0, stored};
            add(note, pitches, {(index + note.nudge) * settings.rateBeats, index, 0});
            return;
        }
        for (const auto& hit : hits) {
            if (hit.step != index || hit.start >= out.clip.lengthBeats)
                continue;
            note.startBeat = std::max(0.0, hit.start);
            add(note, pitches, hit);
        }
    }

    void write() {
        const auto stored = drumStepOf(settings.rateBeats);
        out.clip.lengthBeats = steps * settings.rateBeats;
        if (stored.isSet())
            out.clip.drumStep = stored;
        collectHits();
        for (int k = 0; k < steps; ++k) {
            const auto& step = pattern.steps[(std::size_t)k];
            if (!step.on)
                continue;
            writeStep(k, stored);
            out.report.slides |= step.slide && !settings.poly;
            out.report.modLane |= !settings.poly && std::abs(step.filter - kModLaneRest) > 0.005f;
            out.report.randomChord |= settings.poly && step.chord == SequencerChord::Random;
        }
        auto& notes = out.clip.notes;
        for (auto& note : notes)
            note.lengthBeats =
                std::min(note.lengthBeats, std::max(kShortestNote, out.clip.lengthBeats - note.startBeat));
        std::stable_sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b) {
            return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
        });
        out.report.notes = (int)notes.size();
    }
};

} // namespace

DrawnClip clipFromStepPattern(const SequencerPattern& pattern, const SequencerSettings& settings,
                              const MusicalScale& scale) {
    Writer writer{pattern, settings, scale, std::clamp(settings.steps, 1, kMaxSequencerSteps), {}};
    writer.write();
    return std::move(writer.out);
}

} // namespace synth
