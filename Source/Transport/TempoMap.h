#pragma once

#include "TransportDoc.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace synth {

/** A run of bars with one tempo and one time signature. */
struct TempoSegment {
    double startBeat = 0.0;
    double startSeconds = 0.0;
    int startBar = 0;
    double bpm = 120.0;
    int numerator = 4;
    int denominator = 4;

    // A beat is always a quarter note, whatever the denominator says.
    double beatsPerBar() const noexcept {
        const double beats = (double)numerator * 4.0 / (double)std::max(1, denominator);
        return beats > 0.0 ? beats : 4.0;
    }
    double secondsPerBeat() const noexcept { return 60.0 / (bpm > 0.0 ? bpm : 120.0); }
};

/** The song's tempo and meter laid out along the timeline: beats, bars and seconds converted through every change.
 *  Plain data with no allocation, so the audio thread can rebuild and read its own copy. */
class TempoMapData {
public:
    TempoMapData() = default;
    TempoMapData(double bpm, int numerator, int denominator, const TempoChangeList& changes = {}) noexcept {
        rebuild(bpm, numerator, denominator, changes);
    }

    void rebuild(double bpm, int numerator, int denominator, const TempoChangeList& changes) noexcept {
        segments_[0] = {0.0, 0.0, 0, bpm > 0.0 ? bpm : 120.0, numerator, denominator};
        count_ = 1;
        tempoChanges_ = false;
        meterChanges_ = false;
        for (int i = 0; i < changes.count && i < kMaxTempoChanges; ++i) {
            const auto& change = changes.items[(std::size_t)i];
            const auto& last = segments_[(std::size_t)count_ - 1];
            if (change.bar <= last.startBar)
                continue;
            const double beats = (double)(change.bar - last.startBar) * last.beatsPerBar();
            TempoSegment next = last;
            next.startBeat = last.startBeat + beats;
            next.startSeconds = last.startSeconds + beats * last.secondsPerBeat();
            next.startBar = change.bar;
            if (change.bpm > 0.0)
                next.bpm = change.bpm;
            if (change.numerator > 0 && change.denominator > 0) {
                next.numerator = change.numerator;
                next.denominator = change.denominator;
            }
            tempoChanges_ = tempoChanges_ || next.bpm != last.bpm;
            meterChanges_ = meterChanges_ || next.beatsPerBar() != last.beatsPerBar();
            segments_[(std::size_t)count_++] = next;
        }
    }

    int segmentCount() const noexcept { return count_; }
    const TempoSegment& segment(int index) const noexcept { return segments_[(std::size_t)index]; }
    /** True when the tempo differs somewhere along the song. */
    bool hasTempoChanges() const noexcept { return tempoChanges_; }
    /** True when a bar's length differs somewhere along the song. */
    bool hasMeterChanges() const noexcept { return meterChanges_; }

    const TempoSegment& segmentAtBeat(double beat) const noexcept {
        int i = count_ - 1;
        while (i > 0 && beat < segments_[(std::size_t)i].startBeat - kBeatEpsilon)
            --i;
        return segments_[(std::size_t)i];
    }

    double secondsFromBeat(double beat) const noexcept {
        const auto& s = segmentAtBeat(beat);
        return s.startSeconds + (beat - s.startBeat) * s.secondsPerBeat();
    }

    double beatFromSeconds(double seconds) const noexcept {
        int i = count_ - 1;
        while (i > 0 && seconds < segments_[(std::size_t)i].startSeconds)
            --i;
        const auto& s = segments_[(std::size_t)i];
        return s.startBeat + (seconds - s.startSeconds) / s.secondsPerBeat();
    }

    /** The one tempo that covers [startBeat, endBeat) in the same time; the tempo at startBeat for an empty range. */
    double averageBpm(double startBeat, double endBeat) const noexcept {
        if (!tempoChanges_ || !(endBeat > startBeat))
            return segmentAtBeat(startBeat).bpm;
        const double seconds = secondsFromBeat(endBeat) - secondsFromBeat(startBeat);
        return seconds > 0.0 ? (endBeat - startBeat) * 60.0 / seconds : segmentAtBeat(startBeat).bpm;
    }

    /** True when the tempo does not change inside (startBeat, endBeat). */
    bool singleTempoIn(double startBeat, double endBeat) const noexcept {
        const double bpm = segmentAtBeat(startBeat).bpm;
        for (int i = 1; i < count_; ++i) {
            const auto& s = segments_[(std::size_t)i];
            if (s.startBeat > startBeat + kBeatEpsilon && s.startBeat < endBeat - kBeatEpsilon && s.bpm != bpm)
                return false;
        }
        return true;
    }

    /** 0-based index of the bar holding `beat`. */
    std::int64_t barAtBeat(double beat) const noexcept {
        const auto& s = segmentAtBeat(beat);
        return (std::int64_t)s.startBar +
               (std::int64_t)std::floor((beat - s.startBeat) / s.beatsPerBar() + kBeatEpsilon);
    }

