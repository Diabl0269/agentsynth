// Concern: tap tempo -- turning a run of taps into a BPM. Pure arithmetic over caller-supplied times, so it is
// unit-testable with no clock, transport or UI.
#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <optional>

namespace synth {

/** A series of taps. Each tap after the first yields a tempo: the mean of the last kMaxIntervals gaps between taps
 *  (every tap beyond that pushes the oldest out), so one early or late tap fades from the answer instead of fixing it.
 *  A gap of kResetAfterMs or more ends the series: that tap starts a new one and yields nothing. A tap closer than
 *  kMinGapMs to the last is ignored (a bounce: a doubled MIDI message or click). Message thread only.
 */
class TapTempo {
public:
    static constexpr double kResetAfterMs = 2000.0;
    static constexpr double kMinGapMs = 60.0;
    static constexpr std::size_t kMaxIntervals = 8;

    /** Registers a tap at `nowMs`; the tempo it gives, or nothing for a first tap or an ignored one. */
    std::optional<double> tap(double nowMs) {
        if (!taps_.empty()) {
            const double gap = nowMs - taps_.back();
            if (gap < 0.0 || gap >= kResetAfterMs) {
                reset();
            } else if (gap < kMinGapMs) {
                return std::nullopt;
            }
        }
        if (taps_.empty())
            ++seriesId_;
        taps_.push_back(nowMs);
        while (taps_.size() > kMaxIntervals + 1)
            taps_.pop_front();
        if (taps_.size() < 2)
            return std::nullopt;
        const double meanGapMs = (taps_.back() - taps_.front()) / (double)(taps_.size() - 1);
        return 60000.0 / meanGapMs;
    }

    /** True from a tap until the pause that ends its series (the next tap would start a new one). */
    bool isSeriesActive(double nowMs) const noexcept {
        return !taps_.empty() && nowMs - taps_.back() >= 0.0 && nowMs - taps_.back() < kResetAfterMs;
    }
    /** Counts the series started so far (0 before any tap); two taps of one series share an id. */
    int seriesId() const noexcept { return seriesId_; }
    /** True when the tap at `nowMs` joined or started a series (an ignored one did not). */
    bool tookTapAt(double nowMs) const noexcept { return !taps_.empty() && taps_.back() == nowMs; }
    /** How many taps the running series holds. */
    std::size_t tapCount() const noexcept { return taps_.size(); }

    void reset() noexcept { taps_.clear(); }

private:
    std::deque<double> taps_;
    int seriesId_ = 0;
};

} // namespace synth
