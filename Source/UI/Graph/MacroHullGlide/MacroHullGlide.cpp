// MacroHullGlide.cpp -- the border glide's arming rule and its per-edge offset.

#include "MacroHullGlide.h"

// A border already mid-glide is in `before` at its drawn position, so a second arm restarts it from where it
// is on screen rather than from where its first glide began.
bool MacroHullGlide::arm(const Hulls& before, const Hulls& after) {
    from_.clear();
    to_.clear();
    followsCards_ = false;
    progress_ = 0.0f;
    for (const auto& [id, was] : before) {
        const auto it = after.find(id);
        if (it == after.end() || it->second == was || was.isEmpty() || it->second.isEmpty())
            continue;
        from_[id] = was;
        to_[id] = it->second;
    }
    return isLive();
}

void MacroHullGlide::followCards(const synth::ui::ExitEnterTimeline::BorderSpan& span) noexcept {
    followsCards_ = true;
    span_ = span;
}

void MacroHullGlide::applyAtMs(double elapsedMs) noexcept {
    progress_ = synth::ui::ExitEnterTimeline::borderProgress(span_, elapsedMs);
}

void MacroHullGlide::applyTweenAt(float t) noexcept { progress_ = juce::jlimit(0.0f, 1.0f, t); }

void MacroHullGlide::finish() noexcept {
    from_.clear();
    to_.clear();
    followsCards_ = false;
    progress_ = 1.0f;
}

// Each edge is offset from the LIVE border by what is left of its starting offset, rather than lerped
// between two fixed rectangles: the live border can keep moving during the glide (a member still being
// dragged, a neighbour pushed aside) and the drawn one must still land on it.
juce::Rectangle<int> MacroHullGlide::apply(const juce::String& macroId, juce::Rectangle<int> target,
                                           const std::optional<Ghost>& ghost) const {
    const auto from = from_.find(macroId);
    if (from == from_.end())
        return target;
    const auto& to = to_.at(macroId);
    const float left = 1.0f - progress_;
    const auto edge = [left](int live, int was, int settled) {
        return live + juce::roundToInt((was - settled) * left);
    };
    auto x1 = edge(target.getX(), from->second.getX(), to.getX());
    auto y1 = edge(target.getY(), from->second.getY(), to.getY());
    auto x2 = edge(target.getRight(), from->second.getRight(), to.getRight());
    auto y2 = edge(target.getBottom(), from->second.getBottom(), to.getBottom());
    if (ghost && followsCards_ && !ghost->full.isEmpty()) {
        // The border keeps the margin it had around the whole card (where the card was inside it), measured from the
        // starting border; it holds the card's drawn edge plus that margin, weighted down to nothing as the card
        // dwindles (below kLetGoBelowScale), and only ever stretches the eased border outward.
        const float t = juce::jlimit(0.0f, 1.0f, ghost->scale / kLetGoBelowScale);
        const float w = t * t * (3.0f - 2.0f * t);
        const auto& was = from->second;
        const auto& full = ghost->full;
        const auto& now = ghost->painted;
        const auto hold = [w](float eased, float held, float settled, bool outwardIsLess) {
            if (std::abs(held) > 5.0e5f || std::abs(held - settled) > 5.0e5f)
                return eased;
            const float pulled = settled + w * (held - settled);
            return outwardIsLess ? juce::jmin(eased, pulled) : juce::jmax(eased, pulled);
        };
        // An edge the card does not hug (the border is far from it there) is not held by it.
        const auto margin = [](float hullEdge, float cardEdge) {
            const float m = std::abs(hullEdge - cardEdge);
            return m > kHugsWithin ? 1.0e6f : m;
        };
        x1 = juce::roundToInt(hold(static_cast<float>(x1),
                                   now.getX() - margin(static_cast<float>(was.getX()), full.getX()),
                                   static_cast<float>(target.getX()), true));
        y1 = juce::roundToInt(hold(static_cast<float>(y1),
                                   now.getY() - margin(static_cast<float>(was.getY()), full.getY()),
                                   static_cast<float>(target.getY()), true));
        x2 = juce::roundToInt(hold(static_cast<float>(x2),
                                   now.getRight() + margin(static_cast<float>(was.getRight()), full.getRight()),
                                   static_cast<float>(target.getRight()), false));
        y2 = juce::roundToInt(hold(static_cast<float>(y2),
                                   now.getBottom() + margin(static_cast<float>(was.getBottom()), full.getBottom()),
                                   static_cast<float>(target.getBottom()), false));
    }
    return juce::Rectangle<int>::leftTopRightBottom(x1, y1, x2, y2);
}
