// LitSpanGlide.h -- fades which stretches of the take lanes' clips are lit when what the track plays changes (a pick, a
// solo, an undo, a comp clip moved): a stretch lights and goes pale in one short fade instead of in one frame.
// Keyed by clip id, in beats from the clip's own start, so a clip that is moved keeps its look. The lane syncs it after
// every refresh from the doc and paints the pieces it hands out. Message thread only.
#pragma once

#include "Timeline/TakeComp.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace synth::ui {

/** The stretches of a take lane's clip the track plays now, in beats from the clip's start; none when it is muted. */
inline std::vector<synth::LitSpan> litStretches(const ClipRowView& row, const synth::Clip& clip,
                                                const synth::TakeTime& time) {
    if (clip.muted || row.lane == nullptr)
        return {};
    auto spans = synth::litSpansOf(*row.track, *row.lane, clip, time);
    for (auto& span : spans)
        span = {span.startBeat - clip.startBeat, span.endBeat - clip.startBeat};
    return spans;
}

class LitSpanGlide {
public:
    /** A stretch of a clip and how lit it is drawn, 0 (pale) to 1. */
    struct Piece {
        double startBeat = 0.0, endBeat = 0.0;
        float level = 1.0f;
        bool operator==(const Piece&) const = default;
    };
    using Lit = std::map<std::int64_t, std::vector<synth::LitSpan>>;

    explicit LitSpanGlide(juce::Component& owner)
        : owner_(owner)
        , vblank_(&owner) {}
    ~LitSpanGlide() { driver_.stop(); }

    /** The lit stretches of every take clip now (litStretches). One that differs from the last sync fades from how it
     * is drawn; a clip that was not there before starts as it is. */
    void sync(Lit now) {
        std::map<std::int64_t, std::vector<Piece>> from;
        bool changed = false;
        for (const auto& [id, spans] : now)
            if (const auto was = lit_.find(id); was != lit_.end() && (was->second != spans || from_.count(id) != 0)) {
                from[id] = piecesOf(id, was->second);
                changed |= was->second != spans;
            }
        if (!changed) { // whatever fades goes on, less the clips that are gone
            std::erase_if(from_, [&](const auto& entry) { return now.count(entry.first) == 0; });
            lit_ = std::move(now);
            return;
        }
        lit_ = std::move(now);
        from_.clear();
        driver_.stop();
        if (forceAnimateForTest_ ? animationsOff() : !FadeVisibility::canAnimateIn(&owner_))
            return;
        from_ = std::move(from);
        t_ = 0.0f;
        driver_.start(
            vblank_, motionMs(FadeVisibility::kFadeInMs, FadeVisibility::kReducedMs), [](float t) { return t; },
            [this](float t) {
                t_ = t;
                owner_.repaint();
            },
            [this] {
                from_.clear();
                owner_.repaint();
            });
    }

    /** What to fill of clip `id` now, left to right; a pale stretch gives no piece. `resting` is what is lit at this
     *  moment, read afresh because a tempo change moves it without a sync. */
    std::vector<Piece> piecesOf(std::int64_t id, const std::vector<synth::LitSpan>& resting) const {
        std::vector<Piece> to;
        for (const auto& span : resting)
            to.push_back({span.startBeat, span.endBeat, 1.0f});
        const auto fading = from_.find(id);
        return fading == from_.end() ? to : blend(fading->second, to, t_);
    }

    bool isFading() const noexcept { return !from_.empty(); }
    void forceAnimateForTest(bool force) noexcept { forceAnimateForTest_ = force; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    static float levelAt(const std::vector<Piece>& pieces, double beat) {
        for (const auto& piece : pieces)
            if (beat >= piece.startBeat && beat < piece.endBeat)
                return piece.level;
        return 0.0f;
    }
    static std::vector<Piece> blend(const std::vector<Piece>& from, const std::vector<Piece>& to, float t) {
        std::vector<double> edges;
        for (const auto* pieces : {&from, &to})
            for (const auto& piece : *pieces)
                edges.insert(edges.end(), {piece.startBeat, piece.endBeat});
        std::sort(edges.begin(), edges.end());
        std::vector<Piece> out;
        for (size_t i = 0; i + 1 < edges.size(); ++i) {
            const double middle = (edges[i] + edges[i + 1]) * 0.5;
            const float level = levelAt(from, middle) * (1.0f - t) + levelAt(to, middle) * t;
            if (edges[i + 1] <= edges[i] || level <= 0.0f)
                continue;
            if (!out.empty() && out.back().endBeat == edges[i] && out.back().level == level)
                out.back().endBeat = edges[i + 1]; // one fill, so no seam shows between equal neighbours
            else
                out.push_back({edges[i], edges[i + 1], level});
        }
        return out;
    }

    juce::Component& owner_;
    Lit lit_;
    std::map<std::int64_t, std::vector<Piece>> from_; // how each fading clip was drawn when the fade began
    float t_ = 1.0f;
    bool forceAnimateForTest_ = false;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
};

} // namespace synth::ui
