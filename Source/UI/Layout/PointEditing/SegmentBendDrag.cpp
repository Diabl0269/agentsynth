#include "SegmentBendDrag.h"
#include "Timeline/AutomationKernel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kFlatSegmentPx = 0.5;
constexpr double kMaxT = (double)synth::kMaxLaneTension;
// The kernel shapes x^gamma with gamma = 2^(2t), so the curve sits at 0.5^gamma of the way at the half-way beat.
double gammaFor(double tension) { return std::exp2(2.0 * std::clamp(tension, -kMaxT, kMaxT)); }

// The tension whose curve passes the fraction `p` (0..1, exclusive) of the way to the end value at beat fraction xp.
double tensionThrough(double p, double xp) {
    return std::clamp(std::log2(std::log(p) / std::log(xp)) / 2.0, -kMaxT, kMaxT);
}
} // namespace

// A rising segment's positive bend pulls the curve toward the end value, which is higher: the pixel delta is negative
// when the pointer goes up, so the sign flips it. A falling segment's end value is lower, so it does not.
float upwardBendSign(double startValue, double endValue) { return endValue >= startValue ? -1.0f : 1.0f; }

double midFractionForTension(float tension) { return std::pow(0.5, gammaFor(tension)); }

double minMidFraction() { return midFractionForTension(synth::kMaxLaneTension); }
double maxMidFraction() { return midFractionForTension(-synth::kMaxLaneTension); }

float tensionForMidFraction(double fraction) {
    const double f = std::clamp(fraction, minMidFraction(), maxMidFraction());
    const double gamma = std::log(f) / std::log(0.5);
    return (float)std::clamp(std::log2(gamma) / 2.0, -kMaxT, kMaxT);
}

namespace {
// The curve's average level over the segment, 0 at the start value and 1 at the end value: the mean of x^g is 1/(g+1).
double areaOf(double tension) { return 1.0 / (gammaFor(tension) + 1.0); }
double tensionOfArea(double area) {
    const double gamma = 1.0 / std::clamp(area, 1e-12, 1.0 - 1e-12) - 1.0;
    return std::clamp(std::log2(gamma) / 2.0, -kMaxT, kMaxT);
}

// A step is left only kHoldExitPx past its row's slack, and the curve hands over to it at the limit there: the rows
// between the end row and this distance draw the limit (or the step).
constexpr double kPlateauPx = kEndRowSlackPx + kHoldExitPx;
// No pixel of a drag moves the drawn line by more than this many times the side's even share (the whole change from
// the press's shape to the end's step over the pixels from the press to that row).
constexpr double kMaxSpeedShare = 3.0;
constexpr double kEaseSearchStepPx = 0.25;
constexpr int kBlendSamples = 256;

// The area of the curve that passes under the pointer `along` pixels from the start row (the closed form), and how
// fast it changes per pixel there (0 where the tension is at its limit).
double followArea(double along, double span, double xp) {
    return areaOf(tensionThrough(std::clamp(along / span, 1e-12, 1.0 - 1e-12), xp));
}
double followSlope(double along, double span, double xp) {
    const double p = std::clamp(along / span, 1e-12, 1.0 - 1e-12);
    const double lnXp = std::log(xp);
    const double gamma = std::log(p) / lnXp;
    if (gamma >= gammaFor(kMaxT) || gamma <= gammaFor(-kMaxT))
        return 0.0;
    return 1.0 / ((1.0 + gamma) * (1.0 + gamma) * p * -lnXp * span);
}

// The ease beside one end: the curve's distance in area from that end's limit, a*d + b*d*d at d pixels from the
// plateau, meeting the followed curve at d = length with its value and its speed (so the speed never steps), its speed
// changing evenly along the way. It is the shortest such ease (from the step zone's minimum) whose speed stays within
// maxSpeed, so the curve passes under the pointer on as many rows as it can. `gap(d)` and `slope(d)` are the followed
// curve's distance from the limit and its speed d pixels from the plateau. When no length within reach keeps the
// bound, the whole stretch eases linearly.
struct EaseFit {
    double length = 0.0;
    double a = 0.0;
    double b = 0.0;
};

template <class Gap, class Slope>
EaseFit fitEase(const Gap& gap, const Slope& slope, double maxLength, double maxSpeed) {
    if (maxLength <= 0.0)
        return {};
    for (double d = std::min(kStepZonePx - kPlateauPx, maxLength);; d = std::min(d + kEaseSearchStepPx, maxLength)) {
        const double g = gap(d);
        const double s = slope(d);
        const double a = 2.0 * g / d - s;
        if (s > 0.0 && a >= 0.0 && std::max(a, s) <= maxSpeed)
            return {d, a, (s * d - g) / (d * d)};
        if (d >= maxLength)
            break;
    }
    return {maxLength, gap(maxLength) / maxLength, 0.0};
}
} // namespace

