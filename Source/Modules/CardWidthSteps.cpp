// CardWidthSteps.cpp -- the card width steps and the pure rules over them (docs/layout/card-width-steps.md).
#include "CardWidthSteps.h"
#include <algorithm>
#include <cmath>

namespace synth::cardwidth {

bool isStep(double step) noexcept {
    return std::any_of(kSteps.begin(), kSteps.end(), [step](double s) { return s == step; });
}

int stepWidthPx(double step) noexcept { return static_cast<int>(std::lround(step * kColumnPx)); }

double smallestStepFitting(int widthPx) noexcept {
    for (const double step : kSteps)
        if (stepWidthPx(step) >= widthPx)
            return step;
    return kSteps.back();
}

double snapToStep(int widthPx, int minWidthPx) noexcept {
    const double floorStep = smallestStepFitting(minWidthPx);
    double best = kSteps.back();
    int bestDistance = 1 << 30;
    for (const double step : kSteps) {
        if (step < floorStep)
            continue;
        const int distance = std::abs(stepWidthPx(step) - widthPx);
        if (distance < bestDistance) {
            best = step;
            bestDistance = distance;
        }
    }
    return best;
}

double stepBy(double current, int direction, int minWidthPx) noexcept {
    // A value that is no step (it cannot be stored) starts from the nearest one.
    const double from = isStep(current) ? current : snapToStep(stepWidthPx(current), 0);
    const auto indexOf = [](double step) {
        return static_cast<int>(std::find(kSteps.begin(), kSteps.end(), step) - kSteps.begin());
    };
    const int next = std::clamp(indexOf(from) + (direction > 0 ? 1 : -1), 0, static_cast<int>(kSteps.size()) - 1);
    return kSteps[static_cast<size_t>(std::max(next, indexOf(smallestStepFitting(minWidthPx))))];
}

int widthFor(int contentWidthPx, const std::optional<double>& step) noexcept {
    return step.has_value() ? std::max(contentWidthPx, stepWidthPx(*step)) : contentWidthPx;
}

std::optional<double> stepAfterEdit(const std::optional<double>& stored, int needBeforePx, int needAfterPx) noexcept {
    if (needBeforePx == needAfterPx)
        return stored;
    if (needAfterPx > needBeforePx && stored.has_value() && stepWidthPx(*stored) >= needAfterPx)
        return stored; // growing into a width the person already gave the card
    if (needAfterPx < needBeforePx && !stored.has_value())
        return std::nullopt; // an automatic width already follows its content down
    return smallestStepFitting(needAfterPx);
}

} // namespace synth::cardwidth
