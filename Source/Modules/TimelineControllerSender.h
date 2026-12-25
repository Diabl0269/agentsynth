#pragma once

#include "../Timeline/AutomationKernel.h"
#include "../Timeline/MidiControllers.h"
#include "../Transport/TransportService.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

// Audio thread: plays a Track In's controller curves as MIDI CC messages. A pure function of the block's position and
// the snapshot, so a locate or a loop wrap lands on the curve's value there with nothing to invalidate; it remembers
// only what it last sent, so a value goes out when it changes and everything goes back to rest when playback ends.
class TimelineControllerSender {
public:
    static constexpr int kStepSamples = 32; // how often a ramp is sampled
    static constexpr int kChannel = 1;

    TimelineControllerSender() noexcept { forget(); }

    /** Sends what changed over one block of `track`. Call before the block's notes are added. */
    void emitBlock(const synth::TimelineSnapshot& snapshot, const synth::TimelineSnapshot::TrackInfo& track,
                   const synth::BlockTimeInfo& info, double wrappedEndPpq, juce::MidiBuffer& midi) noexcept {
        releaseRemoved(snapshot, track, midi);
        const double beatsPerSample = info.beatsPerSample();
        if (!(beatsPerSample > 0.0) || info.numSamples <= 0)
            return;
        const bool wraps = info.loopWrapSample >= 0;
        const int wrapOffset = wraps ? juce::jlimit(0, info.numSamples, info.loopWrapSample) : info.numSamples;
        for (int i = track.firstCcLane; i < track.firstCcLane + track.numCcLanes; ++i) {
            const auto& lane = snapshot.ccLanes[static_cast<std::size_t>(i)];
            const auto* points = snapshot.ccPoints.data() + lane.firstPoint;
            emitRange(points, lane, midi, info.startPpq, wraps ? info.loopEndPpq : info.endPpq, 0, wrapOffset,
                      beatsPerSample);
            if (wraps && !info.wrapsAtBlockEnd)
                emitRange(points, lane, midi, info.loopStartPpq, wrappedEndPpq, wrapOffset, info.numSamples,
                          info.beatsPerSampleAfterWrap());
        }
    }

    /** Sends every controller that is away from rest back to it, then forgets all of them. */
    void release(juce::MidiBuffer& midi, int offset = 0) noexcept {
        if (!anySent_)
            return;
        for (int controller = 0; controller <= synth::kMaxClipController; ++controller)
            if (lastSent_[static_cast<std::size_t>(controller)] >= 0)
                send(midi, controller, synth::controllerDefaultValue(controller), offset);
        forget();
    }

    /** Forgets what was sent without sending anything, so the next block sends it again. */
    void forget() noexcept {
        lastSent_.fill(-1);
        anySent_ = false;
    }

private:
    void send(juce::MidiBuffer& midi, int controller, int value, int offset) noexcept {
        auto& last = lastSent_[static_cast<std::size_t>(controller)];
        if (last == value)
            return;
        midi.addEvent(juce::MidiMessage::controllerEvent(kChannel, controller, value), offset);
        last = static_cast<std::int16_t>(value);
        anySent_ = true;
    }

    // A curve deleted (or its clip muted or removed) while playing leaves its receiver at rest, not stuck.
    void releaseRemoved(const synth::TimelineSnapshot& snapshot, const synth::TimelineSnapshot::TrackInfo& track,
                        juce::MidiBuffer& midi) noexcept {
        if (!anySent_)
            return;
        std::array<bool, synth::kMaxClipController + 1> present{};
        for (int i = track.firstCcLane; i < track.firstCcLane + track.numCcLanes; ++i)
            present[static_cast<std::size_t>(snapshot.ccLanes[static_cast<std::size_t>(i)].controller)] = true;
        for (int controller = 0; controller <= synth::kMaxClipController; ++controller) {
            auto& last = lastSent_[static_cast<std::size_t>(controller)];
            if (last >= 0 && !present[static_cast<std::size_t>(controller)]) {
                send(midi, controller, synth::controllerDefaultValue(controller), 0);
                last = -1;
            }
        }
    }

    // Samples [from, to) of the block, whose first beat is `startBeat`: every kStepSamples, and exactly on each point,
    // so a jump written on a note's beat is heard by that note.
    void emitRange(const synth::TimelineSnapshot::Point* points, const synth::TimelineSnapshot::CcLaneInfo& lane,
                   juce::MidiBuffer& midi, double startBeat, double endBeat, int from, int to,
                   double beatsPerSample) noexcept {
        if (!(endBeat > startBeat) || to <= from)
            return;
        synth::AutomationCursor cursor;
        const double rest = static_cast<double>(synth::controllerDefaultValue(lane.controller));
        const auto at = [&](double beat, int offset) {
            const double value = beat < points[0].beat
                                     ? rest
                                     : synth::AutomationKernel::evaluate(points, lane.numPoints, beat, rest, cursor);
            send(midi, lane.controller, juce::jlimit(0, 127, static_cast<int>(std::lround(value))), offset);
        };
        int next = 0;
        while (next < lane.numPoints && points[next].beat <= startBeat)
            ++next;
        int offset = from;
        at(startBeat, offset);
        for (int grid = (from / kStepSamples + 1) * kStepSamples; offset < to;) {
            int pointOffset = to;
            if (next < lane.numPoints && points[next].beat < endBeat)
                pointOffset = from + static_cast<int>(juce::jlimit<long long>(
                                         0, to - from, std::llround((points[next].beat - startBeat) / beatsPerSample)));
            if (pointOffset <= grid && pointOffset < to) {
                offset = juce::jmax(offset, pointOffset);
                at(points[next++].beat, offset);
                if (pointOffset == grid)
                    grid += kStepSamples;
                continue;
            }
            if (grid >= to)
                break;
            offset = grid;
            at(startBeat + static_cast<double>(offset - from) * beatsPerSample, offset);
            grid += kStepSamples;
        }
    }

    std::array<std::int16_t, 128> lastSent_{}; // -1 = nothing sent
    bool anySent_ = false;
};
