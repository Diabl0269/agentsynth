#include "DrumSequencerPlayer.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

constexpr double kBeatEps = 1.0e-9;

const DrumSequencerTable& tableOf(const DrumSequencerTables& tables, int pattern) noexcept {
    return tables.patterns[static_cast<std::size_t>(pattern)];
}

std::int64_t passesIn(double loopBeats, double length) noexcept {
    return loopBeats > 0.0 ? std::max<std::int64_t>(1, std::llround(std::ceil(loopBeats / length - 1.0e-6))) : 0;
}

} // namespace

// The same rounding a timeline track uses, so a clip and a pattern land on the same sample.
int DrumSequencerPlayer::Range::sampleOf(double beat) const noexcept {
    const double relative = std::clamp((beat - start) / beatsPerSample, -1.0e9, 1.0e9);
    const std::int64_t sample = static_cast<std::int64_t>(offset) + std::llround(relative);
    return static_cast<int>(std::clamp<std::int64_t>(sample, offset, std::max(offset, lastSample)));
}

void DrumSequencerPlayer::flush(juce::MidiBuffer& midi, int sample) noexcept {
    for (int i = 0; i < numHeld_; ++i)
        midi.addEvent(juce::MidiMessage::noteOff(held_[(std::size_t)i].channel, held_[(std::size_t)i].pitch), sample);
    numHeld_ = 0;
    numPending_ = 0;
}

void DrumSequencerPlayer::stop(juce::MidiBuffer& midi) noexcept {
    flush(midi);
    foldedAtBlockEnd_ = false;
    wraps_ = 0;
    pass_ = 0;
    passStart_ = reached_ = 0.0;
}

void DrumSequencerPlayer::setPass(std::int64_t pass, double length) noexcept {
    pass_ = pass;
    passStart_ = origin_ + static_cast<double>(pass) * length;
    nextHit_ = 0;
}

void DrumSequencerPlayer::startAt(const SequencerSegment& segment, int pick, const DrumSequencerTables& tables,
                                  double loopBeats) noexcept {
    const double beat = segment.uStart;
    pattern_ = pick;
    const double length = tableOf(tables, pattern_).candidates->lengthBeats;
    origin_ = 0.0;
    setPass(static_cast<std::int64_t>(std::floor(beat / length + kBeatEps)), length);
    passesPerLoop_ = passesIn(loopBeats, length);
    // The transport starts a loop pass on a whole sample, up to half a sample after the loop's first beat; a hit on
    // that beat still belongs to the pass.
    startedAt_ = beat - 0.5 / segment.samplesPerUnit - kBeatEps;
    reached_ = beat;
}

// New tables may have moved every hit: find the place again from the beat already played up to.
void DrumSequencerPlayer::rebase(const DrumSequencerTables& tables, double loopBeats) noexcept {
    rebase_ = false;
    const auto& candidates = *tableOf(tables, pattern_).candidates;
    setPass(static_cast<std::int64_t>(std::floor((reached_ - origin_) / candidates.lengthBeats + kBeatEps)),
            candidates.lengthBeats);
    passesPerLoop_ = passesIn(loopBeats, candidates.lengthBeats);
    while (nextHit_ < candidates.hits.size() && passStart_ + candidates.hits[nextHit_].startBeat < reached_)
        ++nextHit_;
}

void DrumSequencerPlayer::render(const SequencerClockBlock& clock, const DrumSequencerLoop& loop,
                                 const DrumSequencerTables& tables, const DrumSequencerControlReader& controls,
                                 juce::MidiBuffer& midi, int numSamples) noexcept {
    const int lastSample = std::max(0, numSamples - 1);
    for (int i = 0; i < clock.count; ++i) {
        const auto& segment = clock.segments[static_cast<std::size_t>(i)];
        const int offset = std::clamp(segment.sampleOffset, 0, lastSample);
        if (segment.discontinuity) {
            flush(midi, offset);
            wraps_ = i > 0 || foldedAtBlockEnd_ ? wraps_ + 1 : 0;
            startAt(segment, controls.at(offset).pattern, tables, loop.lengthBeats);
            rebase_ = false;
        } else if (rebase_) {
            rebase(tables, loop.lengthBeats);
        }
        foldedAtBlockEnd_ = false;
        renderSegment(segment, tables, loop.lengthBeats, controls, midi, lastSample);
    }
    if (loop.wrapsAtBlockEnd) {
        flush(midi, lastSample);
        foldedAtBlockEnd_ = true;
    }
}

