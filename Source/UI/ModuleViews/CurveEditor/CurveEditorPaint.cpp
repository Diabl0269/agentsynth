#include "CurveEditorComponent.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kNodeRadius = CurveEditorGeometry::kNodeRadiusPx;
constexpr float kBendHandleRadius = 4.0f;
constexpr float kHollowRadius = 3.5f; // a dot this big or bigger shows the background inside its ring
constexpr float kCornerRadius = CurveEditorGeometry::kCornerRadiusPx;
constexpr int kCurveStepsPerSegment = 24;
constexpr int kTableSegments = 512; // a drawn table: its straight segments are a pixel or so, their ends are enough
constexpr float kLandmarkThickness = 1.5f;
constexpr float kLandmarkAlpha = 0.55f;
constexpr float kOutOfKeyAlphaScale = 0.5f;
constexpr float kKindHueShare = 0.35f;
constexpr float kLabelGapPx = 3.0f;
constexpr float kLabelEasePx = 10.0f;    // a zoomed label is whole this far clear of the next
constexpr float kOffScreenReach = 12.0f; // a dot with its halo
constexpr float kFillAlpha = 0.20f;
constexpr float kReadOnlyFillAlpha = 0.09f;
constexpr float kActiveGrow = 1.5f;
// A bend handle sits in the middle of its segment: gone while it would touch a dot of its own or another handle, whole
// once it is clear of them.
constexpr float kHandleGonePx = 8.0f;
constexpr float kHandleClearPx = 16.0f;
constexpr int kHandleNeighbours = 12; // how many handles each side to look at, so the cost stays linear
// Rounded joins: a mitred one sticks out past the sharp peaks of a dense shape as a spike.
const juce::PathStrokeType kCurveStroke(2.0f, juce::PathStrokeType::curved);

/** A full-length line at pixel `position`. A landmark is 1.5 px, centred on the pixel column it shares with a 1 px line
 *  so the two stay comparable in a pixel test. */
void drawGridLine(juce::Graphics& g, bool vertical, float position, float length, bool landmark) {
    const int p = (int)position;
    if (!landmark) {
        vertical ? g.drawVerticalLine(p, 0.0f, length) : g.drawHorizontalLine(p, 0.0f, length);
        return;
    }
    const float start = (float)p - (kLandmarkThickness - 1.0f) * 0.5f;
    vertical ? g.fillRect(start, 0.0f, kLandmarkThickness, length)
             : g.fillRect(0.0f, start, length, kLandmarkThickness);
}
} // namespace

CurveEditorComponent::ThemeColours CurveEditorComponent::resolveThemeColours() const {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf != nullptr) {
        const auto& colors = lf->getTheme().colors;
        const auto grid = colors.border.withAlpha(0.4f);
        return {colors.bg1,
                grid,
                colors.textMuted,
                colors.accent,
                colors.textMuted.withAlpha(kLandmarkAlpha),
                grid.withMultipliedAlpha(kOutOfKeyAlphaScale),
                colors.accent,
                colors.warning,
                colors.textPrimary};
    }
    return {juce::Colour(0xff1a1a2e),
            juce::Colour(0xff2a2a3e),
            juce::Colour(0xff6a6a7e),
            juce::Colour(0xff00b4d8),
            juce::Colour(0xff6a6a7e).withAlpha(kLandmarkAlpha),
            juce::Colour(0xff2a2a3e).withMultipliedAlpha(kOutOfKeyAlphaScale),
            juce::Colour(0xff00b4d8),
            juce::Colour(0xffe0a33d),
            juce::Colours::white};
}

// The grid's own lines, unlabelled: the vertical cells (or the explicit lines) and the horizontal levels, one level a
// landmark (the middle one, or the level the grid names).
void CurveEditorComponent::paintGridLines(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                          const ThemeColours& colours) const {
    const float h = plotBounds().getBottom();
    if (!grid_->xLines.empty()) {
        paintExplicitXLines(g, geometry, colours);
    } else {
        g.setColour(colours.grid);
        for (const double t : gridXPositions())
            drawGridLine(g, true, geometry.xForTime(t), h, false);
        paintFinerGridLines(g, geometry, colours);
    }
    if (!gridHasY())
        return;
    const int yDiv = grid_->yDivisions;
    for (int i = 0; i <= yDiv; ++i) {
        const float level = (float)i / (float)yDiv;
        const float y = geometry.yForLevel(level);
        const bool landmark = grid_->yLandmark.has_value() ? std::abs(level - *grid_->yLandmark) < 1.0e-4f
                                                           : (yDiv % 2 == 0) && (i == yDiv / 2);
        g.setColour(landmark ? colours.landmark : colours.grid);
        drawGridLine(g, false, y, plotBounds().getRight(), landmark);
    }
}

