// CurveEditorGridLines.cpp -- where the grid's lines are and what snaps to them (even cells, a fixed step or an
// explicit list), and the grid's reading aids: the guides switch and the line the pointer (or the dragged point) is
// on, lit in the accent with its name so the exact line is easy to find.
#include "CurveEditorComponent.h"

namespace synth::ui {

namespace {
constexpr float kHighlightThickness = 2.0f;
constexpr float kLabelHeight = 16.0f;
constexpr float kLabelPad = 6.0f;
} // namespace

bool CurveEditorComponent::gridHasX() const {
    return grid_.has_value() && (!grid_->xLines.empty() || grid_->xStep > 0.0 || grid_->xDivisions > 0);
}

bool CurveEditorComponent::gridHasY() const { return grid_.has_value() && grid_->yDivisions > 0; }

std::vector<double> CurveEditorComponent::gridXPositions() const {
    std::vector<double> out;
    if (!gridHasX())
        return out;
    const double minX = model_.getMinX();
    const double maxX = model_.getMaxX();
    if (!grid_->xLines.empty()) {
        for (const auto& line : grid_->xLines)
            if (line.x >= minX - 1e-9 && line.x <= maxX + 1e-9)
                out.push_back(line.x);
        return out;
    }
    if (grid_->xStep > 0.0) {
        const double first = std::ceil((minX - grid_->xOrigin) / grid_->xStep - 1e-9);
        for (double k = first; grid_->xOrigin + k * grid_->xStep <= maxX + 1e-9; k += 1.0)
            out.push_back(grid_->xOrigin + k * grid_->xStep);
        return out;
    }
    const int xDiv = grid_->xDivisions;
    for (int i = 0; i <= xDiv; ++i)
        out.push_back(minX + (maxX - minX) * ((double)i / (double)xDiv));
    return out;
}

float CurveEditorComponent::fitPixel(const CurveEditorGeometry& geometry, double x) {
    const auto axis = geometry.getAxisArea();
    const auto& view = geometry.getView();
    const float px = geometry.xForTime(x);
    return view.isFit() ? px : (float)view.rebased(px, {}, axis.getX(), axis.getWidth());
}

// Landmarks always show. At fit a fainter line closer than kMinLineGapPx to the last line drawn or to a landmark is
// left out (it still snaps), so a fine grid never turns into a solid wash.
std::vector<float> CurveEditorComponent::explicitLineStrengths(const CurveEditorGeometry& geometry) const {
    const auto& lines = grid_->xLines;
    const double minX = model_.getMinX() - 1e-9, maxX = model_.getMaxX() + 1e-9;
    std::vector<float> landmarks;
    for (const auto& line : lines)
        if (line.tier == GridLine::Tier::landmark && line.x >= model_.getMinX() && line.x <= model_.getMaxX())
            landmarks.push_back(std::floor(fitPixel(geometry, line.x)));
    std::vector<float> strengths(lines.size(), 0.0f);
    float lastDrawn = -1.0e9f;
    size_t nextLandmark = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].x < minX || lines[i].x > maxX)
            continue;
        const float px = std::floor(fitPixel(geometry, lines[i].x));
        while (nextLandmark < landmarks.size() && landmarks[nextLandmark] < px)
            ++nextLandmark;
        if (lines[i].tier != GridLine::Tier::landmark &&
            (px - lastDrawn < kMinLineGapPx ||
             (nextLandmark < landmarks.size() && landmarks[nextLandmark] - px < kMinLineGapPx))) {
            if (geometry.getView().isFit())
                continue;
            float gap = 1.0e9f;
            if (i > 0)
                gap = geometry.xForTime(lines[i].x) - geometry.xForTime(lines[i - 1].x);
            if (i + 1 < lines.size())
                gap = juce::jmin(gap, geometry.xForTime(lines[i + 1].x) - geometry.xForTime(lines[i].x));
            strengths[i] = juce::jlimit(0.0f, 1.0f, gap / kMinLineGapPx - 1.0f);
            continue;
        }
        strengths[i] = 1.0f;
        lastDrawn = px;
    }
    return strengths;
}

