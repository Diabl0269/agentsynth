#pragma once

#include "Music/MusicalScale.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <juce_core/juce_core.h>
#include <optional>

namespace synth {

/** A tempo and/or time-signature change at the start of one bar. 0 in a field keeps the value in effect before it. */
struct TempoChange {
    int bar = 0; // 0-based bar index; 1 or later (bar 0 is the song's own tempo and time signature)
    double bpm = 0.0;
    int numerator = 0; // numerator and denominator are both set or both 0
    int denominator = 0;
    bool ramp = false; // the tempo glides from the previous tempo into `bpm`, arriving at `bar`; needs a bpm

    bool operator==(const TempoChange& o) const noexcept {
        return bar == o.bar && bpm == o.bpm && numerator == o.numerator && denominator == o.denominator &&
               ramp == o.ramp;
    }
};

constexpr int kMaxTempoChanges = 64;
/** The shortest punch range: a 1/16 beat, like the loop's shortest. */
constexpr double kMinPunchLengthBeats = 1.0 / 16.0;
constexpr int kMaxTempoChangeBar = 100000;

/** The song's changes, ascending by bar, one per bar. Fixed size so it crosses to the audio thread without
 *  allocating. */
struct TempoChangeList {
    std::array<TempoChange, kMaxTempoChanges> items{};
    int count = 0;

    bool operator==(const TempoChangeList& o) const noexcept {
        return count == o.count && std::equal(items.begin(), items.begin() + count, o.items.begin());
    }

    const TempoChange* atBar(int bar) const noexcept {
        for (int i = 0; i < count; ++i)
            if (items[(std::size_t)i].bar == bar)
                return &items[(std::size_t)i];
        return nullptr;
    }

    void remove(int bar) noexcept {
        int out = 0;
        for (int i = 0; i < count; ++i)
            if (items[(std::size_t)i].bar != bar)
                items[(std::size_t)out++] = items[(std::size_t)i];
        count = out;
    }

    /** Adds or replaces the change at `change.bar`, keeping the order. False when the list is full. */
    bool put(const TempoChange& change) noexcept {
        remove(change.bar);
        if (count >= kMaxTempoChanges)
            return false;
        int at = count;
        while (at > 0 && items[(std::size_t)at - 1].bar > change.bar) {
            items[(std::size_t)at] = items[(std::size_t)at - 1];
            --at;
        }
        items[(std::size_t)at] = change;
        ++count;
        return true;
    }
};

/** True when every change is in range, on its own bar from bar 2 on, ascending, changes something, and a ramp sets a
 *  tempo. */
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
