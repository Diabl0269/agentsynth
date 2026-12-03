#include "SegmentBendDrag.h"
#include "Timeline/AutomationKernel.h"
#include <algorithm>
#include <cmath>
#include <limits>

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
// The step edge: the row, kEndRowSlackPx before the end row, where the curve arrives on the step and the drag becomes
// the Hold or the Jump in the same pixel, so no row draws a finished-looking line that is still a Curve. Only the way
// out keeps a margin (kHoldExitPx, moveTo).
constexpr double kStepEdgePx = kEndRowSlackPx;
// A press closer than this to a step edge has no side there (the press is on the edge); any farther and that side's
// pixels all move the line, however few: with Shift a tenth of a pixel is a whole hand pixel.
constexpr double kMinSidePx = 0.05;
// How much more each pixel counts while an exit's rebase is paid back (LaneBendDrag::repayExit).
constexpr double kExitRepayRate = 0.15;
// The shortest ease, from the step edge (a side with fewer pixels eases over all of them).
constexpr double kMinEasePx = kStepZonePx - kStepEdgePx;
// No pixel of a drag moves the drawn line by more than this many times the side's even share (the whole way on the
// scale from the press's shape to the end's step over the pixels from the press to that row).
constexpr double kMaxSpeedShare = 3.0;
// A short segment (kShortSpanPx tall or less) holds its pixels to half that, rising to the full bound at kTallSpanPx:
// it has only a few rows to cross the whole scale, and an ease that speeds up three times over them reads as a jump,
// where on a tall one it keeps the curve under the pointer.
constexpr double kShortSpeedShare = 1.5;
constexpr double kShortSpanPx = 10.0;
constexpr double kTallSpanPx = 40.0;
double speedShareFor(double span) {
    const double w = std::clamp((span - kShortSpanPx) / (kTallSpanPx - kShortSpanPx), 0.0, 1.0);
    return kShortSpeedShare + (kMaxSpeedShare - kShortSpeedShare) * w;
}
constexpr double kEaseSearchStepPx = 0.25;
constexpr int kBlendSamples = 256;
// The scale: this many tensions, evenly spaced between the two limits, each placed by how far the drawn line moves
// from its neighbour. The line is measured on the lane's columns (every kColumnPx) and on every pixel row.
constexpr int kScaleSteps = 384;
constexpr double kColumnPx = 2.0;
constexpr int kMaxColumns = 600;
constexpr int kMaxRows = 400;
// A curve this close (in drawn pixels) to a step is drawn as that step: its tension is the drag's limit on that side.
constexpr double kDrawnAsStepPx = 0.5;
constexpr double kSlopeProbePx = 0.25;

// x^g and its inverse on 0..1; g = +inf is the Hold (flat, then the step at x = 1), g = 0 the Jump (the step at 0).
double shapeValue(double x, double g) { return std::pow(x, g); }
double shapeAlong(double v, double g) { return g == 0.0 ? 0.0 : std::pow(v, 1.0 / g); }

// A drawn shape x^g on a segment `w` px wide and `s` px tall, as points on its columns and on its rows, in 45-degree
// coordinates: c = x + rise across the diagonals, u = x - rise along them (pixels). Every diagonal crosses a monotone
// line once, so the points sorted by c walk the line.
struct Diag {
    double c = 0.0;
    double u = 0.0;
};
std::vector<Diag> diagonalsOf(double g, double w, double s) {
    const int columns = std::clamp((int)(w / kColumnPx), 2, kMaxColumns);
    const int rows = std::clamp((int)s, 2, kMaxRows);
    std::vector<Diag> out;
    out.reserve((size_t)(columns + rows + 1));
    const auto add = [&](double x, double v) { out.push_back({x * w + v * s, x * w - v * s}); };
    add(0.0, 0.0);
    for (int i = 1; i < columns; ++i)
        add((double)i / columns, shapeValue((double)i / columns, g));
    for (int j = 1; j < rows; ++j)
        add(shapeAlong((double)j / rows, g), (double)j / rows);
    add(1.0, 1.0);
    std::sort(out.begin(), out.end(), [](const Diag& p, const Diag& q) { return p.c < q.c; });
    return out;
}

// u on a line at c, between the points around it.
double uAt(const std::vector<Diag>& line, double c) {
    const auto it = std::lower_bound(line.begin(), line.end(), c, [](const Diag& d, double v) { return d.c < v; });
    if (it == line.begin())
        return line.front().u;
    if (it == line.end())
        return line.back().u;
    const auto& p = *(it - 1);
    return it->c - p.c < 1e-12 ? it->u : p.u + (it->u - p.u) * (c - p.c) / (it->c - p.c);
}