// Zoomed in, each grid cell is halved as often as it has room for, every halving easing in. These lines never snap, so
// they take the colour of the lines that do not.
void CurveEditorComponent::paintFinerGridLines(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                               const ThemeColours& colours) const {
    constexpr float kHalvingStartsPx = 14.0f;
    constexpr float kHalvingWholePx = 28.0f;
    const auto& view = geometry.getView();
    const auto xs = gridXPositions();
    if (view.isFit() || xs.size() < 2)
        return;
    const auto zoomedIn = (float)juce::jlimit(0.0, 1.0, view.zoom() - 1.0);
    const auto plot = plotBounds();
    const double step = xs[1] - xs[0];
    const double from = juce::jmax(model_.getMinX(), geometry.timeForX(plot.getX()));
    const double to = juce::jmin(model_.getMaxX(), geometry.timeForX(plot.getRight()));
    for (double cell = step * 0.5;; cell *= 0.5) {
        const float gapPx = geometry.xForTime(from + cell) - geometry.xForTime(from);
        const float alpha =
            juce::jlimit(0.0f, 1.0f, (gapPx - kHalvingStartsPx) / (kHalvingWholePx - kHalvingStartsPx)) * zoomedIn;
        if (alpha <= 0.0f)
            return;
        g.setColour(colours.outOfKey.withMultipliedAlpha(alpha));
        for (double k = std::ceil((from - xs[0]) / cell); xs[0] + k * cell <= to; k += 1.0)
            if (std::fmod(std::abs(k), 2.0) == 1.0) // the even ones are the coarser lines
                g.drawVerticalLine((int)geometry.xForTime(xs[0] + k * cell), plot.getY(), plot.getBottom());
    }
}

void CurveEditorComponent::paintFineGuides(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                           const ThemeColours& colours) const {
    const auto& view = geometry.getView();
    if (!guides_->fineX || view.isFit())
        return;
    const auto zoomedIn = (float)juce::jlimit(0.0, 1.0, view.zoom() - 1.0);
    const auto plot = plotBounds();
    const double from = geometry.timeForX(plot.getX()), to = geometry.timeForX(plot.getRight());
    if (to <= from)
        return;
    g.setFont(juce::Font(juce::FontOptions(9.0f)));
    for (const auto& line : guides_->fineX(from, to, (double)plot.getWidth() / (to - from))) {
        const int x = (int)geometry.xForTime(line.position);
        g.setColour(colours.grid.withMultipliedAlpha(line.alpha * zoomedIn));
        g.drawVerticalLine(x, plot.getY(), plot.getBottom());
        if (line.labelAlpha <= 0.0f)
            continue;
        g.setColour(colours.mutedText.withMultipliedAlpha(line.labelAlpha * zoomedIn));
        g.drawText(line.label, x + 2, (int)plot.getBottom() - 12, 48, 11, juce::Justification::left, false);
    }
}

// Explicit lines: the nearest one that snaps (an out-of-key line never does); none in range leaves x alone.
double CurveEditorComponent::snapGridX(double x) const {
    if (!gridHasX() || !grid_->snapX)
        return x;
    const double minX = model_.getMinX();
    const double maxX = model_.getMaxX();
    if (!grid_->xLines.empty()) {
        std::optional<double> best;
        for (const auto& line : grid_->xLines) {
            if (line.tier == GridLine::Tier::outOfKey || line.x < minX - 1e-9 || line.x > maxX + 1e-9)
                continue;
            if (!best.has_value() || std::abs(line.x - x) < std::abs(*best - x))
                best = line.x;
        }
        return best.value_or(x);
    }
    if (grid_->xStep > 0.0) {
        const double origin = grid_->xOrigin;
        return juce::jlimit(minX, maxX, origin + std::round((x - origin) / grid_->xStep) * grid_->xStep);
    }
    if (maxX <= minX)
        return x;
    const double xDiv = (double)grid_->xDivisions;
    const double frac = juce::jlimit(0.0, 1.0, (x - minX) / (maxX - minX));
    return minX + (std::round(frac * xDiv) / xDiv) * (maxX - minX);
}

std::optional<double> CurveEditorComponent::explicitLineStep(double x, int side) const {
    if (!grid_.has_value() || grid_->xLines.empty() || !grid_->snapX || side == 0)
        return std::nullopt;
    std::optional<double> best;
    for (const auto& line : grid_->xLines) {
        if (line.tier == GridLine::Tier::outOfKey || line.x < model_.getMinX() || line.x > model_.getMaxX())
            continue;
        const double distance = (line.x - x) * (double)side;
        if (distance > 1e-9 && (!best.has_value() || distance < *best))
            best = distance;
    }
    return best;
}

void CurveEditorComponent::setGuidesVisible(bool visible) {
    if (guidesVisible_ == visible)
        return;
    guidesVisible_ = visible;
    repaint();
}

