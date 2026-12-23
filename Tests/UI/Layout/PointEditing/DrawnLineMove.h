// DrawnLineMove.h -- how far a drawn lane segment moved between two frames, in screen pixels. A segment is drawn as a
// monotone polyline from its left point to its right point (columns every 2 px plus the point vertices, a step being
// two vertices on one column), so every line at 45 degrees across it, running from up-right to down-left in its own
// direction, crosses each frame's line exactly once. The move is the largest gap between the two crossings over all
// such lines, in pixels along the line. Each gap is a distance from a point of one frame to a point of the other, so
// the move is never under the true (Hausdorff) distance, and at most about 1.4 times it: a flat rising by a pixel, a
// steep edge sliding sideways by a pixel and a rounded corner squaring off each read as what they move, unlike a
// vertical measure, which reads a sliding edge as its height.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace drawn_line {

struct Pt {
    double x = 0.0;
    double y = 0.0;
};
using Line = std::vector<Pt>;

namespace detail {
struct Diag {
    double c = 0.0; // position across the 45-degree lines: x + rise
    double u = 0.0; // position along them: x - rise
};

// The line in (c, u), `rise` measured from the segment's first point toward its end, so both grow along it.
inline std::vector<Diag> diagonals(const Line& line) {
    std::vector<Diag> out;
    const double y0 = line.empty() ? 0.0 : line.front().y;
    for (const auto& p : line) {
        const double rise = std::abs(p.y - y0);
        out.push_back({p.x + rise, p.x - rise});
    }
    return out;
}

// The range of u where the line crosses c (a piece along the 45-degree direction gives a range); lo > hi outside it.
// c never decreases along the line, so the crossing is found by bisection.
inline void uAt(const std::vector<Diag>& line, double c, double& lo, double& hi) {
    lo = 1e300;
    hi = -1e300;
    const auto first = std::lower_bound(line.begin(), line.end(), c, [](const Diag& d, double v) { return d.c < v; });
    for (auto it = first; it != line.end() && it->c == c; ++it) {
        lo = std::min(lo, it->u);
        hi = std::max(hi, it->u);
    }
    if (first != line.begin() && first != line.end() && first->c > c) {
        const auto& a = *(first - 1);
        const double u = a.u + (first->u - a.u) * (c - a.c) / (first->c - a.c);
        lo = std::min(lo, u);
        hi = std::max(hi, u);
    }
}
} // namespace detail

/** How far the segment moved from `a` to `b`, in pixels (see the file comment). Both start at the same point. */
inline double move(const Line& a, const Line& b) {
    const auto da = detail::diagonals(a);
    const auto db = detail::diagonals(b);
    double worst = 0.0;
    const auto probe = [&](double c) {
        double aLo, aHi, bLo, bHi;
        detail::uAt(da, c, aLo, aHi);
        detail::uAt(db, c, bLo, bHi);
        if (aLo > aHi || bLo > bHi)
            return;
        const double gap = std::max({0.0, aLo - bHi, bLo - aHi});
        worst = std::max(worst, gap / std::sqrt(2.0));
    };
    for (const auto& p : da)
        probe(p.c);
    for (const auto& p : db)
        probe(p.c);
    return worst;
}

} // namespace drawn_line
