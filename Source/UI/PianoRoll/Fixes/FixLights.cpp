#include "FixLights.h"

#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

namespace synth::ui {

FixLights::FixLights(juce::Component& owner, std::function<void()> repaintLights, std::function<void()> repaintGhosts)
    : owner_(owner)
    , repaintLights_(std::move(repaintLights))
    , repaintGhosts_(std::move(repaintGhosts))
    , vblank_(&owner) {}

FixLights::~FixLights() {
    lightDriver_.stop(vblank_);
    ghostDriver_.stop(vblank_);
}

bool FixLights::animates() const {
    return (force_ || owner_.isShowing()) && !animationsOff() && !prefersReducedMotion();
}

bool FixLights::anyLit() const noexcept {
    return std::any_of(lit_.begin(), lit_.end(), [](bool on) { return on; });
}

// One clock for every light: each runs from what it shows now, on its own length, so a light that comes on while
// another goes out neither waits nor jumps.
void FixLights::set(const std::array<bool, kCount>& lit, double delayMs) {
    if (lit == lit_)
        return;
    lit_ = lit;
    from_ = shown_;
    const auto place = [this, delayMs](double ms) {
        for (std::size_t i = 0; i < kCount; ++i) {
            const double done = lit_[i] ? (ms - delayMs) / kInMs : ms / kOutMs;
            shown_[i] = from_[i] + ((lit_[i] ? 1.0f : 0.0f) - from_[i]) * (float)juce::jlimit(0.0, 1.0, done);
        }
        repaintLights_();
    };
    const double total = std::max(delayMs + kInMs, kOutMs);
    if (!animates()) {
        lightDriver_.stop(vblank_);
        place(total);
        return;
    }
    lightDriver_.start(
        vblank_, total, [](float t) { return t; }, [place, total](float t) { place(t * total); },
        [place, total] { place(total); });
}

void FixLights::clear() {
    lightDriver_.stop(vblank_);
    ghostDriver_.stop(vblank_);
    lit_ = {};
    shown_ = {};
    ghosts_.clear();
    leaving_.clear();
    ghostAlpha_ = leavingAlpha_ = 0.0f;
}

void FixLights::showGhosts(std::vector<FixGhost> ghosts) {
    if (ghosts == ghosts_)
        return;
    if (!ghosts_.empty()) {
        leaving_ = std::move(ghosts_);
        leavingFrom_ = ghostAlpha_;
    } else {
        leavingFrom_ = leavingAlpha_;
    }
    ghosts_ = std::move(ghosts);
    const auto place = [this](float t) {
        ghostAlpha_ = ghosts_.empty() ? 0.0f : t;
        leavingAlpha_ = leavingFrom_ * (1.0f - t);
        if (t >= 1.0f)
            leaving_.clear();
        repaintGhosts_();
    };
    if (!animates()) {
        ghostDriver_.stop(vblank_);
        place(1.0f);
        return;
    }
    place(0.0f);
    ghostDriver_.start(vblank_, kGhostMs, [](float t) { return t; }, place, [place] { place(1.0f); });
}

void FixLights::forEachGhost(const std::function<void(const FixGhost&, float)>& visit) const {
    for (const auto& ghost : leaving_)
        visit(ghost, leavingAlpha_);
    for (const auto& ghost : ghosts_)
        visit(ghost, ghostAlpha_);
}

} // namespace synth::ui
