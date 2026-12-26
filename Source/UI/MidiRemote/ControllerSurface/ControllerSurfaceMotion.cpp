// ControllerSurfaceMotion.cpp (docs/layout/animation.md#fading-things-in-and-out): a control added to the shown
// controller grows in on the surface, and a removed one shrinks away, the way controls do on a card
// (control_motion, Source/UI/Layout/ControlMotion.h). A rebuild of ANOTHER controller, and anything off screen or
// under Animations Off, lands at once. The cells are already final when the motion starts; it only scales and
// fades the arriving ones and paints a picture of each leaving one. A cell that stays but lands on another grid place
// (an undo or redo of a move) glides there from where it is drawn (KeyedRectTween, docs/layout/undo-glide.md): its
// bounds are final at once and a translation on the cell carries the rest; under Reduce Motion it lands and fades in.
// A live drag never glides (its drop rebuilds the cells where they already are), and a drag that starts on a gliding
// cell ends the glide so the cell is under the pointer.

#include "ControllerSurfaceComponent.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"

#include <algorithm>

namespace synth::ui {

namespace cm = control_motion;

std::vector<ControllerSurfaceComponent::Departure>
ControllerSurfaceComponent::pictureDepartures(const std::vector<CellModel>& keep) const {
    std::vector<Departure> departures;
    for (auto* cell : cells_) {
        const auto id = cell->getControlId();
        const bool stays = std::any_of(keep.begin(), keep.end(), [&](const auto& m) { return m.control.id == id; });
        if (stays)
            continue;
        auto image = cell->createComponentSnapshot(cell->getLocalBounds(), true, 2.0f);
        if (!image.isNull())
            departures.push_back({std::move(image), cell->getBounds(), cm::axisFor(cell->getBounds())});
    }
    return departures;
}

void ControllerSurfaceComponent::startCellMotion(std::vector<Departure> departures,
                                                 const std::vector<juce::String>& previousIds, bool animate) {
    if (!animate) {
        landMotion();
        return;
    }
    motionReduced_ = prefersReducedMotion();
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (auto& departure : departures) {
        auto* ghost = ghosts_.add(
            new cm::ShrinkGhost(std::move(departure.image), departure.bounds, departure.axis, motionReduced_));
        ghostStartMs_.push_back(now);
        content_.addAndMakeVisible(ghost);
        motionStartMs_ = now;
    }
    // Entrances already running keep their start: a rebuild (the next detected control) must not cut them.
    std::map<juce::String, Arrival> arrivals;
    for (auto* cell : cells_) {
        const auto id = cell->getControlId();
        if (const auto running = arrivals_.find(id); running != arrivals_.end()) {
            arrivals.insert(*running);
        } else if (std::find(previousIds.begin(), previousIds.end(), id) == previousIds.end()) {
            arrivals[id] = {now, 0.0f};
            motionStartMs_ = now;
        }
    }
    arrivals_ = std::move(arrivals);
    if (ghosts_.isEmpty() && arrivals_.empty())
        return;

    applyMotionFrame(now);
    const int duration = motionReduced_ ? cm::kReducedMs : cm::kGrowMs;
    const int remaining = juce::jmax(1, duration - juce::roundToInt(now - motionStartMs_));
    motionPump_.run(
        remaining, [this] { applyMotionFrame(juce::Time::getMillisecondCounterHiRes()); }, [this] { landMotion(); });
}

// One frame at `nowMs`: each arrival grows over kGrowMs from its own start, each ghost shrinks over its own.
void ControllerSurfaceComponent::applyMotionFrame(double nowMs) {
    const double duration = motionReduced_ ? cm::kReducedMs : cm::kGrowMs;
    for (auto& [id, arrival] : arrivals_)
        arrival.progress = (float)juce::jlimit(0.0, 1.0, (nowMs - arrival.startMs) / duration);
    for (auto* cell : cells_)
        if (arrivals_.count(cell->getControlId()) != 0)
            poseCell(*cell);
    for (int i = ghosts_.size(); --i >= 0;) {
        auto* ghost = ghosts_[i];
        ghost->setProgress((float)(nowMs - ghostStartMs_[(size_t)i]) / (float)ghost->durationMs());
        if (ghost->progress() >= 1.0f) {
            ghosts_.remove(i);
            ghostStartMs_.erase(ghostStartMs_.begin() + i);
        }
    }
}

void ControllerSurfaceComponent::poseCell(ControllerSurfaceCell& cell) {
    const auto id = cell.getControlId();
    const auto offset = moveTween_->offsetFor(id.hashCode64());
    float alpha = moveTween_->alphaFor(id.hashCode64());
    juce::AffineTransform transform;
    if (const auto arrival = arrivals_.find(id); arrival != arrivals_.end()) {
        const float t = arrival->second.progress;
        alpha *= juce::jlimit(0.0f, 1.0f, easeOutCubic(t));
        if (!motionReduced_)
            transform = cm::scaleAbout(cell.getBounds(), cm::growScale(t), cm::Axis::both);
    }
    cell.setAlpha(alpha);
    cell.setTransform(transform.translated(offset.getX(), offset.getY()));
}

void ControllerSurfaceComponent::landMotion() {
    ghosts_.clear();
    ghostStartMs_.clear();
    const auto landed = std::move(arrivals_);
    arrivals_.clear();
    for (auto* cell : cells_)
        if (landed.count(cell->getControlId()) != 0)
            poseCell(*cell);
}

bool ControllerSurfaceComponent::isMoveGlidingForTest() const noexcept { return moveTween_->isAnimating(); }
void ControllerSurfaceComponent::stepMoveGlideForTest(double ms) { moveTween_->stepForTest(ms); }
void ControllerSurfaceComponent::forceMoveGlideAnimateForTest(bool force) noexcept {
    moveTween_->forceAnimateForTest(force);
}

namespace {
std::int64_t glideKey(const juce::String& id) { return id.hashCode64(); }
} // namespace

ControllerSurfaceComponent::DrawnRects ControllerSurfaceComponent::drawnCellRects() const {
    DrawnRects drawn;
    for (auto* cell : cells_)
        drawn[cell->getControlId()] = moveTween_->drawnAt(glideKey(cell->getControlId()), cell->getBounds().toFloat());
    return drawn;
}

// The rebuilt cells sit at their final bounds; each one that was drawn elsewhere restarts its tween from that drawn
// place, so a second step mid-glide continues from where the cell is. Cells that left, and cells already in place,
// are forgotten by the tween.
void ControllerSurfaceComponent::startMoveGlide(const DrawnRects& before, bool animate) {
    if (!animate) {
        moveTween_->clear();
        applyMoveGlide();
        return;
    }
    for (const auto& [id, rect] : before)
        if (findCellForTest(id) == nullptr)
            moveTween_->erase(glideKey(id));
    for (auto* cell : cells_) {
        const auto key = glideKey(cell->getControlId());
        const auto it = before.find(cell->getControlId());
        const auto now = cell->getBounds().toFloat();
        if (it == before.end() || it->second == now)
            moveTween_->erase(key);
        else
            moveTween_->retarget(key, it->second, now, true);
    }
    applyMoveGlide();
}

// Puts the tween's offsets and fades on the cells it has touched (the cells themselves rest at their final bounds).
void ControllerSurfaceComponent::applyMoveGlide() {
    for (auto* cell : cells_) {
        const auto key = glideKey(cell->getControlId());
        const auto offset = moveTween_->offsetFor(key);
        const float alpha = moveTween_->alphaFor(key);
        const bool moving = offset.getX() != 0.0f || offset.getY() != 0.0f || alpha < 1.0f;
        if (moving)
            movingKeys_.insert(key);
        else if (movingKeys_.erase(key) == 0)
            continue; // never touched by the glide: arrivals keep their own transform and opacity
        poseCell(*cell);
    }
}

juce::Rectangle<float> ControllerSurfaceComponent::drawnCellBoundsForTest(const juce::String& controlId) const {
    const auto* cell = findCellForTest(controlId);
    return cell == nullptr ? juce::Rectangle<float>()
                           : moveTween_->drawnAt(glideKey(controlId), cell->getBounds().toFloat());
}

float ControllerSurfaceComponent::drawnCellAlphaForTest(const juce::String& controlId) const {
    return moveTween_->alphaFor(glideKey(controlId));
}

void ControllerSurfaceComponent::stepMotionForTest(float t) {
    if (t >= 1.0f) {
        motionPump_.stop();
        landMotion();
        return;
    }
    applyMotionFrame(motionStartMs_ + t * (double)(motionReduced_ ? cm::kReducedMs : cm::kGrowMs));
}

} // namespace synth::ui
