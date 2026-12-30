#include "GrooveGhosts.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>

namespace synth::ui {

GrooveGhosts::GrooveGhosts(juce::Component& owner)
    : owner_(owner)
    , vblank_(&owner) {}

GrooveGhosts::~GrooveGhosts() { driver_.stop(vblank_); }

// Every run starts from what is drawn at that moment, so a slider dragged through many amounts never jumps back.
void GrooveGhosts::show(const NoteMoves& moves) {
    if (moves == moves_)
        return;
    const bool reduced = prefersReducedMotion();
    // An outline on its way out does not turn round: the note gets a new one that fades in over it.
    const auto travels = [&](const Outline& o, double start) {
        return o.alphaTo > 0.0f && !(reduced && o.to != start);
    };
    std::vector<Outline> next;
    for (const auto& move : moves) {
        const auto drawn = std::find_if(outlines_.begin(), outlines_.end(), [&](const Outline& o) {
            return o.id == move.first && travels(o, move.second);
        });
        if (drawn == outlines_.end())
            next.push_back({move.first, move.second, move.second, 0.0f, 1.0f});
        else
            next.push_back({move.first, startNow(*drawn), move.second, alphaNow(*drawn), 1.0f});
    }
    for (const auto& o : outlines_) {
        const auto stays = std::find_if(moves.begin(), moves.end(), [&](const auto& m) { return m.first == o.id; });
        if (stays != moves.end() && travels(o, stays->second))
            continue;
        if (const float alpha = alphaNow(o); alpha > 0.0f)
            next.push_back({o.id, startNow(o), startNow(o), alpha, 0.0f});
    }
    moves_ = moves;
    outlines_ = std::move(next);
    if (!(force_ || owner_.isShowing()) || animationsOff()) {
        driver_.stop(vblank_);
        place(1.0f);
        return;
    }
    place(0.0f);
    driver_.start(
        vblank_, motionMs(kMs, FadeVisibility::kReducedMs), easeOutCubic, [this](float t) { place(t); },
        [this] { place(1.0f); });
}

void GrooveGhosts::place(float eased) {
    eased_ = eased;
    if (eased >= 1.0f)
        std::erase_if(outlines_, [](const Outline& o) { return o.alphaTo <= 0.0f; });
    owner_.repaint();
}

void GrooveGhosts::clear() {
    driver_.stop(vblank_);
    moves_.clear();
    outlines_.clear();
    owner_.repaint();
}

void GrooveGhosts::forEach(const std::function<void(synth::NoteId, double, float)>& visit) const {
    for (const auto& o : outlines_)
        visit(o.id, startNow(o), alphaNow(o));
}

} // namespace synth::ui
