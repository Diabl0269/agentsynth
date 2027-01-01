// CurveEditorDotSizes.cpp -- how big a CurveEditorComponent draws each dot and how strongly each bend handle shows:
// crowded dots shrink (PointCrowding.h), a selected or pointed-at one is always full size, and a size that jumps glides
// (PointDotSizes.h). The class is declared in CurveEditorComponent.h.

#include "CurveEditorComponent.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"

namespace synth::ui {

namespace {
constexpr float kActiveGrow = 1.5f;
// A bend handle sits in the middle of its segment: gone while it would touch the two dots, whole once it is clear.
constexpr float kHandleGonePx = 4.0f;
constexpr float kHandleClearPx = 9.0f;
} // namespace

// A corner curve's dots are a little smaller (kCornerRadiusPx), and grow in the same proportion.
std::vector<CurveEditorComponent::DotSize>
CurveEditorComponent::restingDotSizes(const CurveEditorGeometry& geometry) const {
    const float full = corners_ ? CurveEditorGeometry::kCornerRadiusPx : CurveEditorGeometry::kNodeRadiusPx;
    const float active = full * (1.0f + kActiveGrow / CurveEditorGeometry::kNodeRadiusPx);
    std::vector<juce::Point<float>> places;
    places.reserve((size_t)model_.getNumNodes());
    for (int i = 0; i < model_.getNumNodes(); ++i)
        places.push_back(geometry.nodePosition(i));
    std::vector<DotSize> sizes;
    sizes.reserve(places.size());
    for (const auto& spacing : point_crowding::spacings(places)) {
        const float plain = point_crowding::radiusFor(spacing, full);
        sizes.push_back({plain, plain, active});
    }
    for (const int i : selection_.selected())
        if (i >= 0 && i < (int)sizes.size())
            sizes[(size_t)i].radius = active;
    if (hoveredKind_ == CurveHitKind::Node && hoveredIndex_ >= 0 && hoveredIndex_ < (int)sizes.size())
        sizes[(size_t)hoveredIndex_].radius = active;
    return sizes;
}

std::vector<CurveEditorComponent::DotSize>
CurveEditorComponent::drawnDotSizes(const CurveEditorGeometry& geometry) const {
    auto sizes = restingDotSizes(geometry);
    for (size_t i = 0; i < sizes.size(); ++i)
        sizes[i].radius = dotSizes_->drawn((PointDotSizes::Key)i, sizes[i].radius) * dotMorphScale((int)i);
    return sizes;
}

std::vector<PointDot> CurveEditorComponent::dotsAtRest() const {
    std::vector<PointDot> dots;
    const auto sizes = restingDotSizes(currentGeometry());
    dots.reserve(sizes.size());
    for (int i = 0; i < model_.getNumNodes(); ++i)
        dots.push_back({i, {model_.getNode(i).x, (double)model_.getNode(i).y}, sizes[(size_t)i].radius});
    return dots;
}

void CurveEditorComponent::glideDotSizes() {
    dotSizes_->changed(dotsAtRest());
    repaint();
}

// How much room a segment's bend handle has, 0 (it would sit on its dots) to 1.
float CurveEditorComponent::bendHandleRoom(const CurveEditorGeometry& geometry, int segment) const {
    const auto handle = geometry.bendHandlePosition(segment);
    if (!handle.has_value())
        return 0.0f;
    const float room = std::min(handle->getDistanceFrom(geometry.nodePosition(segment)),
                                handle->getDistanceFrom(geometry.nodePosition(segment + 1)));
    return point_crowding::ease((room - kHandleGonePx) / (kHandleClearPx - kHandleGonePx));
}

std::vector<float> CurveEditorComponent::getDrawnDotRadiiForTest() const {
    std::vector<float> radii;
    for (const auto& size : drawnDotSizes(currentGeometry()))
        radii.push_back(size.radius);
    return radii;
}

} // namespace synth::ui