void DrumSequencerPlayer::renderSegment(const SequencerSegment& segment, const DrumSequencerTables& tables,
                                        double loopBeats, const DrumSequencerControlReader& controls,
                                        juce::MidiBuffer& midi, int lastSample) noexcept {
    if (!(segment.uEnd > segment.uStart) || !(segment.samplesPerUnit > 0.0))
        return;
    const Range range{segment.uStart, 1.0 / segment.samplesPerUnit, segment.sampleOffset, lastSample};
    for (;;) {
        const auto& candidates = *tableOf(tables, pattern_).candidates;
        const double passEnd = origin_ + static_cast<double>(pass_ + 1) * candidates.lengthBeats;
        const double end = std::min(segment.uEnd, passEnd);
        while (nextHit_ < candidates.hits.size() && passStart_ + candidates.hits[nextHit_].startBeat < end)
            decide(candidates.hits[nextHit_++], tables, range, controls);
        emitUntil(end, range, midi);
        reached_ = end;
        if (segment.uEnd < passEnd)
            return;

        // The loop end: the one place a new pick takes over.
        const int pick = controls.at(range.sampleOf(passEnd)).pattern;
        if (pick == pattern_) {
            setPass(pass_ + 1, candidates.lengthBeats);
            continue;
        }
        pattern_ = pick;
        origin_ = passEnd;
        const double length = tableOf(tables, pattern_).candidates->lengthBeats;
        setPass(0, length);
        passesPerLoop_ = passesIn(loopBeats, length);
    }
}

void DrumSequencerPlayer::decide(const DrumCandidateHit& hit, const DrumSequencerTables& tables, const Range& range,
                                 const DrumSequencerControlReader& controls) noexcept {
    const auto& table = tableOf(tables, pattern_);
    const auto now = controls.at(range.sampleOf(passStart_ + hit.startBeat));
    const auto& drum = table.drums[static_cast<std::size_t>(std::clamp(hit.pitch, 0, 127))];
    const double density = combinedDrumDensity(drum.density, now.density);
    if (!drumHitSounds(hit.rule, density, now.variation, tables.seed, pass()))
        return;

    const double length = table.candidates->lengthBeats;
    const double delay = addedSwingDelay(hit, now.swing, length);
    for (int i = 0; i < hit.numEvents; ++i) {
        auto event = table.candidates->events[static_cast<std::size_t>(hit.firstEvent + i)];
        event.chance = static_cast<std::uint8_t>(combinedDrumChance(event.chance, drum.chance, now.chance));
        if (!TimelineSnapshot::notePlays(event, pass()))
            return; // every event of a hit rolls the same
        const double start = event.startBeat + delay;
        const double end = std::min(event.endBeat + delay, length);
        if (end > start && passStart_ + start >= startedAt_)
            addPending({passStart_ + start, passStart_ + end, event.pitch, event.velocity, event.channel});
    }
}

void DrumSequencerPlayer::addPending(const Note& note) noexcept {
    if (numPending_ >= kMaxPending)
        return;
    int at = numPending_++;
    for (; at > 0 && pending_[(std::size_t)at - 1].start > note.start; --at)
        pending_[(std::size_t)at] = pending_[(std::size_t)at - 1];
    pending_[(std::size_t)at] = note;
}

// Note-offs first: a note ending where another of the same drum starts must not cut it.
void DrumSequencerPlayer::emitUntil(double end, const Range& range, juce::MidiBuffer& midi) noexcept {
    for (int i = numHeld_ - 1; i >= 0; --i) {
        const auto note = held_[(std::size_t)i];
        if (note.end >= end)
            continue;
        midi.addEvent(juce::MidiMessage::noteOff(note.channel, note.pitch), range.sampleOf(note.end));
        held_[(std::size_t)i] = held_[(std::size_t)--numHeld_];
    }
    int taken = 0;
    for (; taken < numPending_ && pending_[(std::size_t)taken].start < end; ++taken) {
        auto note = pending_[(std::size_t)taken];
        note.pitch = std::clamp(note.pitch, 0, 127);
        note.channel = std::clamp(note.channel, 1, 16);
        const bool endsHere = note.end < end;
        if (!endsHere && numHeld_ >= kMaxHeld)
            continue; // never start a note whose end could not be tracked
        midi.addEvent(juce::MidiMessage::noteOn(note.channel, note.pitch,
                                                static_cast<juce::uint8>(std::clamp(note.velocity, 1, 127))),
                      range.sampleOf(note.start));
        if (endsHere)
            midi.addEvent(juce::MidiMessage::noteOff(note.channel, note.pitch), range.sampleOf(note.end));
        else
            held_[(std::size_t)numHeld_++] = note;
    }
    std::move(pending_.begin() + taken, pending_.begin() + numPending_, pending_.begin());
    numPending_ -= taken;
}

} // namespace synth