// A note line leans toward the accent and a harmonic line toward the second hue by a fixed share, keeping its tier's
// alpha, so brightness still says how important a line is and the hue only says what kind it is.
juce::Colour CurveEditorComponent::gridLineColour(const ThemeColours& colours, GridLine::Tier tier,
                                                  GridLine::Kind kind) const {
    const auto base = tier == GridLine::Tier::landmark ? colours.landmark
                      : tier == GridLine::Tier::snap   ? colours.grid
                                                       : colours.outOfKey;
    if (kind == GridLine::Kind::neutral)
        return base;
    const auto hue = kind == GridLine::Kind::note ? colours.noteHue : colours.harmonicHue;
    return base.interpolatedWith(hue.withAlpha(base.getFloatAlpha()), kKindHueShare);
}

// Which lines show is explicitLineStrengths' answer. Out-of-key lines are dotted as well as dimmer: colour is never the
// only cue.
void CurveEditorComponent::paintExplicitXLines(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                               const ThemeColours& colours) const {
    const float h = plotBounds().getBottom();
    const auto strengths = explicitLineStrengths(geometry);
    for (std::size_t i = 0; i < strengths.size(); ++i) {
        const auto& line = grid_->xLines[i];
        const float px = std::floor(geometry.xForTime(line.x));
        if (strengths[i] <= 0.0f || !geometry.isOnScreen(px))
            continue;
        const bool landmark = line.tier == GridLine::Tier::landmark;
        g.setColour(gridLineColour(colours, line.tier, line.kind).withMultipliedAlpha(strengths[i]));
        if (line.tier == GridLine::Tier::outOfKey) {
            const float dashes[] = {2.0f, 3.0f};
            g.drawDashedLine(juce::Line<float>(px + 0.5f, 0.0f, px + 0.5f, h), dashes, 2, 1.0f);
        } else {
            drawGridLine(g, true, px, h, landmark);
        }
    }
}

// The explicit lines' labels along the top: the landmarks' first, then the rest, each skipped when it would overlap a
// label already placed or run off the edge at fit. Zoomed in, that choice stands, so no label jumps in or out.
void CurveEditorComponent::paintGridLabels(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                           const ThemeColours& colours) const {
    if (!grid_.has_value() || grid_->xLines.empty())
        return;
    const juce::Font font(juce::FontOptions(9.0f));
    g.setFont(font);
    g.setColour(colours.mutedText);
    const auto plot = plotBounds();
    const auto shown = explicitLabels(font, [&](double x) { return fitPixel(geometry, x); }, plot.getRight());
    const auto boxFor = [&](size_t i, float px) {
        const float textWidth = juce::GlyphArrangement::getStringWidth(font, grid_->xLines[i].label);
        return juce::Rectangle<float>(px + 2.0f, plot.getY() + 2.0f, textWidth + 1.0f, 11.0f);
    };
    std::vector<juce::Rectangle<float>> placed;
    for (const size_t i : shown) {
        placed.push_back(boxFor(i, std::floor(geometry.xForTime(grid_->xLines[i].x))));
        g.drawText(grid_->xLines[i].label, placed.back(), juce::Justification::left, false);
    }
    if (geometry.getView().isFit())
        return;

    // Zoomed in, the labels that had no room at fit ease in as it opens up.
    const auto fading = (float)juce::jlimit(0.0, 1.0, (geometry.getView().zoom() - 1.0) * 2.0);
    for (size_t i = 0; i < grid_->xLines.size(); ++i) {
        const auto& line = grid_->xLines[i];
        if (line.label.isEmpty() || line.x < model_.getMinX() || line.x > model_.getMaxX() ||
            std::find(shown.begin(), shown.end(), i) != shown.end())
            continue;
        const auto box = boxFor(i, std::floor(geometry.xForTime(line.x)));
        if (!geometry.isOnScreen(box.getCentreX(), box.getWidth()))
            continue;
        float room = 2.0f * kLabelEasePx;
        for (const auto& other : placed)
            room = juce::jmin(room, juce::jmax(other.getX() - box.getRight(), box.getX() - other.getRight()));
        const float alpha = juce::jlimit(0.0f, 1.0f, (room - kLabelGapPx) / kLabelEasePx) * fading;
        if (alpha <= 0.0f)
            continue;
        placed.push_back(box);
        g.setColour(colours.mutedText.withMultipliedAlpha(alpha));
        g.drawText(line.label, box, juce::Justification::left, false);
    }
}

