#pragma once

#include "TransportDoc.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace synth {

/** A stretch of the song with one time signature and either one tempo or a tempo ramping linearly in beats from `bpm`
 * at its start to `endBpm` at its end. */
struct TempoSegment {
    double startBeat = 0.0;
    double startSeconds = 0.0;
    int startBar = 0;
    double bpm = 120.0;       // the tempo at the segment's start
    double endBpm = 120.0;    // the tempo it reaches at its end; == bpm when it does not ramp
    double lengthBeats = 0.0; // 0 for the last segment, which runs on at `bpm`
    int numerator = 4;
    int denominator = 4;
    double barBeat = 0.0; // the beat of startBar's bar line: startBeat, or before it when the segment starts mid-bar

    bool startsOnBarLine() const noexcept { return startBeat == barBeat; }
    // A beat is always a quarter note, whatever the denominator says.
    double beatsPerBar() const noexcept {
        const double beats = (double)numerator * 4.0 / (double)std::max(1, denominator);
        return beats > 0.0 ? beats : 4.0;
    }
    /** The seconds per beat at the segment's start. */
    double secondsPerBeat() const noexcept { return 60.0 / (bpm > 0.0 ? bpm : 120.0); }
    bool ramps() const noexcept { return lengthBeats > 0.0 && endBpm != bpm; }
    /** bpm per beat along a ramp; 0 when it holds one tempo. */
    double slope() const noexcept { return ramps() ? (endBpm - bpm) / lengthBeats : 0.0; }
    double bpmAt(double beat) const noexcept {
        return ramps() ? bpm + slope() * std::clamp(beat - startBeat, 0.0, lengthBeats) : bpm;
    }
    /** Seconds from the segment's start to `beat`, which lies inside the segment. */
    double secondsTo(double beat) const noexcept {
        const double db = beat - startBeat;
        if (!ramps())
            return db * secondsPerBeat();
        // dt/db = 60 / bpm(b) with bpm linear in b: t = 60/k * ln(1 + k*db/bpm).
        const double k = slope();
        return 60.0 / k * std::log1p(k * db / bpm);
    }
    /** The beats from the segment's start after `seconds`; the inverse of secondsTo. */
    double beatsAfter(double seconds) const noexcept {
        if (!ramps())
            return seconds / secondsPerBeat();
        const double k = slope();
        const double arg = k * seconds / 60.0;
        return bpm / k * std::expm1(arg);
    }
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
        const double first = bpm > 0.0 ? bpm : 120.0;
        segments_[0] = {0.0, 0.0, 0, first, first, 0.0, numerator, denominator, 0.0};
        count_ = 1;
        meterChanges_ = false;
        // The tempo each segment's own change asks for (0: it only changes the meter) and whether it ramps into it.
        std::array<double, kMaxTempoChanges + 1> target{};
        std::array<bool, kMaxTempoChanges + 1> rampsIn{};
        target[0] = first;
        layOutBars(changes, target, rampsIn);
        assignTempos(target, rampsIn);
        integrateSeconds();
    }

    int segmentCount() const noexcept { return count_; }
    const TempoSegment& segment(int index) const noexcept { return segments_[(std::size_t)index]; }
    /** True when the tempo differs somewhere along the song (a jump or a ramp). */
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
        return s.startSeconds + s.secondsTo(beat);
    }

    /** The tempo playing at `beat`, inside a ramp too. */
    double bpmAtBeat(double beat) const noexcept { return segmentAtBeat(beat).bpmAt(beat); }

    double beatFromSeconds(double seconds) const noexcept {
        int i = count_ - 1;
        while (i > 0 && seconds < segments_[(std::size_t)i].startSeconds)
            --i;
        const auto& s = segments_[(std::size_t)i];
        return s.startBeat + s.beatsAfter(seconds - s.startSeconds);
    }

    /** The one tempo that covers [startBeat, endBeat) in the same time; the tempo at startBeat for an empty range. */
    double averageBpm(double startBeat, double endBeat) const noexcept {
        if (!tempoChanges_ || !(endBeat > startBeat))
            return bpmAtBeat(startBeat);
        const double seconds = secondsFromBeat(endBeat) - secondsFromBeat(startBeat);
        return seconds > 0.0 ? (endBeat - startBeat) * 60.0 / seconds : bpmAtBeat(startBeat);
    }

    /** True when the tempo does not change inside (startBeat, endBeat): no jump and no ramp there. */
    bool singleTempoIn(double startBeat, double endBeat) const noexcept {
        const auto& here = segmentAtBeat(startBeat);
        if (here.ramps() && startBeat < here.startBeat + here.lengthBeats - kBeatEpsilon &&
            endBeat > startBeat + kBeatEpsilon)
            return false;
        const double bpm = here.bpmAt(startBeat);
        for (int i = 1; i < count_; ++i) {
            const auto& s = segments_[(std::size_t)i];
            if (s.startBeat > startBeat + kBeatEpsilon && s.startBeat < endBeat - kBeatEpsilon &&
                (s.bpm != bpm || s.ramps()))
                return false;
        }
        return true;
    }

    /** 0-based index of the bar holding `beat`. */
    std::int64_t barAtBeat(double beat) const noexcept {
        const auto& s = segmentAtBeat(beat);
        return (std::int64_t)s.startBar + (std::int64_t)std::floor((beat - s.barBeat) / s.beatsPerBar() + kBeatEpsilon);
    }

    const TempoSegment& segmentAtBar(std::int64_t bar) const noexcept {
        int i = count_ - 1;
        while (i > 0 && bar < segments_[(std::size_t)i].startBar)
            --i;
        return segments_[(std::size_t)i];
    }

    double beatOfBar(std::int64_t bar) const noexcept {
        const auto& s = segmentAtBar(bar);
        return s.barBeat + (double)(bar - s.startBar) * s.beatsPerBar();
    }

    /** Where a change at `position` takes effect: its offset past the bar line, kept just inside its bar when an
     *  earlier signature change has made that bar shorter. The one rule the map, the lane and the ruler share. */
    double beatOf(TempoPosition position) const noexcept {
        const double inside = segmentAtBar(position.bar).beatsPerBar() - 1.0 / kTempoTicksPerBeat;
        return beatOfBar(position.bar) + std::min(position.offsetBeats(), inside);
    }

    /** The bar and tick nearest `beat`; within half a tick of a bar line it is that line. */
    TempoPosition positionOf(double beat) const noexcept {
        const double inSong = std::max(0.0, beat);
        const auto bar = std::min<std::int64_t>(barAtBeat(inSong), kMaxTempoChangeBar);
        const TempoPosition here((int)bar, inSong - beatOfBar(bar));
        const double length = segmentAtBar(bar).beatsPerBar();
        if (here.tick < std::lround(length * kTempoTicksPerBeat))
            return here;
        return bar < kMaxTempoChangeBar ? TempoPosition((int)bar + 1)
                                        : TempoPosition((int)bar, length - 1.0 / kTempoTicksPerBeat);
    }

