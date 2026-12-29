#pragma once

#include <cstdint>

namespace synth {

/** One voice's shortest-note countdown: a release asked for before the note has played its minimum length waits.
 *
 *  Counted in samples from the note's own trigger, never in blocks. Nothing is queued: a new trigger restarts the
 *  countdown and forgets a waiting release, so an earlier key-up can never cut a later note. With a length of 0 a
 *  release is due on the sample it is asked for. Audio thread only.
 */
class MinimumLength {
public:
    /** A note started on this sample and plays for at least `samples`. */
    void trigger(std::int64_t samples) noexcept {
        left_ = samples > 0 ? samples : 0;
        releaseWaiting_ = false;
    }

    /** The key or gate that was holding the note is up. */
    void keyUp() noexcept { releaseWaiting_ = true; }

    /** Call once per sample, after that sample's events; true on the sample the envelope must release. */
    bool advance() noexcept {
        if (left_ > 0) {
            --left_;
            return false;
        }
        const bool due = releaseWaiting_;
        releaseWaiting_ = false;
        return due;
    }

    /** Ends the minimum now (transport stop, all notes off): a waiting release is due on the next advance(). */
    void cut() noexcept { left_ = 0; }

    void reset() noexcept {
        left_ = 0;
        releaseWaiting_ = false;
    }

    /** True while the countdown runs or a release waits, i.e. a later sample may still change the envelope. */
    bool isPending() const noexcept { return left_ > 0 || releaseWaiting_; }

private:
    std::int64_t left_ = 0;
    bool releaseWaiting_ = false;
};

} // namespace synth