/** Every named line the user can point at: the snap grid's (while it is drawn) and the guides' (while shown). The
    nearest one within kHoverLinePx wins; a vertical and a horizontal tie goes to whichever is closer. */
std::optional<CurveEditorComponent::LineHit> CurveEditorComponent::lineNear(const CurveEditorGeometry& geometry,
                                                                            juce::Point<float> point) const {
    std::optional<LineHit> best;
    float bestDistance = kHoverLinePx;
    const auto consider = [&](bool vertical, float pixel, const juce::String& name) {
        if (name.isEmpty())
            return;
        const float distance = std::abs(pixel - (vertical ? point.x : point.y));
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = LineHit{vertical, pixel, name};
        }
    };
    const bool gridDrawn = grid_.has_value() && (snapToGrid_ || !guides_.has_value());
    if (gridDrawn) {
        if (!grid_->xLines.empty()) {
            for (const auto& line : grid_->xLines)
                if (line.x >= model_.getMinX() && line.x <= model_.getMaxX())
                    consider(true, std::floor(geometry.xForTime(line.x)),
                             line.name.isNotEmpty() ? line.name
                             : grid_->xName         ? grid_->xName(line.x)
                                                    : juce::String());
        } else if (grid_->xName) {
            for (const double t : gridXPositions())
                consider(true, std::floor(geometry.xForTime(t)), grid_->xName(t));
        }
        if (grid_->yName && gridHasY()) {
            const int yDiv = grid_->yDivisions;
            for (int i = 0; i <= yDiv; ++i) {
                const float level = (float)i / (float)yDiv;
                consider(false, std::floor(geometry.yForLevel(level)), grid_->yName(level));
            }
        }
    }
    if (guides_.has_value() && guidesVisible_) {
        for (const auto& guide : guides_->x)
            consider(true, std::floor(geometry.xForTime(guide.position)), guide.label);
        for (const auto& guide : guides_->y)
            consider(false, std::floor(geometry.yForLevel((float)guide.position)),
                     grid_ && grid_->yName ? grid_->yName((float)guide.position) : guide.label);
    }
    return best;
}

/** While a point is dragged the line it snapped to; otherwise the line under the pointer. */
std::optional<CurveEditorComponent::LineHit>
CurveEditorComponent::highlightedLine(const CurveEditorGeometry& geometry) const {
    if (dragKind_ == DragKind::Node && dragIndex_ >= 0 && dragIndex_ < model_.getNumNodes())
        return lineNear(geometry, geometry.nodePosition(dragIndex_));
    if (pointer_.has_value())
        return lineNear(geometry, *pointer_);
    return std::nullopt;
}

juce::String CurveEditorComponent::getHighlightedLineName() const {
    const auto hit = highlightedLine(currentGeometry());
    return hit.has_value() ? hit->name : juce::String();
}

void CurveEditorComponent::paintLineHighlight(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                              const ThemeColours& colours) const {
    const auto hit = highlightedLine(geometry);
    if (!hit.has_value())
        return;
    const auto plot = plotBounds();
    const float w = plot.getRight();
    const float h = plot.getBottom();
    g.setColour(colours.accent);
    const float start = hit->pixel - (kHighlightThickness - 1.0f) * 0.5f;
    if (hit->vertical)
        g.fillRect(start, plot.getY(), kHighlightThickness, plot.getHeight());
    else
        g.fillRect(plot.getX(), start, plot.getWidth(), kHighlightThickness);

    const juce::Font font(juce::FontOptions(10.0f));
    g.setFont(font);
    const float textWidth = juce::GlyphArrangement::getStringWidth(font, hit->name);
    const float boxWidth = textWidth + 2.0f * kLabelPad;
    const float x = juce::jlimit(plot.getX(), juce::jmax(plot.getX(), w - boxWidth),
                                 hit->vertical ? hit->pixel + 4.0f : plot.getX() + 4.0f);
    const float y = juce::jlimit(plot.getY(), juce::jmax(plot.getY(), h - kLabelHeight),
                                 hit->vertical ? plot.getY() + 2.0f : hit->pixel - kLabelHeight - 2.0f);
    const juce::Rectangle<float> box(x, y, boxWidth, kLabelHeight);
    g.setColour(colours.background.withAlpha(0.92f));
    g.fillRoundedRectangle(box, 3.0f);
    g.setColour(colours.accent);
    g.drawRoundedRectangle(box, 3.0f, 1.0f);
    g.drawText(hit->name, box, juce::Justification::centred, false);
}

} // namespace synth::ui
