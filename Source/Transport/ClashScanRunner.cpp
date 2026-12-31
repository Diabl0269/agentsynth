#include "ClashScanRunner.h"

#include <algorithm>
#include <utility>

namespace synth {

ClashScanRunner::ClashScanRunner(AudioEngine& engine, const std::vector<std::shared_ptr<ListenTap>>& taps,
                                 const ClashScanOptions& options, CompletionCallback onComplete, double budgetMs)
    : session_(engine, taps, options)
    , onComplete_(std::move(onComplete))
    , budgetMs_(budgetMs) {
    startTimer(kTickMs);
}

ClashScanRunner::~ClashScanRunner() { stopTimer(); }

void ClashScanRunner::timerCallback() {
    const double from = juce::Time::getMillisecondCounterHiRes();
    rendering_ = true;
    session_.step(budgetMs_);
    if (session_.isDone())
        session_.restore(); // its transport commands are not the user's either
    rendering_ = false;
    longestTickMs_ = std::max(longestTickMs_, juce::Time::getMillisecondCounterHiRes() - from);
    if (!session_.isDone())
        return;
    stopTimer();
    const bool finished = !session_.lostTransport();
    auto readings = finished ? session_.takeReadings() : ScanReadings{};
    const auto onComplete = std::move(onComplete_); // it may destroy this
    onComplete(finished, std::move(readings));
}

} // namespace synth
