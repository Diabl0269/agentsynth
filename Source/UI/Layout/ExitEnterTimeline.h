#pragma once

#include "UI/Layout/UIAnimation.h"
#include <algorithm>
#include <juce_graphics/juce_graphics.h>

// ExitEnterTimeline.h (docs/layout/animation.md "Delete and undo animation"): the one timeline every surface that
// animates a delete or its undo shares. Pure, header-only, no components and no clock, so it is unit-tested headlessly.
//
//   delete   : exit (the item shrinks toward its centre, 180 ms)  ->  gap (the others close up, 200 ms)
//   Cmd+Z    : gap (the others make room, 200 ms)  ->  grow (the item grows back from its centre, 180 ms)
//              ->  outline (a 1 px accent outline around it fades, 400 ms)
//
// The phases run one after another, never together, so no frame shows two items overlapping. A phase a change does
// not have (nothing moved, nothing deleted) has zero length. Reduce Motion swaps the shrink/grow for a plain fade
// (`ghostScale` stays 1, `ghostAlpha` carries the progress); the gap and outline phases are unchanged.
//
// `together` is the exception to "never together": a new row or column and the space it takes (and the undo and redo
// of that), or a copy coming out of its original, are one movement. Every phase then reads the same eased progress
// over one span (docs/layout/animation.md, docs/layout/duplicate-motion.md).
namespace synth::ui {

struct ExitEnterTimeline {
    static constexpr double kExitMs = 180.0;
    static constexpr double kGapMs = 200.0;
    static constexpr double kGrowMs = 180.0;
    static constexpr double kOutlineMs = 400.0;
    static constexpr double kOutOfSourceMs = 240.0;
    static constexpr double kIntoSourceMs = 200.0;
    static constexpr double kTogetherFadeMs = 80.0; // Reduce Motion: the rows are in place, the copy only fades
    static constexpr double kWithSpaceMs = 200.0;   // a new row growing with the space it takes, and back

    bool hasExit = false;
    bool hasGap = false;
    bool hasEnter = false;
    /** The fading outline after the grow marks something an undo brought back; a card that is simply new has none. */
    bool outline = true;
    /** The grow overshoots by the 8% bounce (easeOutBackGrow) and settles, the way a new card lands. */
    bool bounce = false;
    /** One movement over `togetherMs`: eased progress for exit, gap and grow alike (`reverse`: leaving, eased in, else
     *  arriving, eased out). No outline. */
    bool together = false;
    bool reverse = false;
    double togetherMs = kOutOfSourceMs;
    /** The exit and the gap share one span, starting together; the grow follows when both are over. For a step whose
     *  exiting cards are not in the way of the cards that move (none of them lands where one stood), so the moves need
     *  not wait for the shrink: a module taken out of a macro stood still for the 180 ms exit of a macro port card
     *  before it slid. A delete keeps the exit first: the others close up into the space it frees. */
    bool exitWithGap = false;
    /** How long the exit waits: cables that leave with a card pull back first, so none hangs off a card that has
     *  already shrunk (docs/layout/animation.md "Cables after their card"). A gap that follows the exit waits with it;
     *  an `exitWithGap` gap still starts at once. Set from the cable motion's own length, 0 when nothing waits; not
     * used by a `together` timeline. */
    double leadMs = 0.0;

    /** Eased progress of each phase, 0..1. A phase that is absent reads 1 once the time is past its slot. */
    struct Frame {
        float exit = 0.0f;
        float gap = 0.0f;
        float grow = 0.0f;
        float outline = 0.0f;  // linear: the outline's alpha is 1 - outline
        bool grown = false;    // the grow phase is over (a bouncing grow passes 1 before it ends)
        bool together = false; // the frame of a `together` timeline: gap, exit and grow are one progress
    };

    double exitMs() const noexcept { return hasExit ? kExitMs : 0.0; }
    double gapMs() const noexcept { return hasGap ? kGapMs : 0.0; }
    double growMs() const noexcept { return hasEnter ? kGrowMs : 0.0; }
    double outlineMs() const noexcept { return hasEnter && outline ? kOutlineMs : 0.0; }

