// ShapeDrawing.cpp -- lane draw shapes as shape curves: drawOnCurve and the strokes the mouse and the keyboard make.
#include "ShapeDrawing.h"
#include "Modules/Shapes/FewPoints.h"
#include "Timeline/AutomationRecorder.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/CustomLfoWaveFit.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/LaneShapeGenerator.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace synth::ui {

namespace {

constexpr double kEps = 1e-9;
/** Generating more than this many points is never worth it: the curve holds LfoCustomWave::kMaxPoints. */
constexpr long long kGenerateLimit = 4096;

/** The least height a freehand stroke is measured against (of the plot): the fit's tolerance is a share of the
    drawn height, and on a nearly flat stroke that would turn hand jitter into peaks and valleys. At a quarter of the
    plot, two pixels of jitter in a 300 px plot stay under the fit's 3%. */
constexpr double kMinFitHeight = 0.25;

using Point = LfoCustomWave::Point;

/** A lane breakpoint with the Hold curve keeps its value until the next beat; a curve point has no such mode, so
    the hold is drawn as a step: a second point at the next point's x with the held value. LfoCustomWave reads
    equal-x points as a vertical step. */
std::vector<Point> periodicPoints(const ShapeDrawStroke& s, double cycleWidth, int sinePointsPerCycle) {
    const auto points =
        generateShapePoints(s.shape, s.x0, s.x1, cycleWidth, (double)s.lo, (double)s.hi, sinePointsPerCycle);
    std::vector<Point> out;
    const int hold = static_cast<int>(synth::BreakpointCurve::Hold);
    for (size_t k = 0; k < points.size(); ++k) {
        out.push_back({(float)points[k].beat, (float)points[k].value, 0.0f});
        if (points[k].curve == hold && k + 1 < points.size())
            out.push_back({(float)points[k + 1].beat, (float)points[k].value, 0.0f});
    }
    return out;
}

/** The mouse samples thinned with the lane Pencil's rule; epsilon is the same fraction of the (0..1) level range. */
std::vector<Point> freehandPoints(const ShapeDrawStroke& s, double epsilon) {
    auto samples = s.freehand;
    std::stable_sort(samples.begin(), samples.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    std::vector<synth::AutomationRecorder::CapturedPoint> raw;
    for (const auto& p : samples) {
        if (!raw.empty() && std::abs(raw.back().beat - (double)p.x) < kEps)
            raw.back().value = (double)p.y; // equal x: the latest sample wins
        else
            raw.push_back({(double)p.x, (double)p.y});
    }
    if (raw.size() < 2)
        return {};
    const auto thinned = synth::AutomationRecorder::thinPoints(raw, epsilon);
    std::vector<Point> out;
    for (const auto& p : thinned)
        out.push_back({(float)p.beat, (float)p.value, 0.0f});
    return out;
}

/** The stroke as the fitter reads it, left to right: one entry per x, `before` and `after` differing where the pen
    moved straight up or down. A later pass over an x replaces the earlier one. */
std::vector<LaneBreak> freehandReadings(const std::vector<Point>& samples) {
    if (samples.empty())
        return {};
    const bool leftwards = samples.back().x < samples.front().x;
    std::vector<LaneBreak> runs; // in time order: consecutive samples at one x
    for (const auto& p : samples) {
        const double x = (double)p.x;
        const double y = (double)p.y;
        if (runs.empty() || std::abs(runs.back().beat - x) >= kEps)
            runs.push_back({x, y, y});
        else
            (leftwards ? runs.back().before : runs.back().after) = y;
    }
    std::stable_sort(runs.begin(), runs.end(), [](const LaneBreak& a, const LaneBreak& b) { return a.beat < b.beat; });
    std::vector<LaneBreak> out;
    for (const auto& r : runs) {
        if (!out.empty() && std::abs(out.back().beat - r.beat) < kEps)
            out.back() = r;
        else
            out.push_back(r);
    }
    return out;
}

/** The stroke fitted to at most `maxPoints` points and bends, the way "Create custom LFO" reads a lane. */
std::vector<Point> fittedPoints(const ShapeDrawStroke& s, int maxPoints) {
    const auto readings = freehandReadings(s.freehand);
    if (readings.size() < 2)
        return {};
    double low = readings.front().after;
    double high = low;
    for (const auto& r : readings) {
        low = std::min({low, r.before, r.after});
        high = std::max({high, r.before, r.after});
    }
    const double height = std::max(high - low, kMinFitHeight);
    const auto heightOf = [&](double y) { return (y - low) / height; };

    RangeCurve curve;
    curve.freehand = true;
    curve.start = readings.front().beat;
    curve.end = readings.back().beat;
    curve.startHeight = heightOf(readings.front().after);
    curve.endHeight = heightOf(readings.back().after);
    for (size_t i = 1; i + 1 < readings.size(); ++i)
        curve.breaks.push_back({readings[i].beat, heightOf(readings[i].before), heightOf(readings[i].after)});
    curve.heightAt = [&](double x) {
        const auto next = std::upper_bound(readings.begin(), readings.end(), x,
                                           [](double at, const LaneBreak& r) { return at < r.beat; });
        if (next == readings.begin())
            return heightOf(readings.front().after);
        if (next == readings.end())
            return heightOf(readings.back().after);
        const auto& a = *(next - 1);
        const double t = (x - a.beat) / (next->beat - a.beat);
        return heightOf(a.after + (next->before - a.after) * t);
    };

    std::vector<Point> out;
    for (const auto& p : fitWavePoints(curve, maxPoints))
        out.push_back({(float)p.beat, (float)(low + p.height * height), p.bend});
    return out;
}

/** The stroke as corners and smooth points: looser until it takes a handful, since a hand's own wobble is not worth a
    point. */
std::vector<Point> roundedPoints(const ShapeDrawStroke& s, int maxPoints) {
    std::vector<Point> line;
    for (const auto& r : freehandReadings(s.freehand)) {
        line.push_back({(float)r.beat, (float)r.before});
        if (r.after != r.before)
            line.push_back({(float)r.beat, (float)r.after});
    }
    for (const float tolerance : {0.015f, 0.02f, 0.03f, 0.05f})
        if (auto points = synth::shapes::fewPoints(line, tolerance, std::min(maxPoints, 48)))
            return *points;
    return fittedPoints(s, maxPoints);
}

/** One peak on each of `peaks` (ascending, inside the stretch): each line owns the stretch from the midpoint with its
    left neighbour to the midpoint with its right one (the stroke's ends for the first and last), the shape is low at
    those edges and at its top on the line. The lines are not evenly spaced on the curve's log-frequency axis
    (harmonics crowd together upward), so the rise and the fall of a peak can differ in width. A Sine is a raised
    cosine sampled `sineHalf` points per side; Triangle rises and falls straight; Square is high over the middle half
    of the line's stretch; Saw climbs to the line and drops on it. A line at the stroke's very end starts or ends the
    stroke at the top. */
std::vector<Point> peakedPoints(const ShapeDrawStroke& s, const std::vector<double>& peaks, int sineHalf) {
    const double lo = (double)s.lo;
    const double hi = (double)s.hi;
    const double mid = (lo + hi) * 0.5;
    std::vector<Point> out;
    const auto add = [&out](double x, double y) {
        if (!out.empty() && out.back().x == (float)x && std::abs((double)out.back().y - y) < 1e-6)
            return; // a shared edge or the top reached from both sides: one point
        out.push_back({(float)x, (float)y, 0.0f});
    };
    const auto sineSide = [&](double from, double to, bool rising) {
        for (int k = 0; k <= sineHalf; ++k) {
            const double f = (double)k / (double)sineHalf;
            const double phase = rising ? 0.5 * f : 0.5 + 0.5 * f;
            add(from + (to - from) * f, mid - (hi - lo) * 0.5 * std::cos(6.283185307179586 * phase));
        }
    };
    for (size_t i = 0; i < peaks.size(); ++i) {
        const double peak = peaks[i];
        const double left = i == 0 ? s.x0 : (peaks[i - 1] + peak) * 0.5;
        const double right = i + 1 == peaks.size() ? s.x1 : (peak + peaks[i + 1]) * 0.5;
        const bool rises = peak - left > kEps;
        const bool falls = right - peak > kEps;
        switch (s.shape) {
        case DrawShape::Sine:
            if (rises)
                sineSide(left, peak, true);
            add(peak, hi);
            if (falls)
                sineSide(peak, right, false);
            break;
        case DrawShape::Triangle:
            if (rises)
                add(left, lo);
            add(peak, hi);
            if (falls)
                add(right, lo);
            break;
        case DrawShape::Square: {
            const double q1 = (left + peak) * 0.5;
            const double q3 = (peak + right) * 0.5;
            if (rises) {
                add(left, lo);
                add(q1, lo);
            }
            add(q1, hi);
            add(q3, hi);
            if (falls) {
                add(q3, lo);
                add(right, lo);
            }
            break;
        }
        case DrawShape::Saw:
            if (rises)
                add(left, mid);
            add(peak, hi);
            if (falls) {
                add(peak, lo);
                add(right, mid);
            }
            break;
        case DrawShape::Free:
        case DrawShape::Line:
        case DrawShape::Steps:   // follows the mouse: steppedCurve()
        case DrawShape::Noise:   // a lane shape only (kWindowDrawShapes)
        case DrawShape::Formula: // replaces the whole curve from its box, never a stroke
            break;
        }
    }
    return out;
}

/** `current` with its points inside [x0, x1] swapped for `drawn`. */
LfoCustomWave spliced(const LfoCustomWave& current, const std::vector<Point>& drawn, double x0, double x1) {
    LfoCustomWave out;
    for (const auto& p : current.points)
        if ((double)p.x < x0 - kEps || (double)p.x > x1 + kEps)
            out.points.push_back(p);
    out.points.insert(out.points.end(), drawn.begin(), drawn.end());
    std::stable_sort(out.points.begin(), out.points.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    return out;
}

/** `current` with every cell the pen went through held at the last level it had there. The curve keeps its levels right
    up to both ends of the stretch. */
LfoCustomWave steppedCurve(const LfoCustomWave& current, const ShapeDrawStroke& s) {
    const int cells = std::max(1, (int)std::lround(1.0 / s.cycleWidth));
    const auto cellOf = [&](double x) { return std::clamp((int)std::floor(x * cells + kEps), 0, cells - 1); };
    std::vector<std::optional<float>> levels((size_t)cells);
    int previous = -1;
    float from = 0.0f;
    for (const auto& p : s.freehand) {
        const int cell = cellOf((double)p.x);
        const int way = cell > previous ? 1 : -1;
        if (previous >= 0)
            for (int c = previous + way; c != cell && cell != previous; c += way) // a fast hand skips cells
                levels[(size_t)c] = from + (p.y - from) * (float)(c - previous) / (float)(cell - previous);
        levels[(size_t)cell] = p.y;
        previous = cell;
        from = p.y;
    }
    const auto drawn = [&](int c) { return c >= 0 && c < cells && levels[(size_t)c].has_value(); };
    std::vector<Point> steps;
    const auto add = [&steps](double x, float y) {
        const auto n = steps.size();
        if (n >= 2 && steps[n - 1].y == y && steps[n - 2].y == y)
            steps.back().x = (float)x; // one run at one level
        else if (n == 0 || steps.back().x != (float)x || steps.back().y != y)
            steps.push_back({(float)x, y});
    };
    int first = -1, last = -1;
    for (int c = 0; c < cells; ++c) {
        if (!drawn(c))
            continue;
        if (first < 0) {
            first = c;
            if (c > 0)
                add((double)c / cells, current.evaluate(std::nextafter((float)c / (float)cells, 0.0f)));
        }
        add((double)c / cells, *levels[(size_t)c]);
        add((double)(c + 1) / cells, *levels[(size_t)c]);
        last = c;
    }
    if (first < 0)
        return current;
    if (last + 1 < cells)
        add((double)(last + 1) / cells, current.evaluate((float)(last + 1) / (float)cells));
    return spliced(current, steps, (double)first / cells, (double)(last + 1) / cells);
}

/** `wave` as the outcome of a stroke over `current`: sanitised, and unchanged when it says the same. */
ShapeDrawResult finished(const LfoCustomWave& current, LfoCustomWave wave, double cycles) {
    ShapeDrawResult result;
    wave.sanitise();
    result.changed = !(wave == current);
    result.curve = result.changed ? wave : current;
    result.cycles = cycles;
    return result;
}

} // namespace

ShapeDrawResult drawOnCurve(const LfoCustomWave& current, const ShapeDrawStroke& s) {
    ShapeDrawResult result;
    result.curve = current;
    const auto finish = [&](LfoCustomWave wave, double cycles) {
        const int peaks = result.peaks;
        result = finished(current, std::move(wave), cycles);
        result.peaks = peaks;
        return result;
    };
    const auto tooMany = [&] {
        result.refusal = "Too many points for one shape (" + juce::String(LfoCustomWave::kMaxPoints) +
                         " at most): draw a shorter stretch";
        return result;
    };

    if (s.shape == DrawShape::Free) {
        // A long squiggle is thinned harder until it fits the point cap, instead of being refused.
        for (double eps = synth::AutomationRecorder::kThinningEpsilonFraction; eps < 1.0; eps *= 2.0) {
            const auto drawn = freehandPoints(s, eps);
            if (drawn.size() < 2)
                return result;
            auto wave = spliced(current, drawn, (double)drawn.front().x, (double)drawn.back().x);
            if ((int)wave.points.size() <= LfoCustomWave::kMaxPoints)
                return finish(std::move(wave), 0.0);
        }
        return tooMany();
    }

    if (s.shape == DrawShape::Steps) {
        if (s.freehand.empty() || s.cycleWidth <= kEps)
            return result;
        auto wave = steppedCurve(current, s);
        return (int)wave.points.size() > LfoCustomWave::kMaxPoints ? tooMany() : finish(std::move(wave), 0.0);
    }

    const double span = s.x1 - s.x0;
    if (span <= kEps)
        return result;
    if (s.shape == DrawShape::Line) {
        auto wave = spliced(current, {{(float)s.x0, s.y0, 0.0f}, {(float)s.x1, s.y1, 0.0f}}, s.x0, s.x1);
        return (int)wave.points.size() > LfoCustomWave::kMaxPoints ? tooMany() : finish(std::move(wave), 0.0);
    }
    if (!isPeriodicShape(s.shape))
        return result;
    if (!s.peaks.empty()) {
        // A pitch grid: one peak per line inside the stretch. A Sine thins its sides until they fit the point cap.
        std::vector<double> inside;
        for (const double x : s.peaks)
            if (x >= s.x0 - kEps && x <= s.x1 + kEps)
                inside.push_back(juce::jlimit(s.x0, s.x1, x));
        if (inside.empty())
            return result;
        for (const int sineHalf : {8, 4, 2, 1}) {
            auto wave = spliced(current, peakedPoints(s, inside, sineHalf), s.x0, s.x1);
            if ((int)wave.points.size() <= LfoCustomWave::kMaxPoints) {
                result.peaks = (int)inside.size();
                return finish(std::move(wave), (double)inside.size());
            }
            if (s.shape != DrawShape::Sine)
                break;
        }
        return tooMany();
    }
    if (s.cycleWidth <= kEps)
        return result;

    // The asked-for cycle width first; when its points do not fit, the most whole cycles that do. A Sine thins its
    // points per cycle (16, 8, 4) before a count is given up, so it reaches far more cycles than 16 points each allow.
    const std::vector<int> densities = s.shape == DrawShape::Sine ? std::vector<int>{kSinePointsPerCycle, 8, 4}
                                                                  : std::vector<int>{kSinePointsPerCycle};
    const double asked = span / s.cycleWidth;
    std::vector<double> cycleCounts{asked};
    for (int k = (int)std::floor(asked - kEps); k >= 1; --k)
        if (std::abs((double)k - asked) > kEps)
            cycleCounts.push_back((double)k);
    for (const double cycles : cycleCounts) {
        const double width = span / cycles;
        for (const int density : densities) {
            if (estimateShapePointCount(s.shape, s.x0, s.x1, width, density) > kGenerateLimit)
                continue;
            const auto drawn = periodicPoints(s, width, density);
            if (drawn.size() < 2)
                continue;
            auto wave = spliced(current, drawn, s.x0, s.x1);
            if ((int)wave.points.size() <= LfoCustomWave::kMaxPoints)
                return finish(std::move(wave), cycles);
        }
    }
    return tooMany();
}

ShapeDrawResult commitOnCurve(const LfoCustomWave& current, const ShapeDrawStroke& s) {
    // The thinned line decides whether there is anything to draw and whether it fits, as the preview showed.
    auto thinned = drawOnCurve(current, s);
    if (s.shape != DrawShape::Free || !thinned.changed)
        return thinned;
    const auto ends = std::minmax_element(s.freehand.begin(), s.freehand.end(),
                                          [](const Point& a, const Point& b) { return a.x < b.x; });
    const double x0 = (double)ends.first->x;
    const double x1 = (double)ends.second->x;
    const int kept = (int)spliced(current, {}, x0, x1).points.size();
    const int room = LfoCustomWave::kMaxPoints - kept;
    if (room < 2)
        return thinned;
    auto wave = spliced(current, s.roundsPoints ? roundedPoints(s, room) : fittedPoints(s, room), x0, x1);
    // A stroke of nothing but corners can fit no shorter than it thins.
    if ((int)wave.points.size() > LfoCustomWave::kMaxPoints || wave.points.size() > thinned.curve.points.size())
        return thinned;
    return finished(current, std::move(wave), 0.0);
}

int maxDrawableCycles(const LfoCustomWave& current, const ShapeDrawStroke& stroke) {
    const double span = stroke.x1 - stroke.x0;
    if (span <= kEps)
        return 1;
    const auto fits = [&](int n) {
        auto s = stroke;
        s.cycleWidth = span / (double)n;
        const auto result = drawOnCurve(current, s);
        return result.changed && result.refusal.isEmpty() && std::abs(result.cycles - (double)n) < 1e-6;
    };
    int lo = 1, hi = kMaxDrawCycles; // the largest n that fits lies in lo..hi (1 when nothing does)
    while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (fits(mid))
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

ShapeDrawStroke spanStroke(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range, double x0,
                           double x1) {
    ShapeDrawStroke s;
    s.shape = shape;
    s.x0 = x0;
    s.x1 = x1;
    s.lo = range.lo;
    s.hi = range.hi;
    s.cycleWidth = (x1 - x0) / (double)juce::jmax(1, range.cycles);
    if (shape == DrawShape::Steps) { // the curve itself, in steps
        constexpr int kSteps = 16;
        s.cycleWidth = 1.0 / kSteps;
        for (int i = 0; i < kSteps; ++i)
            if (const double middle = (i + 0.5) / kSteps; middle >= x0 && middle <= x1)
                s.freehand.push_back({(float)middle, current.evaluate((float)middle)});
    }
    if (shape == DrawShape::Line) {
        s.y0 = current.evaluate((float)x0);
        s.y1 = current.evaluate((float)juce::jmin(x1, 0.999999));
        if (x1 >= 1.0 && !current.points.empty())
            s.y1 = current.points.back().y;
    }
    return s;
}

ShapeDrawStroke wholeCurveStroke(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range) {
    auto s = spanStroke(shape, current, range, 0.0, 1.0);
    if (shape == DrawShape::Line && !current.points.empty()) {
        s.y0 = current.points.front().y;
        s.y1 = current.points.back().y;
    }
    return s;
}

LfoCustomWave curveForDrawShape(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range) {
    if (shape == DrawShape::Free)
        return current;
    return drawOnCurve(current, wholeCurveStroke(shape, current, range)).curve;
}

} // namespace synth::ui