    const TempoSegment& segmentAtBar(std::int64_t bar) const noexcept {
        int i = count_ - 1;
        while (i > 0 && bar < segments_[(std::size_t)i].startBar)
            --i;
        return segments_[(std::size_t)i];
    }

    double beatOfBar(std::int64_t bar) const noexcept {
        const auto& s = segmentAtBar(bar);
        return s.startBeat + (double)(bar - s.startBar) * s.beatsPerBar();
    }

private:
    static constexpr double kBeatEpsilon = 1.0e-9;

    std::array<TempoSegment, kMaxTempoChanges + 1> segments_{};
    int count_ = 1;
    bool tempoChanges_ = false;
    bool meterChanges_ = false;
};

/** Calls fn(barIndex, barStartBeat, beatsPerBar) for every bar from the one before `startBeat` to the one after
 *  `endBeat`. `map` may be null; without a meter change every bar is `uniformBeatsPerBar` long. */
template <typename Fn>
void forEachBar(const TempoMapData* map, double uniformBeatsPerBar, double startBeat, double endBeat, Fn&& fn) {
    const bool varying = map != nullptr && map->hasMeterChanges();
    const auto first =
        (varying ? map->barAtBeat(startBeat) : (std::int64_t)std::floor(startBeat / uniformBeatsPerBar)) - 1;
    const auto last = (varying ? map->barAtBeat(endBeat) : (std::int64_t)std::ceil(endBeat / uniformBeatsPerBar)) + 1;
    for (std::int64_t bar = first; bar <= last; ++bar) {
        if (varying)
            fn(bar, map->beatOfBar(bar), map->segmentAtBar(bar).beatsPerBar());
        else
            fn(bar, (double)bar * uniformBeatsPerBar, uniformBeatsPerBar);
    }
}

/** secondsFromBeat(to) - secondsFromBeat(from), for headers that only forward-declare TempoMapData. */
double secondsBetweenBeats(const TempoMapData& map, double fromBeat, double toBeat) noexcept;
/** hasTempoChanges(), for the same headers. */
bool tempoMapVaries(const TempoMapData& map) noexcept;

// The seam every sample/beat conversion goes through. Exactly two methods; beats are the canonical unit.
class TempoMap {
public:
    virtual ~TempoMap() = default;

    virtual double beatFromSample(std::int64_t samplePosition) const noexcept = 0;
    virtual std::int64_t sampleFromBeat(double beat) const noexcept = 0;
};

// A single constant BPM at a fixed sample rate.
class ConstantTempoMap : public TempoMap {
public:
    ConstantTempoMap() = default;
    ConstantTempoMap(double bpmToUse, double sampleRateToUse) noexcept
        : bpm(bpmToUse)
        , sampleRate(sampleRateToUse) {}

    void setBpm(double newBpm) noexcept { bpm = newBpm; }
    void setSampleRate(double newSampleRate) noexcept { sampleRate = newSampleRate; }
    double getBpm() const noexcept { return bpm; }
    double getSampleRate() const noexcept { return sampleRate; }

    double beatFromSample(std::int64_t samplePosition) const noexcept override {
        return (double)samplePosition * bpm / (60.0 * sampleRate);
    }

    std::int64_t sampleFromBeat(double beat) const noexcept override {
        return (std::int64_t)std::llround(beat * 60.0 * sampleRate / bpm);
    }

private:
    double bpm = 120.0;
    double sampleRate = 44100.0;
};

// The transport's map: the song's tempo, meter and their changes at a fixed sample rate. Mutable only from the
// audio thread (TransportService applies commands while ticking). Without a change it computes exactly what
// ConstantTempoMap computes.
class PiecewiseTempoMap : public TempoMap {
public:
    void setSampleRate(double newSampleRate) noexcept { sampleRate = newSampleRate; }
    double getSampleRate() const noexcept { return sampleRate; }
    void setData(double bpm, int numerator, int denominator, const TempoChangeList& changes) noexcept {
        data_.rebuild(bpm, numerator, denominator, changes);
    }
    const TempoMapData& data() const noexcept { return data_; }

    double beatFromSample(std::int64_t samplePosition) const noexcept override {
        if (!data_.hasTempoChanges())
            return (double)samplePosition * data_.segment(0).bpm / (60.0 * sampleRate);
        return data_.beatFromSeconds((double)samplePosition / sampleRate);
    }

    std::int64_t sampleFromBeat(double beat) const noexcept override {
        if (!data_.hasTempoChanges())
            return (std::int64_t)std::llround(beat * 60.0 * sampleRate / data_.segment(0).bpm);
        return (std::int64_t)std::llround(data_.secondsFromBeat(beat) * sampleRate);
    }

private:
    TempoMapData data_;
    double sampleRate = 44100.0;
};

} // namespace synth
