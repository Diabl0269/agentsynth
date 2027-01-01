#include "PointDotSizes.h"
#include <cmath>

namespace synth::ui {

namespace {
bool samePlace(juce::Point<double> a, juce::Point<double> b) {
    return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-6;
}
} // namespace

void PointDotSizes::glide(const PointDot& from, const PointDot& to) {
    if (std::abs(from.radius - to.radius) > 0.01f)
        tween_.retarget(to.key, {from.radius, 0.0f}, {to.radius, 0.0f});
}

// Both lists run left to right, so one walk pairs them. A dot with no partner is new and has no size to glide from (its
// editor grows it in); an old one with none has left.
void PointDotSizes::changed(std::vector<PointDot> dots) {
    std::vector<PointDot> before = std::move(rested_);
    for (auto& dot : before)
        dot.radius = drawn(dot.key, dot.radius);
    tween_.clear(); // its keys may name other dots now; the sizes drawn are in `before`
    left_.clear();
    rested_ = std::move(dots);
    if (before.size() == rested_.size()) {
        for (size_t i = 0; i < before.size(); ++i)
            glide(before[i], rested_[i]);
        return;
    }
    size_t next = 0;
    const auto leave = [&](size_t end) {
        for (; next < end; ++next)
            left_[before[next].key] = before[next].radius;
    };
    for (const auto& dot : rested_) {
        size_t at = next;
        while (at < before.size() && before[at].place.x <= dot.place.x + 1e-9 &&
               !samePlace(before[at].place, dot.place))
            ++at;
        if (at == before.size() || !samePlace(before[at].place, dot.place))
            continue;
        leave(at);
        glide(before[at], dot);
        ++next;
    }
    leave(before.size());
}

void PointDotSizes::clear() {
    tween_.clear();
    rested_.clear();
    left_.clear();
}

float PointDotSizes::drawn(Key key, float radius) const { return std::max(0.0f, radius + tween_.offsetFor(key).x); }

float PointDotSizes::leaving(Key key, float fallback) const {
    const auto it = left_.find(key);
    return it == left_.end() ? fallback : it->second;
}

} // namespace synth::ui
