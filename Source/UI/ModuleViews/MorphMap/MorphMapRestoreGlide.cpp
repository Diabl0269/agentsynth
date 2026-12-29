// MorphMapRestoreGlide.cpp -- an undo or redo that moves dots or the cursor: they are drawn gliding from where they
// were, the stored positions final at once (KeyedTween). A dot colour picked in one step eases the same way.
#include "MorphMap.h"
#include "MorphMapPalette.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

juce::Point<float> MorphMap::getDrawnDot(int index) const {
    if (index < 0 || index >= (int)dots_.size())
        return {};
    return moveTween_.drawnAt(index, {dots_[(size_t)index].x, dots_[(size_t)index].y});
}

juce::Colour MorphMap::resolvedDotColour(const Dot& dot, int index) const {
    return morphShapeColour(synth::theme::themeOf(*this).colors, morphColourSlot(dot.colourSlot, index), dot.colour);
}

juce::Colour MorphMap::getDrawnDotColour(int index) const {
    if (index < 0 || index >= (int)dots_.size())
        return {};
    const auto resolved = resolvedDotColour(dots_[(size_t)index], index);
    return colourTween_->drawnAt(index, TweenColour::from(resolved)).toColour();
}

bool MorphMap::isMoveGliding() const noexcept { return moveTween_.isAnimating() || colourTween_->isAnimating(); }

void MorphMap::stepMoveGlideForTest(double ms) {
    moveTween_.stepForTest(ms);
    colourTween_->stepForTest(ms);
}

std::vector<juce::Colour> MorphMap::drawnDotColours() const {
    std::vector<juce::Colour> colours;
    for (int i = 0; i < (int)dots_.size(); ++i)
        colours.push_back(getDrawnDotColour(i));
    return colours;
}

/** After a list that carries a picked colour replaced one of the same length: every dot whose colour differs from the
    one it was drawn in eases from there. */
void MorphMap::easePickedColours(const std::vector<juce::Colour>& drawnBefore) {
    colourTween_->forceAnimateForTest(animatesOffScreenForTest());
    for (int i = 0; i < (int)drawnBefore.size(); ++i) {
        const auto now = resolvedDotColour(dots_[(size_t)i], i);
        if (drawnBefore[(size_t)i] != now)
            colourTween_->retarget(i, TweenColour::from(drawnBefore[(size_t)i]), TweenColour::from(now));
    }
}

/** The colour picker's own write to a dot, ahead of the owner's: a pick eases from the colour drawn now, a drag lands
    at once and stops a running ease. */
void MorphMap::writeDotColour(int index, std::optional<juce::uint32> colour) {
    if (index < 0 || index >= (int)dots_.size())
        return;
    const auto drawnBefore = getDrawnDotColour(index);
    dots_[(size_t)index].colour = colour;
    const auto now = resolvedDotColour(dots_[(size_t)index], index);
    colourTween_->forceAnimateForTest(animatesOffScreenForTest());
    if (ColourPick::isPicking() && drawnBefore != now)
        colourTween_->retarget(index, TweenColour::from(drawnBefore), TweenColour::from(now));
    else if (drawnBefore != now)
        colourTween_->erase(index);
    repaint();
}

juce::Point<float> MorphMap::getDrawnCursor() const { return moveTween_.drawnAt(kCursorKey, cursor_); }

/** An undo, redo or Four corners glides the dots both lists share (same count, or one list the start of the other).
    Any other change (a first fill, a different list) drops the running glides and lands at once; a push that changes
    nothing leaves them running. */
void MorphMap::startMoveGlide(const std::vector<Dot>& before, bool glideMoved) {
    const auto same = [](const Dot& a, const Dot& b) {
        return a.name == b.name && a.x == b.x && a.y == b.y && a.z == b.z && a.extra == b.extra &&
               a.colour == b.colour && a.colourSlot == b.colourSlot;
    };
    if (before.size() == dots_.size() && std::equal(before.begin(), before.end(), dots_.begin(), same))
        return;
    const int shared = (int)std::min(before.size(), dots_.size());
    bool glide = glideMoved && !before.empty();
    if (before.size() != dots_.size())
        for (int i = 0; glide && i < shared; ++i)
            glide = before[(size_t)i].name == dots_[(size_t)i].name;
    for (int i = glide ? shared : 0; i < (int)std::max(before.size(), dots_.size()); ++i) {
        moveTween_.erase(i);
        colourTween_->erase(i);
        for (int axis = 0; axis < kHiddenAxes; ++axis)
            depthTween_.erase(hiddenKey(i, axis));
    }
    if (!glide)
        return;
    moveTween_.forceAnimateForTest(animatesOffScreenForTest());
    colourTween_->forceAnimateForTest(animatesOffScreenForTest());
    depthTween_.forceAnimateForTest(animatesOffScreenForTest());
    const auto placeOf = [](const Dot& d, int axis) { return axis == 0 ? d.z : d.extra[(size_t)(axis - 1)]; };
    for (int i = 0; i < shared; ++i)
        for (int axis = 0; axis < kHiddenAxes; ++axis) {
            const float was = placeOf(before[(size_t)i], axis), now = placeOf(dots_[(size_t)i], axis);
            if (was != now)
                depthTween_.retarget(hiddenKey(i, axis), depthTween_.drawnAt(hiddenKey(i, axis), {was, 0.0f}),
                                     {now, 0.0f}, true);
        }
    for (int i = 0; i < shared; ++i) {
        const auto was = TweenColour::from(resolvedDotColour(before[(size_t)i], i));
        const auto now = TweenColour::from(resolvedDotColour(dots_[(size_t)i], i));
        if (was != now)
            colourTween_->retarget(i, colourTween_->drawnAt(i, was), now);
    }
    for (int i = 0; i < shared; ++i) {
        const auto& was = before[(size_t)i];
        const auto& now = dots_[(size_t)i];
        if (was.x == now.x && was.y == now.y)
            continue;
        // The old drawn place continues a glide that was already running.
        moveTween_.retarget(i, moveTween_.drawnAt(i, {was.x, was.y}), {now.x, now.y}, true);
    }
}

} // namespace synth::ui