/** The lines whose labels have room at fit, in the order they were given one: the landmarks' first. */
std::vector<size_t> CurveEditorComponent::explicitLabels(const juce::Font& font,
                                                         const std::function<float(double)>& pixelFor,
                                                         float right) const {
    std::vector<size_t> shown;
    std::vector<juce::Range<float>> placed;
    for (const bool landmarks : {true, false}) {
        for (size_t i = 0; i < grid_->xLines.size(); ++i) {
            const auto& line = grid_->xLines[i];
            if (line.label.isEmpty() || (line.tier == GridLine::Tier::landmark) != landmarks)
                continue;
            if (line.x < model_.getMinX() || line.x > model_.getMaxX())
                continue;
            const float x = std::floor(pixelFor(line.x)) + 2.0f;
            const juce::Range<float> box(x, x + juce::GlyphArrangement::getStringWidth(font, line.label) + 1.0f);
            if (box.getEnd() > right)
                continue;
            const juce::Range<float> padded(box.getStart() - kLabelGapPx, box.getEnd() + kLabelGapPx);
            if (std::any_of(placed.begin(), placed.end(), [&](const auto& r) { return r.intersects(padded); }))
                continue;
            placed.push_back(box);
            shown.push_back(i);
        }
    }
    return shown;
}

void CurveEditorComponent::paintGrid(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                     const ThemeColours& colours) const {
    const float h = plotBounds().getBottom();

    // guides_ set (the Filter shape editor): exactly its labelled lines, wherever the caller put them. While the
    // editor snaps, the snap lines are drawn first, under the guides; the guides are the landmarks (a zero line, the
    // labelled frequencies), and a switch hides them without touching the snap lines.
    if (guides_.has_value()) {
        if (grid_.has_value() && snapToGrid_) {
            paintGridLines(g, geometry, colours);
            paintGridLabels(g, geometry, colours);
        }
        if (!guidesVisible_)
            return;
        paintFineGuides(g, geometry, colours);
        g.setFont(juce::Font(9.0f));
        for (const auto& guide : guides_->x) {
            const int x = (int)geometry.xForTime(guide.position);
            g.setColour(colours.landmark);
            drawGridLine(g, true, (float)x, h, true);
            g.setColour(colours.mutedText);
            g.drawText(guide.label, x + 2, (int)h - 12, 48, 11, juce::Justification::left, false);
        }
        for (const auto& guide : guides_->y) {
            const int y = (int)geometry.yForLevel((float)guide.position);
            g.setColour(guide.emphasised ? colours.landmark : colours.grid);
            drawGridLine(g, false, (float)y, plotBounds().getRight(), guide.emphasised);
            g.setColour(colours.mutedText);
            g.drawText(guide.label, (int)plotBounds().getX() + 3, y - 12, 56, 11, juce::Justification::left, false);
        }
        return;
    }

    // grid_ set (the LFO card): a fixed xDivisions x yDivisions grid, in place of the nice-tick
    // time grid every other caller (the envelope card) still gets below.
    if (grid_.has_value()) {
        paintGridLines(g, geometry, colours);
        g.setFont(juce::Font(9.0f));
        g.setColour(colours.mutedText);
        for (const double t : gridXPositions()) {
            const float x = geometry.xForTime(t);
            const juce::String label = timeLabelFormatter_(t); // LFO's own formatter returns {}
            g.drawText(label, (int)x + 2, (int)h - 12, 48, 11, juce::Justification::left, false);
        }
        return;
    }

    const auto ticks = geometry.computeGridTicks();

    g.setColour(colours.grid);
    for (const double t : ticks)
        g.drawVerticalLine((int)geometry.xForTime(t), 0.0f, h);

    g.setFont(juce::Font(9.0f));
    g.setColour(colours.mutedText);
    for (const double t : ticks) {
        const float x = geometry.xForTime(t);
        const juce::String label = timeLabelFormatter_(t);
        g.drawText(label, (int)x + 2, (int)h - 12, 48, 11, juce::Justification::left, false);
    }
}

