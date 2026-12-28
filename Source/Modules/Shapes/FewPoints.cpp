#include "FewPoints.h"

#include "Modules/Lfo/SmoothCurve.h"
#include <algorithm>
#include <cmath>

namespace synth::shapes {

namespace {

using Point = LfoCustomWave::Point;

/** Two points closer than this with a level apart are a step: a sampled formula has no closer ones. */
constexpr float kStepWidth = 1.0f / 1500.0f;
/** How far to each side of a sample its turn is measured. */
constexpr double kTurnReach = 0.012;
/** The least turn that is a corner, in heights per width. */
constexpr double kLeastTurn = 1.2;

/** A stretch between two steps, sampled evenly. */
struct Piece {
    double x0 = 0.0, x1 = 0.0;
    std::vector<double> y;
    int last() const { return (int)y.size() - 1; }
    double xAt(int i) const { return x0 + (x1 - x0) * i / last(); }
};

/** A chosen sample of a piece. */
struct Chosen {
    int at = 0;
    bool smooth = false;
};

std::vector<Piece> piecesOf(const std::vector<Point>& line, float tolerance) {
    constexpr double kSamplesPerWidth = 1024.0;
    std::vector<Piece> pieces;
    for (size_t from = 0; from < line.size();) {
        size_t to = from;
        while (to + 1 < line.size() &&
               !(line[to + 1].x - line[to].x <= kStepWidth && std::abs(line[to + 1].y - line[to].y) > tolerance))
            ++to;
        Piece piece{line[from].x, line[to].x, {}};
        const int steps = std::max(1, (int)std::ceil((piece.x1 - piece.x0) * kSamplesPerWidth));
        size_t k = from;
        for (int i = 0; i <= steps && to > from; ++i) {
            const double x = piece.x0 + (piece.x1 - piece.x0) * i / steps;
            while (k + 1 < to && line[k + 1].x <= x)
                ++k;
            const auto &a = line[k], &b = line[k + 1];
            const double along = b.x > a.x ? std::clamp((x - a.x) / (b.x - a.x), 0.0, 1.0) : 1.0;
            piece.y.push_back(a.y + (b.y - a.y) * along);
        }
        if (to > from && piece.x1 > piece.x0)
            pieces.push_back(std::move(piece));
        from = to + 1;
    }
    return pieces;
}

/** How much the slope changes over sample `i`, looking `reach` samples to each side. */
double turnAt(const Piece& p, int i, int reach) {
    const double width = (p.x1 - p.x0) * reach / p.last();
    return std::abs(p.y[(size_t)(i + reach)] - 2.0 * p.y[(size_t)i] + p.y[(size_t)(i - reach)]) / width;
}

// A corner turns as much over a short reach as over a long one; a curve turns half as much over half the reach.
void addCorners(const Piece& p, std::vector<Chosen>& chosen) {
    const int reach = std::max(2, (int)std::lround(kTurnReach / (p.x1 - p.x0) * p.last()));
    const auto turn = [&](int i) { return turnAt(p, i, reach); };
    for (int i = reach; i + reach <= p.last(); ++i) {
        const double here = turn(i);
        if (here < kLeastTurn || turnAt(p, i, reach / 2) < 0.75 * here)
            continue;
        bool sharpest = true;
        for (int k = std::max(reach, i - reach); k <= std::min(p.last() - reach, i + reach) && sharpest; ++k)
            sharpest = k < i ? turn(k) < here : turn(k) <= here;
        if (sharpest)
            chosen.push_back({i, false});
    }
}

/** The peaks and valleys that stand out by more than `least`: a smooth point is level exactly there. */
void addPeaks(const Piece& p, double least, std::vector<Chosen>& chosen) {
    int low = 0, high = 0, direction = 0;
    const auto put = [&](int at) {
        if (at > 0 && at < p.last() &&
            std::none_of(chosen.begin(), chosen.end(), [&](const Chosen& c) { return std::abs(c.at - at) <= 2; }))
            chosen.push_back({at, true});
    };
    for (int i = 1; i <= p.last(); ++i) {
        const double y = p.y[(size_t)i];
        if (y > p.y[(size_t)high])
            high = i;
        if (y < p.y[(size_t)low])
            low = i;
        if (direction >= 0 && p.y[(size_t)high] - y > least) {
            put(high);
            direction = -1;
            low = i;
        } else if (direction <= 0 && y - p.y[(size_t)low] > least) {
            put(low);
            direction = 1;
            high = i;
        }
    }
}

/** The sample that the curve through `chosen` misses most, or -1 when every one is within `tolerance`. */
int worstMiss(const Piece& p, const std::vector<Chosen>& chosen, double tolerance) {
    const auto pointAt = [&](int k) {
        const auto& c = chosen[(size_t)k];
        struct {
            double x, y;
            bool smooth;
        } point{p.xAt(c.at), p.y[(size_t)c.at], c.smooth};
        return point;
    };
    int at = -1;
    double worst = tolerance;
    for (int k = 0; k + 1 < (int)chosen.size(); ++k) {
        const int a = chosen[(size_t)k].at, b = chosen[(size_t)k + 1].at;
        const auto slopes = stretchSlopes(k, (int)chosen.size(), pointAt);
        for (int i = a + 1; i < b; ++i) {
            const double y =
                p.y[(size_t)a] + (p.y[(size_t)b] - p.y[(size_t)a]) * slopes.riseAt((double)(i - a) / (double)(b - a));
            if (const double miss = std::abs(y - p.y[(size_t)i]); miss > worst) {
                worst = miss;
                at = i;
            }
        }
    }
    return at;
}

} // namespace

std::optional<std::vector<Point>> fewPoints(const std::vector<Point>& line, float tolerance, int maxPoints) {
    std::vector<Point> out;
    if (line.size() < 2)
        return std::nullopt;
    for (const auto& piece : piecesOf(line, tolerance)) {
        std::vector<Chosen> chosen{{0, false}, {piece.last(), false}};
        const auto sort = [&] {
            std::sort(chosen.begin(), chosen.end(), [](const Chosen& a, const Chosen& b) { return a.at < b.at; });
        };
        if (piece.last() > 8)
            addCorners(piece, chosen);
        addPeaks(piece, 1.5 * tolerance, chosen);
        sort();
        for (int miss = worstMiss(piece, chosen, tolerance); miss >= 0; miss = worstMiss(piece, chosen, tolerance)) {
            if ((int)(out.size() + chosen.size()) >= maxPoints)
                return std::nullopt;
            chosen.push_back({miss, true});
            sort();
        }
        for (const auto& c : chosen)
            out.push_back({(float)piece.xAt(c.at), (float)piece.y[(size_t)c.at], 0.0f, c.smooth});
    }
    if (out.size() < 2 || (int)out.size() > maxPoints)
        return std::nullopt;
    return out;
}

} // namespace synth::shapes
