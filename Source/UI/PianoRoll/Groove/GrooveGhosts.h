#pragma once

// GrooveGhosts: the dashed outlines the Groove panel shows in the roll, one per note that would move. Where a note
// would land is known at once; what is drawn follows: an outline fades in and out, and between two amounts it travels
// to its new place (Reduce Motion: it fades out here and in there). The owner paints them and must outlive this.
// Message thread only.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

namespace synth::ui {

/** Each moving note and its new start in beats of the clip. */
using NoteMoves = std::vector<std::pair<synth::NoteId, double>>;

class GrooveGhosts {
public:
    static constexpr double kMs = 140.0;

    explicit GrooveGhosts(juce::Component& owner);
    ~GrooveGhosts();

    /** The notes to outline now; empty fades every outline away. */
    void show(const NoteMoves& moves);
    /** Gone at once: another clip, or none. */
    void clear();
    /** What show() was last given. */
    const NoteMoves& moves() const noexcept { return moves_; }
    /** Every outline drawn now, those fading away included. */
    void forEach(const std::function<void(synth::NoteId id, double startBeat, float opacity)>& visit) const;

    void forceAnimateForTest(bool force) noexcept { force_ = force; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    struct Outline {
        synth::NoteId id;
        double from = 0.0, to = 0.0;
        float alphaFrom = 0.0f, alphaTo = 1.0f;
    };
    double startNow(const Outline& o) const { return o.from + (o.to - o.from) * (double)eased_; }
    float alphaNow(const Outline& o) const { return o.alphaFrom + (o.alphaTo - o.alphaFrom) * eased_; }
    void place(float eased);

    juce::Component& owner_;
    NoteMoves moves_;
    std::vector<Outline> outlines_;
    float eased_ = 1.0f;
    bool force_ = false;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
};

} // namespace synth::ui