// How far the point at `progress` along a segment is drawn from its model place: the x offset blends linearly between
// the two nodes' offsets and the y offset by how far along the level change the point is, so the line meets both
// gliding nodes.
juce::Point<float> CurveEditorComponent::segmentTweenOffset(int seg, float progress, const CurveModel& shown) const {
    const auto start = pointTween_.offsetFor(seg);
    const auto end = pointTween_.offsetFor(seg + 1);
    const float from = model_.getNode(seg).y;
    const float to = model_.getNode(seg + 1).y;
    const float shape = to == from ? progress : (shown.valueAt(seg, progress) - from) / (to - from);
    return {start.x * (1.0f - progress) + end.x * progress, start.y * (1.0f - shape) + end.y * shape};
}

juce::Path CurveEditorComponent::getDrawnCurvePathForTest() const {
    juce::Path curvePath, fillPath;
    buildCurvePaths(currentGeometry(), curvePath, fillPath);
    return curvePath;
}

void CurveEditorComponent::paintCurve(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                      const ThemeColours& colours) const {
    juce::Path curvePath, fillPath;
    buildCurvePaths(geometry, curvePath, fillPath);
    if (curvePath.isEmpty())
        return;
    const float fade = morphTween_.alphaFor(0); // Reduce Motion: a restored line lands and fades in
    const float fill = kFillAlpha + (kReadOnlyFillAlpha - kFillAlpha) * readOnlyFade_.alpha();
    g.setColour(colours.curve.withAlpha(fill * fade));
    g.fillPath(fillPath);
    g.setColour(colours.curve.withMultipliedAlpha(fade));
    g.strokePath(curvePath, kCurveStroke);
}

// The model's line in pixels, sampled kCurveStepsPerSegment times per segment (a table's once), with each point drawn
// where the node glide has it now.
std::vector<juce::Point<float>> CurveEditorComponent::modelCurvePoints(const CurveEditorGeometry& geometry) const {
    std::vector<juce::Point<float>> points;
    const int numSegments = model_.getNumSegments();
    const int steps = numSegments >= kTableSegments ? 1 : kCurveStepsPerSegment;
    const CurveModel shown = drawnModel();
    for (int seg = 0; seg < numSegments; ++seg) {
        const juce::Point<float> segStart = geometry.nodePosition(seg);
        const juce::Point<float> segEnd = geometry.nodePosition(seg + 1);
        for (const float progress : geometry.segmentSamples(segStart.x, segEnd.x, steps)) {
            if (progress <= 0.0f && seg > 0)
                continue; // shared with the previous segment's last point
            const auto drift = segmentTweenOffset(seg, progress, shown);
            points.push_back({segStart.x + (segEnd.x - segStart.x) * progress + drift.x,
                              geometry.yForLevel(shown.valueAt(seg, progress)) + drift.y});
        }
    }
    return points;
}

// A zoomed line is mostly beyond the plot: what does not show is dropped, but for the one point each side that the line
// leaves the plot toward.
static void keepShownPart(std::vector<juce::Point<float>>& points, const CurveEditorGeometry& geometry) {
    if (geometry.getView().isFit())
        return;
    const auto axis = geometry.getAxisArea();
    const float left = axis.getX() - 2.0f * CurveEditorGeometry::kNodeInsetPx;
    const float right = axis.getRight() + 2.0f * CurveEditorGeometry::kNodeInsetPx;
    size_t first = 0;
    while (first + 2 < points.size() && points[first + 1].x < left)
        ++first;
    size_t last = points.size() - 1;
    while (last > first + 1 && points[last - 1].x > right)
        --last;
    points.erase(points.begin() + (std::ptrdiff_t)last + 1, points.end());
    points.erase(points.begin(), points.begin() + (std::ptrdiff_t)first);
}