LaneBendDrag::LaneBendDrag(double startY, double endY, float tension, LaneBendKind was, double xp, double pressY,
                           double /*topY*/, double /*bottomY*/)
    : startY_(startY)
    , endY_(endY)
    , xp_(std::clamp(xp, kMinPressFraction, kMaxPressFraction))
    , tension_(tension)
    , was_(was)
    , kind_(was)
    , pressY_(pressY)
    , lastY_(pressY) {
    const double reached = was == LaneBendKind::Hold   ? 0.0
                           : was == LaneBendKind::Jump ? 1.0
                                                       : std::pow(xp_, gammaFor(tension));
    offset_ = startY + (endY - startY) * reached - pressY;
    span_ = std::abs(endY - startY);
    pressAlong_ = reached * span_;
    pressArea_ = was == LaneBendKind::Hold   ? areaOf(kMaxT)
                 : was == LaneBendKind::Jump ? areaOf(-kMaxT)
                                             : areaOf(tension);
    if (span_ >= kFlatSegmentPx)
        planShape();
}

// What the drag draws is the curve's area (its average level) as one function of the pointer's row, planned at the
// press. Between the ends the curve passes under the pointer at xp (the closed form). That form alone leaves most of
// the bend for the last few pixels before the start row (x^g only reaches a step as g grows without bound), and with a
// press near either end of the line it bends the whole curve in a few pixels; so beside each end an ease takes over
// (fitEase), and on a side where even the eased curve would move faster than kMaxSpeedShare times its even share, the
// side is blended toward the straight path in area from the press to the step. The press itself lands exactly on the
// shape the segment had, so the press never moves the line.
void LaneBendDrag::planShape() {
    startEdge_ = kPlateauPx;
    endEdge_ = span_ - kPlateauPx;
    startAnchor_ = areaOf(kMaxT);
    endAnchor_ = areaOf(-kMaxT);
    if (endEdge_ <= startEdge_)
        return;
    const double holdArea = areaOf(kMaxT);
    const double jumpArea = areaOf(-kMaxT);
    // Each side's moving stretch runs from the press to that end's plateau; a press on (or within a pixel of) a plateau
    // has no stretch on that side, and the other side's starts at the press itself, so its first pixel moves the line.
    pressAlong_ = std::clamp(pressAlong_, 0.0, span_);
    startEdge_ = pressAlong_ - kPlateauPx >= 1.0 ? kPlateauPx : pressAlong_;
    endEdge_ = span_ - kPlateauPx - pressAlong_ >= 1.0 ? span_ - kPlateauPx : pressAlong_;
    const double usable = endEdge_ - startEdge_;
    const double toStart = pressAlong_ - startEdge_;
    const double toEnd = endEdge_ - pressAlong_;
    // A side's even share per pixel; a press on a plateau (a step) has no side there, so its ease takes the whole
    // segment's share.
    const double wholeShare = (jumpArea - holdArea) / span_;
    const double startShare = toStart >= 1.0 ? std::abs(pressArea_ - holdArea) / pressAlong_ : wholeShare;
    const double endShare = toEnd >= 1.0 ? std::abs(jumpArea - pressArea_) / (span_ - pressAlong_) : wholeShare;
    const auto fromStart = [this](double d) { return startEdge_ + d; };
    const auto fromEnd = [this](double d) { return endEdge_ - d; };
    // An ease leaves its end's limit, or, when the press sits on that end's plateau, the press's own shape.
    startAnchor_ = toStart >= 1.0 ? holdArea : pressArea_;
    endAnchor_ = toEnd >= 1.0 ? jumpArea : pressArea_;
    const EaseFit startFit = fitEase([&](double d) { return followArea(fromStart(d), span_, xp_) - startAnchor_; },
                                     [&](double d) { return followSlope(fromStart(d), span_, xp_); },
                                     toStart >= 1.0 ? toStart : usable / 2.0, kMaxSpeedShare * startShare);
    startEase_ = {startFit.length, startFit.a, startFit.b};
    const EaseFit endFit =
        fitEase([&](double d) { return endAnchor_ - followArea(fromEnd(d), span_, xp_); },
                [&](double d) { return followSlope(fromEnd(d), span_, xp_); },
                std::min(toEnd >= 1.0 ? toEnd : usable / 2.0, usable - startEase_.length), kMaxSpeedShare * endShare);
    endEase_ = {endFit.length, endFit.a, endFit.b};

    // Blend each side toward the straight path just enough that its fastest pixel keeps the bound.
    const auto blendFor = [this](double from, double to, double share) {
        if (std::abs(to - from) < 1.0 || share <= 0.0)
            return 0.0;
        double fastest = 0.0;
        double prev = correctedArea(from);
        const double stepPx = (to - from) / kBlendSamples;
        for (int k = 1; k <= kBlendSamples; ++k) {
            const double now = correctedArea(from + stepPx * k);
            fastest = std::max(fastest, std::abs(now - prev) / std::abs(stepPx));
            prev = now;
        }
        const double ratio = fastest / share;
        const double lineRatio = std::abs(lineArea(to) - lineArea(from)) / std::abs(to - from) / share;
        if (ratio <= kMaxSpeedShare)
            return 0.0;
        if (lineRatio >= kMaxSpeedShare)
            return 1.0;
        return std::clamp((ratio - kMaxSpeedShare) / (ratio - lineRatio), 0.0, 1.0);
    };
    startBlend_ = blendFor(startEdge_, pressAlong_, startShare);
    endBlend_ = blendFor(pressAlong_, endEdge_, endShare);
}