private:
    static constexpr double kBeatEpsilon = 1.0e-9;

    // Bar positions in beats depend on the meter alone, so they are laid out before any tempo is known.
    void layOutBars(const TempoChangeList& changes, std::array<double, kMaxTempoChanges + 1>& target,
                    std::array<bool, kMaxTempoChanges + 1>& rampsIn) noexcept {
        for (int i = 0; i < changes.count && i < kMaxTempoChanges; ++i) {
            const auto& change = changes.items[(std::size_t)i];
            const auto& last = segments_[(std::size_t)count_ - 1];
            const double startBeat = beatOf(change.position());
            if (startBeat < last.startBeat || startBeat == 0.0)
                continue;
            if (startBeat == last.startBeat) { // two offsets past the end of a shortened bar: the later one wins
                target[(std::size_t)count_ - 1] = change.bpm > 0.0 ? change.bpm : 0.0;
                rampsIn[(std::size_t)count_ - 1] = change.bpm > 0.0 && change.ramp;
                continue;
            }
            TempoSegment next = last;
            next.startBeat = startBeat;
            next.barBeat = beatOfBar(change.bar);
            next.startBar = change.bar;
            if (change.numerator > 0 && change.denominator > 0) {
                next.numerator = change.numerator;
                next.denominator = change.denominator;
            }
            meterChanges_ = meterChanges_ || next.beatsPerBar() != last.beatsPerBar();
            target[(std::size_t)count_] = change.bpm > 0.0 ? change.bpm : 0.0;
            rampsIn[(std::size_t)count_] = change.bpm > 0.0 && change.ramp;
            segments_[(std::size_t)count_++] = next;
        }
        for (int i = 0; i + 1 < count_; ++i)
            segments_[(std::size_t)i].lengthBeats =
                segments_[(std::size_t)i + 1].startBeat - segments_[(std::size_t)i].startBeat;
        segments_[(std::size_t)count_ - 1].lengthBeats = 0.0;
    }

    // From each tempo point to the next: held, or (when the next one ramps in) linear in beats across every segment
    // between them, meter-only changes included.
    void assignTempos(const std::array<double, kMaxTempoChanges + 1>& target,
                      const std::array<bool, kMaxTempoChanges + 1>& rampsIn) noexcept {
        tempoChanges_ = false;
        int from = 0;
        while (from < count_) {
            int to = from + 1;
            while (to < count_ && target[(std::size_t)to] <= 0.0)
                ++to;
            const double startBpm = target[(std::size_t)from];
            const bool ramp = to < count_ && rampsIn[(std::size_t)to] && target[(std::size_t)to] != startBpm;
            const double endBpm = to < count_ ? target[(std::size_t)to] : startBpm;
            const double beat0 = segments_[(std::size_t)from].startBeat;
            const double span = to < count_ ? segments_[(std::size_t)to].startBeat - beat0 : 0.0;
            const auto at = [&](double beat) {
                return ramp && span > 0.0 ? startBpm + (endBpm - startBpm) * (beat - beat0) / span : startBpm;
            };
            for (int i = from; i < to; ++i) {
                auto& seg = segments_[(std::size_t)i];
                seg.bpm = at(seg.startBeat);
                seg.endBpm = i + 1 < count_ ? at(segments_[(std::size_t)i + 1].startBeat) : seg.bpm;
            }
            if (to < count_ && (ramp || endBpm != startBpm))
                tempoChanges_ = true;
            from = to;
        }
    }

    void integrateSeconds() noexcept {
        for (int i = 1; i < count_; ++i) {
            const auto& last = segments_[(std::size_t)i - 1];
            segments_[(std::size_t)i].startSeconds =
                last.startSeconds + last.secondsTo(segments_[(std::size_t)i].startBeat);
        }
    }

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