// How far the drawn line moves from one shape to another, in pixels: the largest gap between the two lines along any
// 45-degree diagonal. Each gap joins a point of one line to a point of the other, so it never reads under what the eye
// sees (and at most about 1.4 times it): a flat rising, a steep edge sliding sideways and a rounded corner squaring off
// each count what they move, where a vertical measure would read a sliding edge as its whole height.
double drawnGap(const std::vector<Diag>& a, const std::vector<Diag>& b) {
    double worst = 0.0;
    for (const auto& p : a)
        worst = std::max(worst, std::abs(p.u - uAt(b, p.c)));
    for (const auto& p : b)
        worst = std::max(worst, std::abs(p.u - uAt(a, p.c)));
    return worst / std::sqrt(2.0);
}
double drawnGap(double ga, double gb, double w, double s) {
    return drawnGap(diagonalsOf(ga, w, s), diagonalsOf(gb, w, s));
}

// The tension (0..+-limit) past which the curve is drawn within kDrawnAsStepPx of the step `stepGamma`.
double drawnAsStepTension(double sign, double stepGamma, double w, double s) {
    double lo = 0.0;
    double hi = kMaxT;
    if (drawnGap(gammaFor(sign * hi), stepGamma, w, s) > kDrawnAsStepPx)
        return sign * hi;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (drawnGap(gammaFor(sign * mid), stepGamma, w, s) <= kDrawnAsStepPx ? hi : lo) = mid;
    }
    return sign * hi;
}
} // namespace

// The scale every shape of this drag is placed on: 0 at the Hold's step, rising through the curves from the Hold's
// limit to the Jump's, ending at the Jump's step (holdV_ and jumpV_, where the eases arrive), each step as long as the
// drawn line moves between its two tensions. It replaces the curve's area (its average level), which barely changes
// while a curve's corner sharpens into the step: by area the last ten pixels of a corner were one pixel of drag. Built
// once per press.
void LaneBendDrag::buildScale() {
    const double w = std::max(width_, 2.0 * kColumnPx);
    const double holdT = drawnAsStepTension(1.0, std::numeric_limits<double>::infinity(), w, span_);
    const double jumpT = drawnAsStepTension(-1.0, 0.0, w, span_);
    scaleT_.resize(kScaleSteps + 1);
    scaleV_.resize(kScaleSteps + 1);
    auto previous = diagonalsOf(gammaFor(holdT), w, span_);
    double v = drawnGap(previous, diagonalsOf(std::numeric_limits<double>::infinity(), w, span_));
    for (int k = 0; k <= kScaleSteps; ++k) {
        scaleT_[(size_t)k] = holdT + (jumpT - holdT) * k / kScaleSteps;
        if (k > 0) {
            auto now = diagonalsOf(gammaFor(scaleT_[(size_t)k]), w, span_);
            v += 1e-9 + drawnGap(previous, now);
            previous = std::move(now);
        }
        scaleV_[(size_t)k] = v;
    }
    holdV_ = 0.0;
    jumpV_ = scaleV_.back() + drawnGap(previous, diagonalsOf(0.0, w, span_));
}

// Where a tension sits on the scale; tensions past this drag's limits sit at the limit (drawn as the step).
double LaneBendDrag::scaleOf(double tension) const {
    const double holdT = scaleT_.front();
    const double jumpT = scaleT_.back();
    const double k = std::clamp((holdT - tension) / (holdT - jumpT), 0.0, 1.0) * kScaleSteps;
    const int i = std::min((int)k, kScaleSteps - 1);
    return scaleV_[(size_t)i] + (scaleV_[(size_t)i + 1] - scaleV_[(size_t)i]) * (k - i);
}

double LaneBendDrag::tensionAt(double scale) const {
    const auto it = std::lower_bound(scaleV_.begin(), scaleV_.end(), scale);
    if (it == scaleV_.begin())
        return scaleT_.front();
    if (it == scaleV_.end())
        return scaleT_.back();
    const auto i = (size_t)(it - scaleV_.begin());
    const double w = (scale - scaleV_[i - 1]) / (scaleV_[i] - scaleV_[i - 1]);
    return scaleT_[i - 1] + (scaleT_[i] - scaleT_[i - 1]) * w;
}