// The fill follows the drawn line, so a morphing line takes its fill with it.
void CurveEditorComponent::buildCurvePaths(const CurveEditorGeometry& geometry, juce::Path& curvePath,
                                           juce::Path& fillPath) const {
    auto points = drawnCurvePoints(geometry);
    if (points.empty())
        return;
    keepShownPart(points, geometry);
    const float baselineY = geometry.yForLevel(fillBaselineLevel_);
    curvePath.startNewSubPath(points.front());
    fillPath.startNewSubPath(points.front().x, baselineY);
    fillPath.lineTo(points.front());
    for (size_t i = 1; i < points.size(); ++i) {
        curvePath.lineTo(points[i]);
        fillPath.lineTo(points[i]);
    }
    fillPath.lineTo(points.back().x, baselineY);
    fillPath.closeSubPath();
}

void CurveEditorComponent::paintPoint(juce::Graphics& g, juce::Point<float> at, float radius, bool square,
                                      bool filled) const {
    const auto area = juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(at);
    const float outline = point_crowding::outlineFor(1.5f, radius, kCornerRadius);
    if (filled)
        square ? g.fillRect(area) : g.fillEllipse(area);
    else
        square ? g.drawRect(area, outline) : g.drawEllipse(area.reduced(outline * 0.5f), outline);
}

