#include "CurveEditorGeometry.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointStack.h"
#include <cmath>

namespace synth::ui {

CurveEditorGeometry::CurveEditorGeometry(const CurveModel& model, juce::Rectangle<float> bounds,
                                         CurveGeometryConfig config)
    : model_(model)
    , bounds_(bounds.getWidth() > 2.0f * kNodeInsetPx ? bounds.reduced(kNodeInsetPx, 0.0f) : bounds)
    , config_(config) {
    axisWidth_ = (double)bounds_.getWidth() * config_.view.zoom();
    axisLeft_ = (double)bounds_.getX() - config_.view.start * axisWidth_;
    buildSegmentPixelSpans();
}

std::vector<float> CurveEditorGeometry::segmentSamples(float x0, float x1, int steps) const {
    constexpr float kSamplePx = 3.0f;
    const float stepPx = (x1 - x0) / (float)steps;
    const int finer =
        config_.view.isFit() || steps < 2 || stepPx <= kSamplePx ? 1 : juce::roundToInt(std::ceil(stepPx / kSamplePx));
    std::vector<float> samples;
    samples.reserve((size_t)steps + 1);
    for (int step = 0; step < steps; ++step) {
        const float from = x0 + stepPx * (float)step;
        const bool shows = finer > 1 && isOnScreen(from + stepPx * 0.5f, stepPx * 0.5f);
        const int parts = shows ? finer : 1;
        for (int part = 0; part < parts; ++part)
            samples.push_back(((float)step + (float)part / (float)parts) / (float)steps);
    }
    samples.push_back(1.0f);
    return samples;
}

void CurveEditorGeometry::buildSegmentPixelSpans() {
    const int numSegments = model_.getNumSegments();
    nodeXPx_.assign((size_t)model_.getNumNodes(), axisLeft_);
    if (numSegments <= 0)
        return;

    double totalDuration = 0.0;
    int zeroCount = 0;
    for (int seg = 0; seg < numSegments; ++seg) {
        const double d = model_.segmentDuration(seg);
        totalDuration += d;
        if (d <= 0.0)
            ++zeroCount;
    }

    visibleRange_ = config_.explicitVisibleRange.has_value() ? *config_.explicitVisibleRange
                                                             : juce::jmax(totalDuration * 1.1, config_.minVisibleRange);
    if (visibleRange_ <= 0.0)
        visibleRange_ = 1.0;

    const double zeroSegmentPx = (double)config_.zeroSegmentPx * config_.view.zoom();
    const double nonZeroPx = juce::jmax(0.0, axisWidth_ - zeroSegmentPx * (double)zeroCount);

    double x = axisLeft_;
    nodeXPx_[0] = x;
    for (int seg = 0; seg < numSegments; ++seg) {
        const double d = model_.segmentDuration(seg);
        x += d <= 0.0 ? zeroSegmentPx : nonZeroPx * (d / visibleRange_);
        nodeXPx_[(size_t)seg + 1] = x;
    }
}

int CurveEditorGeometry::segmentForTime(double time) const {
    const int numSegments = model_.getNumSegments();
    for (int seg = 0; seg < numSegments; ++seg)
        if (time <= model_.getNode(seg + 1).x || seg == numSegments - 1)
            return seg;
    return -1;
}

int CurveEditorGeometry::segmentForX(float x) const {
    const int numSegments = model_.getNumSegments();
    for (int seg = 0; seg < numSegments; ++seg)
        if ((double)x <= nodeXPx_[(size_t)seg + 1] || seg == numSegments - 1)
            return seg;
    return -1;
}

float CurveEditorGeometry::xForTime(double time) const {
    const int numSegments = model_.getNumSegments();
    if (numSegments <= 0)
        return (float)axisLeft_;

    const double lastNodeTime = model_.getMaxX();
    if (time > lastNodeTime) {
        // Tail beyond the last node: the drag-headroom zone implied by visibleRange_ having
        // headroom over the real total duration. Extrapolate linearly so a caller probing just
        // past the last node (e.g. clamping a drag) gets a continuous mapping.
        const double totalDuration = lastNodeTime - model_.getMinX();
        const double tailDuration = visibleRange_ - totalDuration;
        const double tailPx = axisLeft_ + axisWidth_ - nodeXPx_.back();
        if (tailDuration <= 0.0)
            return (float)(axisLeft_ + axisWidth_);
        const double frac = (time - lastNodeTime) / tailDuration;
        return (float)(nodeXPx_.back() + tailPx * frac);
    }

    const int seg = segmentForTime(time);
    if (seg < 0)
        return (float)axisLeft_;

    const double segStartTime = model_.getNode(seg).x;
    const double segEndTime = model_.getNode(seg + 1).x;
    const double segStartPx = nodeXPx_[(size_t)seg];
    const double segEndPx = nodeXPx_[(size_t)seg + 1];
    if (segEndTime <= segStartTime)
        return (float)segStartPx; // zero-duration plateau: no meaningful interior position

    const double frac = (time - segStartTime) / (segEndTime - segStartTime);
    return (float)(segStartPx + (segEndPx - segStartPx) * frac);
}

double CurveEditorGeometry::timeForX(float x) const {
    const int numSegments = model_.getNumSegments();
    if (numSegments <= 0)
        return model_.getMinX();

    if ((double)x > nodeXPx_.back()) {
        const double totalDuration = model_.getMaxX() - model_.getMinX();
        const double tailDuration = visibleRange_ - totalDuration;
        const double tailPx = axisLeft_ + axisWidth_ - nodeXPx_.back();
        if (tailPx <= 0.0 || tailDuration <= 0.0)
            return model_.getMaxX();
        const double frac = ((double)x - nodeXPx_.back()) / tailPx;
        return model_.getMaxX() + tailDuration * frac;
    }

    const int seg = segmentForX(x);
    if (seg < 0)
        return model_.getMinX();

    const double segStartTime = model_.getNode(seg).x;
    const double segEndTime = model_.getNode(seg + 1).x;
    const double segStartPx = nodeXPx_[(size_t)seg];
    const double segEndPx = nodeXPx_[(size_t)seg + 1];
    if (segEndPx <= segStartPx || segEndTime <= segStartTime)
        return segStartTime; // zero-width plateau -> segment start time

    const double frac = ((double)x - segStartPx) / (segEndPx - segStartPx);
    return segStartTime + (segEndTime - segStartTime) * frac;
}

float CurveEditorGeometry::yForLevel(float level) const {
    const float usableHeight = juce::jmax(1.0f, bounds_.getHeight() - 2.0f * kLevelInsetPx);
    return bounds_.getBottom() - kLevelInsetPx - level * usableHeight;
}

float CurveEditorGeometry::levelForY(float y) const {
    const float usableHeight = juce::jmax(1.0f, bounds_.getHeight() - 2.0f * kLevelInsetPx);
    return juce::jlimit(0.0f, 1.0f, (bounds_.getBottom() - kLevelInsetPx - y) / usableHeight);
}

juce::Point<float> CurveEditorGeometry::nodePosition(int index) const {
    return {(float)nodeXPx_.at((size_t)index), yForLevel(model_.getNode(index).y)};
}

std::optional<juce::Point<float>> CurveEditorGeometry::bendHandlePosition(int segment) const {
    if (segment < 0 || segment >= model_.getNumSegments())
        return std::nullopt;
    if (!model_.isBendable(segment))
        return std::nullopt;
    if (model_.segmentDuration(segment) <= 0.0)
        return std::nullopt;
    if (model_.getNode(segment).y == model_.getNode(segment + 1).y)
        return std::nullopt;

    const auto midX = (float)((nodeXPx_[(size_t)segment] + nodeXPx_[(size_t)segment + 1]) * 0.5);
    const float midLevel = model_.valueAt(segment, 0.5f);
    return juce::Point<float>{midX, yForLevel(midLevel)};
}

juce::Point<float> CurveEditorGeometry::playheadPosition(const CurvePlayhead& playhead) const {
    const int numSegments = model_.getNumSegments();
    if (numSegments <= 0)
        return {(float)axisLeft_, yForLevel(0.0f)};

    const int seg = juce::jlimit(0, numSegments - 1, playhead.segment);
    const float progress = juce::jlimit(0.0f, 1.0f, playhead.progress);
    const double span = nodeXPx_[(size_t)seg + 1] - nodeXPx_[(size_t)seg];
    const auto x = (float)(nodeXPx_[(size_t)seg] + span * (double)progress);
    const float level = model_.valueAt(seg, progress);
    return {x, yForLevel(level)};
}

CurveHitResult CurveEditorGeometry::hitTest(juce::Point<float> point, std::vector<int> order) const {
    constexpr float radiusSq = kHitRadiusPx * kHitRadiusPx;

    if (order.empty())
        order = pointStackOrder(model_.getNumNodes(), [](int) { return 0; });
    // A fully pinned node is not hittable.
    std::erase_if(order, [this](int i) { return !model_.getNode(i).xMovable && !model_.getNode(i).yMovable; });
    std::vector<juce::Point<float>> places;
    places.reserve((size_t)model_.getNumNodes());
    for (int i = 0; i < model_.getNumNodes(); ++i)
        places.push_back(nodePosition(i));
    const auto spacings = point_crowding::spacings(places);
    const int node = pickStacked(
        order, point, [&](int i) { return places[(size_t)i]; },
        [&](int i) { return point_crowding::pickDisc(spacings[(size_t)i], kNodeRadiusPx, 1.0f); },
        [&](int, juce::Point<float> centre) { return centre.getDistanceSquaredFrom(point) <= radiusSq; });
    if (node != -1)
        return {CurveHitKind::Node, node};

    int bestSegment = -1;
    float bestSegmentDistSq = 0.0f;
    for (int seg = 0; seg < model_.getNumSegments(); ++seg) {
        const auto handle = bendHandlePosition(seg);
        if (!handle.has_value())
            continue;
        const float distSq = handle->getDistanceSquaredFrom(point);
        if (distSq > radiusSq)
            continue;
        if (bestSegment == -1 || distSq < bestSegmentDistSq) {
            bestSegment = seg;
            bestSegmentDistSq = distSq;
        }
    }
    if (bestSegment != -1)
        return {CurveHitKind::BendHandle, bestSegment};

    return {CurveHitKind::None, -1};
}

std::vector<double> CurveEditorGeometry::computeGridTicks() const {
    std::vector<double> ticks;
    if (visibleRange_ <= 0.0 || bounds_.getWidth() <= 0.0f)
        return ticks;

    constexpr float kTargetPxPerTick = 80.0f;
    const int approxCount = juce::jmax(1, (int)(bounds_.getWidth() / kTargetPxPerTick));
    const double rawStep = visibleRange_ / (double)approxCount;

    const double exponent = std::floor(std::log10(rawStep));
    const double magnitude = std::pow(10.0, exponent);
    const double fraction = rawStep / magnitude;
    const double niceFraction = (fraction <= 1.0) ? 1.0 : (fraction <= 2.0) ? 2.0 : (fraction <= 5.0) ? 5.0 : 10.0;
    const double step = niceFraction * magnitude;

    for (double t = 0.0; t <= visibleRange_ + step * 1.0e-6; t += step)
        ticks.push_back(t);
    return ticks;
}

juce::String CurveEditorGeometry::defaultTimeLabel(double seconds) {
    if (std::abs(seconds) < 1.0e-9)
        return "0";
    if (std::abs(seconds) < 1.0) {
        const int ms = (int)std::round(seconds * 1000.0);
        return juce::String(ms) + "ms";
    }
    juce::String text(seconds, 3);
    while (text.endsWithChar('0'))
        text = text.dropLastCharacters(1);
    if (text.endsWithChar('.'))
        text = text.dropLastCharacters(1);
    return text + "s";
}

} // namespace synth::ui
