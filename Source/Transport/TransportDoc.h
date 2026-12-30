#pragma once

#include "Music/MusicalScale.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <optional>

namespace synth {

/** How finely a tempo change is placed: exact for every grid step, triplet and dotted value, and finer than a sample.
 */
constexpr int kTempoTicksPerBeat = 64 * 960;
/** The longest bar a time signature can make (64/1): no change lies further into its bar. */
constexpr double kMaxTempoOffsetBeats = 256.0;

/** Where a change sits: a bar (from 0) and how far past its bar line, in whole ticks. A plain bar number is that bar's
 *  line. */
struct TempoPosition {
    int bar = 0;
    int tick = 0;

    TempoPosition() = default;
    TempoPosition(int barToUse, double offsetBeats = 0.0) noexcept;

    bool onBarLine() const noexcept { return tick == 0; }
    double offsetBeats() const noexcept { return (double)tick / (double)kTempoTicksPerBeat; }
    /** One number per position, ascending along the song and below 2^48. */
    std::int64_t packed() const noexcept { return ((std::int64_t)bar << 24) + tick; }

    bool operator==(const TempoPosition& o) const noexcept { return bar == o.bar && tick == o.tick; }
    bool operator!=(const TempoPosition& o) const noexcept { return !(*this == o); }
    bool operator<(const TempoPosition& o) const noexcept { return packed() < o.packed(); }
};

/** A tempo change anywhere, and/or a time-signature change on a bar line. 0 in a field keeps the value in effect
 *  before it. */
struct TempoChange {
    int bar = 0; // 0-based bar index; bar 0 only with an offset (its line holds the song's own tempo and signature)
    double bpm = 0.0;
    int numerator = 0; // numerator and denominator are both set or both 0
    int denominator = 0;
    bool ramp = false;   // the tempo glides from the previous tempo into `bpm`, arriving here; needs a bpm
    double offset = 0.0; // beats after the bar line, in whole ticks; 0 is the bar line, the only place for a signature

    TempoPosition position() const noexcept { return {bar, offset}; }

    bool operator==(const TempoChange& o) const noexcept {
        return position() == o.position() && bpm == o.bpm && numerator == o.numerator && denominator == o.denominator &&
               ramp == o.ramp;
    }
};

constexpr int kMaxTempoChanges = 64;
/** The shortest punch range: a 1/16 beat, like the loop's shortest. */
constexpr double kMinPunchLengthBeats = 1.0 / 16.0;
constexpr int kMaxTempoChangeBar = 100000;

/** The song's changes, ascending, one per position. Fixed size so it crosses to the audio thread without
 *  allocating. */
struct TempoChangeList {
    std::array<TempoChange, kMaxTempoChanges> items{};
    int count = 0;

    bool operator==(const TempoChangeList& o) const noexcept {
        return count == o.count && std::equal(items.begin(), items.begin() + count, o.items.begin());
    }

    /** The change exactly at `position`, or null. */
    const TempoChange* at(TempoPosition position) const noexcept;
    /** The change exactly on `bar`'s line, or null. */
    const TempoChange* atBar(int bar) const noexcept { return at(bar); }
    void remove(TempoPosition position) noexcept;
    /** Adds or replaces the change at `change`'s position, keeping the order. False when the list is full. */
    bool put(const TempoChange& change) noexcept;
    /** Moves every offset onto its tick. */
    void quantise() noexcept;
};

/** True when every change is in range, past the song's start, ascending, changes something, a ramp sets a tempo and a
 *  time signature is on a bar line. */
bool isValidTempoChangeList(const TempoChangeList& changes) noexcept;

/** The transport state a project persists: tempo, time signature, their changes, loop, punch range and the song key.
 * Play state and position are deliberately not part of it. */
struct TransportDoc {
    double bpm = 120.0;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
    double loopStartBeat = 0.0;
    double loopEndBeat = 4.0;
    bool loopEnabled = false;
    /** The punch range: while `punchEnabled`, a take records only inside [punchStartBeat, punchEndBeat) and replaces
     *  what the clips there held. The range is kept while punch is off (like the loop's locators); a range of zero
     *  length means none is set. Message thread only: no audio thread reads it (a take freezes it at record-on). */
    double punchStartBeat = 0.0;
    double punchEndBeat = 0.0;
    bool punchEnabled = false;
    /** No value = the song has no key. */
    std::optional<MusicalScale> songKey;
    /** Tempo and time-signature changes along the song; bpm and timeSig* above are what bar 1 starts with. */
    TempoChangeList changes;

    juce::var toVar() const;

    /** All-or-nothing: returns false and leaves `*this` untouched unless `v` is a fully valid document. */
    bool fromVar(const juce::var& v);

    /** True when a punch range exists (kept even while punch is off). */
    bool hasPunchRange() const noexcept { return punchEndBeat - punchStartBeat >= kMinPunchLengthBeats; }
    /** True when a take should punch: switched on and a range exists. */
    bool punching() const noexcept { return punchEnabled && hasPunchRange(); }

    bool operator==(const TransportDoc& other) const noexcept;
    bool operator!=(const TransportDoc& other) const noexcept { return !(*this == other); }
};

} // namespace synth