// The followed curve with its two eases, their anchors on the plateaus.
double LaneBendDrag::easedArea(double along) const {
    const double d0 = along - startEdge_;
    const double d1 = endEdge_ - along;
    if (d0 <= 0.0)
        return startAnchor_;
    if (d1 <= 0.0)
        return endAnchor_;
    if (d0 < startEase_.length)
        return startAnchor_ + startEase_.a * d0 + startEase_.b * d0 * d0;
    if (d1 < endEase_.length)
        return endAnchor_ - (endEase_.a * d1 + endEase_.b * d1 * d1);
    return followArea(along, span_, xp_);
}

// The eased curve scaled on each side so it runs from that end's limit exactly to the press's shape: the identity
// unless the press sat on a plateau, in an ease or on a step. Scaling (not shifting) keeps it monotone and between the
// limit and the press, however far the press's shape is from the followed curve; a side whose eased curve does not
// move at all is the straight path.
double LaneBendDrag::correctedArea(double along) const {
    const double eased = easedArea(along);
    const double atPress = easedArea(pressAlong_);
    // A press on a plateau has no pixels on that side: the plateau there keeps the press's shape until the step.
    if (along <= pressAlong_ && pressAlong_ - startEdge_ < 1e-9)
        return pressArea_;
    if (along >= pressAlong_ && endEdge_ - pressAlong_ < 1e-9)
        return pressArea_;
    if (along <= pressAlong_) {
        const double limit = areaOf(kMaxT);
        const double reach = atPress - limit;
        return reach < 1e-9 ? lineArea(along) : limit + (pressArea_ - limit) * (eased - limit) / reach;
    }
    const double limit = areaOf(-kMaxT);
    const double reach = limit - atPress;
    return reach < 1e-9 ? lineArea(along) : limit - (limit - pressArea_) * (limit - eased) / reach;
}

// The straight path in area: the limit on each plateau, the press's shape at the press.
double LaneBendDrag::lineArea(double along) const {
    if (along <= pressAlong_) {
        const double w = std::clamp((along - startEdge_) / std::max(pressAlong_ - startEdge_, 1e-9), 0.0, 1.0);
        return areaOf(kMaxT) + (pressArea_ - areaOf(kMaxT)) * w;
    }
    const double w = std::clamp((endEdge_ - along) / std::max(endEdge_ - pressAlong_, 1e-9), 0.0, 1.0);
    return areaOf(-kMaxT) + (pressArea_ - areaOf(-kMaxT)) * w;
}

double LaneBendDrag::drawnArea(double along) const {
    const double blend = along <= pressAlong_ ? startBlend_ : endBlend_;
    return (1.0 - blend) * correctedArea(along) + blend * lineArea(along);
}

LaneBend LaneBendDrag::moveTo(double y, bool fine) {
    const double step = (y - lastY_) * (fine ? kFineBendScale : 1.0);
    lastY_ = y;
    if (span_ < kFlatSegmentPx)
        return {tension_, was_ == LaneBendKind::Hold, was_ == LaneBendKind::Jump};
    const double sign = endY_ >= startY_ ? 1.0 : -1.0;
    // Travel past an end row counts for kHoldExitPx at most (rebased there), so a hand trembling on the row keeps the
    // step and the way back from any overshoot moves the line within kEndRowSlackPx + 2 * kHoldExitPx, never after
    // walking the whole overshoot back.
    const double along =
        std::clamp((pressY_ + travel_ + step + offset_ - startY_) * sign, -kHoldExitPx, span_ + kHoldExitPx);
    travel_ = startY_ + along * sign - pressY_ - offset_;

    // Within the slack, and on the row itself, a step is entered only on a move toward its row, so a press on or near a
    // row (a curve whose press beat sits on the row) keeps the curve until the pointer moves toward that row.
    const double toward = step * sign;
    if (along < 0.0 || (along <= kEndRowSlackPx && toward < 0.0))
        kind_ = LaneBendKind::Hold;
    else if (along > span_ || (along >= span_ - kEndRowSlackPx && toward > 0.0))
        kind_ = LaneBendKind::Jump;
    else if ((kind_ == LaneBendKind::Hold && along > kPlateauPx) ||
             (kind_ == LaneBendKind::Jump && along < span_ - kPlateauPx))
        kind_ = LaneBendKind::Curve;

    // A step keeps the tension the segment had when it started as that step; one reached by dragging carries the limit
    // its curve had arrived at, so leaving it again starts from where it went in.
    if (kind_ == LaneBendKind::Hold)
        return {was_ == LaneBendKind::Hold ? tension_ : synth::kMaxLaneTension, true, false};
    if (kind_ == LaneBendKind::Jump)
        return {was_ == LaneBendKind::Jump ? tension_ : -synth::kMaxLaneTension, false, true};
    return {(float)tensionOfArea(drawnArea(std::clamp(along, 0.0, span_))), false, false};
}

} // namespace synth::ui