void CurveEditorComponent::paintHandles(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                        const ThemeColours& colours) const {
    for (const auto& handle : drawnBendHandles(geometry)) {
        if (handle.alpha <= 0.0f || !geometry.isOnScreen(handle.at.x, kOffScreenReach))
            continue;
        const bool active =
            handle.segment >= 0 && hoveredKind_ == CurveHitKind::BendHandle && hoveredIndex_ == handle.segment;
        const float radius = active ? kBendHandleRadius + 1.5f : kBendHandleRadius;
        g.setColour(colours.curve.withAlpha((active ? 0.9f : 0.55f) * handle.alpha));
        g.drawEllipse(handle.at.x - radius, handle.at.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);
    }
    paintLeavingDots(g, geometry, colours);
    if (readOnly_)
        return;

    const auto ride = dotRideOffsets(geometry);
    const auto sizes = drawnDotSizes(geometry);
    for (const int i : stackOrder()) {
        const auto& node = model_.getNode(i);
        const juce::Point<float> pos = geometry.nodePosition(i) + pointTween_.offsetFor(i) +
                                       (ride.empty() ? juce::Point<float>() : ride[(size_t)i]);
        if (!geometry.isOnScreen(pos.x, kOffScreenReach))
            continue;
        const auto& size = sizes[(size_t)i];
        const float radius = size.radius;
        const float fade = pointTween_.alphaFor(i) * dotMorphFade(i);
        const auto ink = node.xMovable || node.yMovable ? colours.curve : colours.mutedText;
        // A dot too small for a hole is solid, so a dense run reads as a line and not as a row of rings.
        const auto fill =
            colours.background.interpolatedWith(ink, juce::jlimit(0.0f, 1.0f, (kHollowRadius - radius) / 1.5f));

        if (corners_) {
            g.setColour(fill.withMultipliedAlpha(fade));
            paintPoint(g, pos, radius, !node.smooth, true);
            g.setColour(colours.curve.withMultipliedAlpha(fade));
            paintPoint(g, pos, radius, !node.smooth, isSelected(i));
            continue;
        }
        if (const float lit = (radius - size.crowded) / (size.active - size.crowded); lit > 0.0f) {
            g.setColour(colours.curve.withAlpha(0.25f * juce::jmin(1.0f, lit)));
            g.fillEllipse(pos.x - radius - 4.0f, pos.y - radius - 4.0f, (radius + 4.0f) * 2.0f, (radius + 4.0f) * 2.0f);
        }
        g.setColour(fill.withMultipliedAlpha(fade));
        g.fillEllipse(pos.x - radius, pos.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour(ink.withMultipliedAlpha(fade));
        g.drawEllipse(pos.x - radius, pos.y - radius, radius * 2.0f, radius * 2.0f,
                      point_crowding::outlineFor(2.0f, radius, kNodeRadius));
    }
}

void CurveEditorComponent::paint(juce::Graphics& g) {
    const float w = (float)getWidth();
    const float h = (float)getHeight();
    if (w <= 0.0f || h <= 0.0f)
        return;

    ThemeColours colours = resolveThemeColours();
    colours.curve = getDrawnCurveColour();
    g.fillAll(colours.background);

    {
        // Everything of the plot stays inside the ring's band: lines run to the plot's edge, not the component's.
        juce::Graphics::ScopedSaveState plotState(g);
        g.reduceClipRegion(plotBounds().getSmallestIntegerContainer());
        const CurveEditorGeometry geometry = currentGeometry();
        dotSizes_->follow(dotsAtRest());
        if (backdrop_)
            backdrop_(g, geometry);
        paintGrid(g, geometry, colours);
        paintLineHighlight(g, geometry, colours);
        paintReferenceLine(g, geometry, colours);
        paintLeavingLine(g);
        paintCurve(g, geometry, colours);
        paintHandles(g, geometry, colours);
        paintPlayheadMarker(g, geometry, colours);
        boxSelect_.paintMarquee(g);
    }
    paintReadOnlyHint(g);
    paintFocusRing(g, getLocalBounds().toFloat(), *this);
}

namespace {
constexpr float kMarkerLineAlpha = 0.5f;
constexpr float kMarkerLineWidth = 1.0f;
} // namespace

// Both marks sit at sub-pixel positions, so the marker glides instead of stepping from pixel to pixel.
void CurveEditorComponent::paintPlayheadMarker(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                               const ThemeColours& colours) const {
    if (!playhead_.has_value())
        return;
    const juce::Point<float> pos = markerDotAt(geometry);
    if (const float line = markerLineFade_.alpha(); line > 0.0f) {
        g.setColour(colours.mutedText.withAlpha(kMarkerLineAlpha * line));
        g.fillRect(juce::Rectangle<float>(pos.x - kMarkerLineWidth * 0.5f, plotBounds().getY(), kMarkerLineWidth,
                                          plotBounds().getHeight()));
    }
    if (const float dot = markerDotFade_.alpha(); dot > 0.0f) {
        g.setColour(colours.markerDot.withAlpha(dot));
        g.fillEllipse(pos.x - kMarkerDotRadius, pos.y - kMarkerDotRadius, 2.0f * kMarkerDotRadius,
                      2.0f * kMarkerDotRadius);
    }
}

// ---- Dot sizes: crowded dots shrink (PointCrowding.h), one in use is full size, a size that jumps glides ----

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
    std::vector<int> picked;
    std::vector<juce::Point<float>> pickedPlaces;
    for (const int i : selection_.selected())
        if (i >= 0 && i < (int)sizes.size()) {
            picked.push_back(i);
            pickedPlaces.push_back(places[(size_t)i]);
        }
    const auto pickedRadii = point_crowding::groupRadii(pickedPlaces, active);
    for (size_t k = 0; k < picked.size(); ++k)
        sizes[(size_t)picked[k]].radius = pickedRadii[k];
    if (dragKind_ == DragKind::Node && dragIndex_ >= 0 && dragIndex_ < (int)sizes.size())
        sizes[(size_t)dragIndex_].radius = active;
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

// How much room a segment's bend handle has, 0 (it would sit on its dots or on another handle) to 1.
float CurveEditorComponent::bendHandleRoom(const CurveEditorGeometry& geometry, int segment) const {
    const auto handle = geometry.bendHandlePosition(segment);
    if (!handle.has_value())
        return 0.0f;
    float room = std::min(handle->getDistanceFrom(geometry.nodePosition(segment)),
                          handle->getDistanceFrom(geometry.nodePosition(segment + 1)));
    for (const int step : {-1, 1})
        for (int i = 1; i <= kHandleNeighbours; ++i) {
            const int other = segment + step * i;
            if (other < 0 || other >= model_.getNumSegments())
                break;
            const auto place = geometry.bendHandlePosition(other);
            if (!place.has_value())
                continue;
            if (std::abs(place->x - handle->x) >= kHandleClearPx)
                break;
            room = std::min(room, handle->getDistanceFrom(*place));
        }
    return point_crowding::ease((room - kHandleGonePx) / (kHandleClearPx - kHandleGonePx));
}

std::vector<float> CurveEditorComponent::getDrawnDotRadiiForTest() const {
    std::vector<float> radii;
    for (const auto& size : drawnDotSizes(currentGeometry()))
        radii.push_back(size.radius);
    return radii;
}

} // namespace synth::ui