    double exitEndMs() const noexcept { return leadMs + exitMs(); }
    double beforeGrowMs() const noexcept {
        return exitWithGap ? std::max(exitEndMs(), gapMs()) : exitEndMs() + gapMs();
    }

    double totalMs() const noexcept { return together ? togetherMs : beforeGrowMs() + growMs() + outlineMs(); }
    /** When an entering item has grown, from the start of the animation: what cables arriving with it wait for. */
    double grownAtMs() const noexcept { return together ? togetherMs : beforeGrowMs() + growMs(); }

    /** When a macro border that grows or shrinks with these cards moves: a leaving card's border closes during that
     *  card's exit (held through the lead, ending with it), an arriving card's border opens during its grow. */
    struct BorderSpan {
        double startMs = 0.0;
        double endMs = 0.0;
        bool leaving = false; // eased in like the exit (else out like the grow)
    };
    BorderSpan borderSpan() const noexcept {
        if (hasExit)
            return {leadMs, hasEnter ? grownAtMs() : exitEndMs(), !hasEnter};
        return {beforeGrowMs(), grownAtMs(), false};
    }
    /** The eased 0..1 progress of a border over `span` at `elapsedMs`. */
    static float borderProgress(const BorderSpan& span, double elapsedMs) noexcept {
        const double len = span.endMs - span.startMs;
        const float t = static_cast<float>(std::clamp(len > 0.0 ? (elapsedMs - span.startMs) / len : 1.0, 0.0, 1.0));
        return span.leaving ? easeInCubic(t) : easeOutCubic(t);
    }

    /** Where each phase stands `elapsedMs` after the animation began. */
    Frame at(double elapsedMs) const noexcept {
        Frame f;
        if (together) {
            const float t = static_cast<float>(std::clamp(togetherMs > 0.0 ? elapsedMs / togetherMs : 1.0, 0.0, 1.0));
            f.exit = f.gap = f.grow = reverse ? easeInCubic(t) : easeOutCubic(t);
            f.grown = t >= 1.0f;
            f.together = true;
            f.outline = 1.0f;
            return f;
        }
        f.exit = phase(elapsedMs, leadMs, exitMs(), easeInCubic);
        f.gap = phase(elapsedMs, exitWithGap ? 0.0 : exitEndMs(), gapMs(), easeOutCubic);
        double start = beforeGrowMs();
        f.grow = bounce ? phase(elapsedMs, start, growMs(), easeOutBackGrow)
                        : phase(elapsedMs, start, growMs(), easeOutCubic);
        start += growMs();
        f.grown = elapsedMs >= start;
        f.outline = phase(elapsedMs, start, outlineMs(), [](float t) { return t; });
        return f;
    }

    /** The scale a shrinking (or growing) item is drawn at: 1 -> 0 on exit, 0 -> 1 on grow; always 1 for a fade. */
    static float ghostScale(float progress, bool exiting, bool reducedMotion) noexcept {
        if (reducedMotion)
            return 1.0f;
        return exiting ? 1.0f - progress : progress;
    }

    /** The opacity a shrinking (or growing) item is drawn at: 1 unless it is a plain fade. */
    static float ghostAlpha(float progress, bool exiting, bool reducedMotion) noexcept {
        if (!reducedMotion)
            return 1.0f;
        return exiting ? 1.0f - progress : progress;
    }

    /** `r` scaled about its centre. */
    static juce::Rectangle<float> scaledAboutCentre(juce::Rectangle<int> r, float scale) noexcept {
        const auto c = r.toFloat().getCentre();
        const float w = static_cast<float>(r.getWidth()) * scale;
        const float h = static_cast<float>(r.getHeight()) * scale;
        return {c.x - w * 0.5f, c.y - h * 0.5f, w, h};
    }

private:
    template <typename Ease>
    static float phase(double elapsedMs, double start, double length, Ease ease) noexcept {
        if (length <= 0.0)
            return elapsedMs >= start ? 1.0f : 0.0f;
        const float t = static_cast<float>(std::clamp((elapsedMs - start) / length, 0.0, 1.0));
        return ease(t);
    }
};

} // namespace synth::ui