// The scale of the curve that passes under the pointer `along` pixels from the start row (the closed form), and how
// fast it changes per pixel there (0 where the tension is at its limit).
double LaneBendDrag::followScale(double along) const {
    return scaleOf(tensionThrough(std::clamp(along / span_, 1e-12, 1.0 - 1e-12), xp_));
}
double LaneBendDrag::followSlope(double along) const {
    const double a = std::clamp(along - kSlopeProbePx, 0.0, span_);
    const double b = std::clamp(along + kSlopeProbePx, 0.0, span_);
    return b > a ? (followScale(b) - followScale(a)) / (b - a) : 0.0;
}

namespace {
// The ease beside one end: the curve's distance on the scale from that end's limit, a*d + b*d*d at d pixels from the
// step edge, meeting the followed curve at d = length with its value and its speed (so the speed never steps), its
// speed changing evenly along the way. It is the shortest such ease (from the step zone's minimum) whose speed stays
// within maxSpeed, so the curve passes under the pointer on as many rows as it can. `gap(d)` and `slope(d)` are the
// followed curve's distance from the limit and its speed d pixels from the step edge. When no length within reach keeps
// the bound, the whole stretch eases linearly.
struct EaseFit {
    double length = 0.0;
    double a = 0.0;
    double b = 0.0;
};

template <class Gap, class Slope>
EaseFit fitEase(const Gap& gap, const Slope& slope, double maxLength, double maxSpeed) {
    if (maxLength <= 0.0)
        return {};
    for (double d = std::min(kMinEasePx, maxLength);; d = std::min(d + kEaseSearchStepPx, maxLength)) {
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
                           double widthPx)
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
    width_ = widthPx;
    pressAlong_ = reached * span_;
    holdFrom_ = kStepEdgePx;
    jumpFrom_ = span_ - kStepEdgePx;
    if (span_ < kFlatSegmentPx)
        return;
    buildScale();
    pressScale_ = was == LaneBendKind::Hold ? holdV_ : was == LaneBendKind::Jump ? jumpV_ : scaleOf(tension);
    planShape();
}

// What the drag draws is the curve's place on the scale (buildScale) as one function of the pointer's row, planned at
// the press. Between the ends the curve passes under the pointer at xp (the closed form). That form alone leaves most
// of the bend for the last few pixels before the start row (x^g only reaches a step as g grows without bound), and with
// a press near either end of the line it bends the whole curve in a few pixels; so beside each end an ease takes over
// (fitEase), and on a side where even the eased curve would move faster than kMaxSpeedShare times its even share, the
// side is blended toward the straight path on the scale from the press to the step. The press itself lands exactly on
// the shape the segment had, so the press never moves the line.
void LaneBendDrag::planShape() {
    startEdge_ = kStepEdgePx;
    endEdge_ = span_ - kStepEdgePx;
    startAnchor_ = holdV_;
    endAnchor_ = jumpV_;
    if (endEdge_ <= startEdge_)
        return;
    const double holdScale = holdV_;
    const double jumpScale = jumpV_;
    // Each side's moving stretch runs from the press to that end's step edge; a press on (or within a pixel of) a step
    // edge has no stretch on that side, and the other side's starts at the press itself, so its first pixel moves the
    // line.
    pressAlong_ = std::clamp(pressAlong_, 0.0, span_);
    startEdge_ = pressAlong_ - kStepEdgePx >= kMinSidePx ? kStepEdgePx : pressAlong_;
    endEdge_ = span_ - kStepEdgePx - pressAlong_ >= kMinSidePx ? span_ - kStepEdgePx : pressAlong_;
    const double usable = endEdge_ - startEdge_;
    const double maxShare = speedShareFor(span_);
    const double toStart = pressAlong_ - startEdge_;
    const double toEnd = endEdge_ - pressAlong_;
    // A side's even share per pixel; a press on a step edge (a step) has no side there, so its ease takes the whole
    // segment's share.
    const double wholeShare = (jumpScale - holdScale) / span_;
    const double startShare = toStart >= kMinSidePx ? std::abs(pressScale_ - holdScale) / pressAlong_ : wholeShare;
    const double endShare =
        toEnd >= kMinSidePx ? std::abs(jumpScale - pressScale_) / (span_ - pressAlong_) : wholeShare;
    // An ease runs on the side it lies on: a press on a step edge puts that end's ease on the other side, held to that
    // side's bound (the bound the blend below checks it against).
    const double startEaseShare = toStart >= kMinSidePx ? startShare : endShare;
    const double endEaseShare = toEnd >= kMinSidePx ? endShare : startShare;
    const auto fromStart = [this](double d) { return startEdge_ + d; };
    const auto fromEnd = [this](double d) { return endEdge_ - d; };
    // An ease leaves its end's limit, or, when the press sits on that end's step edge, the press's own shape.
    startAnchor_ = toStart >= kMinSidePx ? holdScale : pressScale_;
    endAnchor_ = toEnd >= kMinSidePx ? jumpScale : pressScale_;
    const EaseFit startFit = fitEase([&](double d) { return followScale(fromStart(d)) - startAnchor_; },
                                     [&](double d) { return followSlope(fromStart(d)); },
                                     toStart >= kMinSidePx ? toStart : usable / 2.0, maxShare * startEaseShare);
    startEase_ = {startFit.length, startFit.a, startFit.b};
    const EaseFit endFit = fitEase([&](double d) { return endAnchor_ - followScale(fromEnd(d)); },
                                   [&](double d) { return followSlope(fromEnd(d)); },
                                   std::min(toEnd >= kMinSidePx ? toEnd : usable / 2.0, usable - startEase_.length),
                                   maxShare * endEaseShare);
    endEase_ = {endFit.length, endFit.a, endFit.b};

    // Blend each side toward the straight path just enough that its fastest pixel keeps the bound.
    const auto blendFor = [this, maxShare](double from, double to, double share) {
        if (std::abs(to - from) < 1.0 || share <= 0.0)
            return 0.0;
        double fastest = 0.0;
        double prev = correctedScale(from);
        const double stepPx = (to - from) / kBlendSamples;
        for (int k = 1; k <= kBlendSamples; ++k) {
            const double now = correctedScale(from + stepPx * k);
            fastest = std::max(fastest, std::abs(now - prev) / std::abs(stepPx));
            prev = now;
        }
        const double ratio = fastest / share;
        const double lineRatio = std::abs(lineScale(to) - lineScale(from)) / std::abs(to - from) / share;
        if (ratio <= maxShare)
            return 0.0;
        if (lineRatio >= maxShare)
            return 1.0;
        return std::clamp((ratio - maxShare) / (ratio - lineRatio), 0.0, 1.0);
    };
    startBlend_ = blendFor(startEdge_, pressAlong_, startShare);
    endBlend_ = blendFor(pressAlong_, endEdge_, endShare);
}

// The followed curve with its two eases, their anchors on the step edges.
double LaneBendDrag::easedScale(double along) const {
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
    return followScale(along);
}

// The eased curve scaled on each side so it runs from that end's limit exactly to the press's shape: the identity
// unless the press sat on a step edge, in an ease or on a step. Scaling (not shifting) keeps it monotone and between
// the limit and the press, however far the press's shape is from the followed curve; a side whose eased curve does not
// move at all is the straight path.
double LaneBendDrag::correctedScale(double along) const {
    const double eased = easedScale(along);
    const double atPress = easedScale(pressAlong_);
    // A press on a step edge has no pixels on that side: the side there keeps the press's shape until the step.
    if (along <= pressAlong_ && pressAlong_ - startEdge_ < 1e-9)
        return pressScale_;
    if (along >= pressAlong_ && endEdge_ - pressAlong_ < 1e-9)
        return pressScale_;
    if (along <= pressAlong_) {
        const double limit = holdV_;
        const double reach = atPress - limit;
        return reach < 1e-9 ? lineScale(along) : limit + (pressScale_ - limit) * (eased - limit) / reach;
    }
    const double limit = jumpV_;
    const double reach = limit - atPress;
    return reach < 1e-9 ? lineScale(along) : limit - (limit - pressScale_) * (limit - eased) / reach;
}

// The straight path on the scale: the step at each step edge, the press's shape at the press.
double LaneBendDrag::lineScale(double along) const {
    if (along <= pressAlong_) {
        const double w = std::clamp((along - startEdge_) / std::max(pressAlong_ - startEdge_, 1e-9), 0.0, 1.0);
        return holdV_ + (pressScale_ - holdV_) * w;
    }
    const double w = std::clamp((endEdge_ - along) / std::max(endEdge_ - pressAlong_, 1e-9), 0.0, 1.0);
    return jumpV_ + (pressScale_ - jumpV_) * w;
}

double LaneBendDrag::drawnScale(double along) const {
    const double blend = along <= pressAlong_ ? startBlend_ : endBlend_;
    return (1.0 - blend) * correctedScale(along) + blend * lineScale(along);
}

// An exit's rebase is paid back once the pointer is kExitRepayStartPx past where the step let go, moving on away from
// it: each pixel then counts kExitRepayRate more until the drag is back on the pointer, so the far step arrives at
// its row again (a Hold left and dragged on to the bottom jumps at the end dot, not 2 px past it). Within that
// distance, and on the way back, nothing is repaid, so a tremor right after the exit still settles into the step.
double LaneBendDrag::repayExit(double along, double toward) {
    if (exitDebt_ > 0.0 && toward > 0.0 && along > repayFrom_) {
        const double pay = std::min(exitDebt_, kExitRepayRate * toward);
        exitDebt_ -= pay;
        return along + pay;
    }
    if (exitDebt_ < 0.0 && toward < 0.0 && along < repayFrom_) {
        const double pay = std::min(-exitDebt_, -kExitRepayRate * toward);
        exitDebt_ += pay;
        return along - pay;
    }
    return along;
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
    const double toward = step * sign;
    double along = std::clamp((pressY_ + travel_ + step + offset_ - startY_) * sign, -kHoldExitPx, span_ + kHoldExitPx);
    travel_ = startY_ + along * sign - pressY_ - offset_;

    // Within the slack, and on the row itself, a step is entered only on a move toward its row, so a press on or near a
    // row (a curve whose press beat sits on the row) keeps the curve until the pointer moves toward that row. That is
    // the step edge, where the drawn curve has just arrived on the step, so the line never stops short of it. A step is
    // left kHoldExitPx past the edge (a trembling hand keeps it), and the drag then rebases by kHoldExitPx, so the
    // line leaves the step at the edge's next row instead of jumping to the row the pointer reached; the shift holds
    // near the step, so a tremor right there settles back into it instead of flickering, and is paid back farther on
    // (repayExit).
    // The last stretch of an ease can lie between the curve at the limit and the step itself, where no curve is drawn:
    // a curve there already draws as the step, so the drag is the step from there on (when moving toward it).
    const double drawn = drawnScale(std::clamp(along, 0.0, span_));
    const bool drawnAsHold = kind_ == LaneBendKind::Curve && drawn <= scaleV_.front();
    const bool drawnAsJump = kind_ == LaneBendKind::Curve && drawn >= scaleV_.back();
    // The way out is measured from where the step began (the edge, or farther out when the curve drew as the step
    // before it), so a step entered early is not left again by the next tremor.
    if (along < 0.0 || ((along <= kEndRowSlackPx || drawnAsHold) && toward < 0.0)) {
        if (kind_ != LaneBendKind::Hold)
            holdFrom_ = std::max(along, kStepEdgePx);
        kind_ = LaneBendKind::Hold;
    } else if (along > span_ || ((along >= span_ - kEndRowSlackPx || drawnAsJump) && toward > 0.0)) {
        if (kind_ != LaneBendKind::Jump)
            jumpFrom_ = std::min(along, span_ - kStepEdgePx);
        kind_ = LaneBendKind::Jump;
    } else if (kind_ == LaneBendKind::Hold && along > holdFrom_ + kHoldExitPx) {
        kind_ = LaneBendKind::Curve;
        along -= kHoldExitPx;
        exitDebt_ += kHoldExitPx;
        repayFrom_ = along + kHoldExitPx;
    } else if (kind_ == LaneBendKind::Jump && along < jumpFrom_ - kHoldExitPx) {
        kind_ = LaneBendKind::Curve;
        along += kHoldExitPx;
        exitDebt_ -= kHoldExitPx;
        repayFrom_ = along - kHoldExitPx;
    } else if (kind_ == LaneBendKind::Curve) {
        along = repayExit(along, toward);
    }
    if (kind_ == LaneBendKind::Jump && exitDebt_ > 0.0)
        exitDebt_ = 0.0; // what a Hold's exit still owed is moot once the other end's step is reached
    if (kind_ == LaneBendKind::Hold && exitDebt_ < 0.0)
        exitDebt_ = 0.0;
    travel_ = startY_ + along * sign - pressY_ - offset_;

    // A step keeps the tension the segment had when it started as that step; one reached by dragging carries the limit
    // its curve had arrived at, so leaving it again starts from where it went in.
    if (kind_ == LaneBendKind::Hold)
        return {was_ == LaneBendKind::Hold ? tension_ : synth::kMaxLaneTension, true, false};
    if (kind_ == LaneBendKind::Jump)
        return {was_ == LaneBendKind::Jump ? tension_ : -synth::kMaxLaneTension, false, true};
    return {(float)tensionAt(drawnScale(std::clamp(along, 0.0, span_))), false, false};
}

} // namespace synth::ui
