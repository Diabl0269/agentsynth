#pragma once

#include "ClashScanSession.h"
#include <functional>
#include <juce_events/juce_events.h>
#include <memory>

namespace synth {

/** Steps a ClashScanSession from a timer, a few milliseconds at a time (docs/architecture/audio-engine.md: why a render
 *  stays on the message thread). MESSAGE THREAD. Destroying it is how to cancel: the engine is itself again when the
 *  destructor returns, and `onComplete` never fires. */
class ClashScanRunner : private juce::Timer {
public:
    /** `readings` is empty (no levels) when the transport stopped under the scan. */
    using CompletionCallback = std::function<void(bool finished, ScanReadings readings)>;

    static constexpr double kBudgetMs = 12.0;
    static constexpr int kTickMs = 4;

    /** `onComplete` fires once, from a timer tick, after the engine is restored; it may destroy the runner. */
    ClashScanRunner(AudioEngine& engine, const std::vector<std::shared_ptr<ListenTap>>& taps,
                    const ClashScanOptions& options, CompletionCallback onComplete, double budgetMs = kBudgetMs);
    ~ClashScanRunner() override;

    double getProgress() const noexcept { return session_.getProgress(); }
    /** True while a tick renders or restores: nothing there is the user's doing, and destroying the runner would pull
     * the render out from under itself. */
    bool isRendering() const noexcept { return rendering_; }
    /** The longest tick so far, for a test to hold against the budget. */
    double getLongestTickMs() const noexcept { return longestTickMs_; }

private:
    void timerCallback() override;

    ClashScanSession session_;
    CompletionCallback onComplete_;
    double budgetMs_;
    double longestTickMs_ = 0.0;
    bool rendering_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClashScanRunner)
};

} // namespace synth
