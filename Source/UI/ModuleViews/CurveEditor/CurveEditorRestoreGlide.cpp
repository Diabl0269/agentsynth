// CurveEditorComponent -- an undo or redo that moves the nodes of a same-shaped curve: they are drawn gliding from
// where they were (KeyedPointTween). One that changes the number of points (a drawn stretch undone or redone) has no
// node to glide, so the whole line morphs: both lines are sampled at every x either one has and the drawn level eases
// from the old line's to the new one's. The class is declared in CurveEditorComponent.h.

#include "CurveEditorComponent.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

std::vector<juce::Point<float>> CurveEditorComponent::nodePositions() const {
    std::vector<juce::Point<float>> positions;
    const auto geometry = currentGeometry();
    for (int i = 0; i < model_.getNumNodes(); ++i)
        positions.push_back(geometry.nodePosition(i));
    return positions;
}

// A node still gliding from an earlier step continues from where it is drawn, so back-to-back undos stay smooth.
void CurveEditorComponent::glideNodesFrom(const std::vector<juce::Point<float>>& before) {
    const auto after = nodePositions();
    if (before.size() != after.size())
        return;
    for (size_t i = 0; i < after.size(); ++i)
        pointTween_.retarget((KeyedPointTween::Key)i, pointTween_.drawnAt((KeyedPointTween::Key)i, before[i]), after[i],
                             true);
    glideDotSizes();
}

float CurveEditorComponent::drawnBend(int seg) const { return model_.getBend(seg) + bendTween_.offsetFor(seg).x; }

std::vector<float> CurveEditorComponent::drawnBends() const {
    std::vector<float> bends;
    for (int seg = 0; seg < model_.getNumSegments(); ++seg)
        bends.push_back(drawnBend(seg));
    return bends;
}

CurveModel CurveEditorComponent::drawnModel() const {
    CurveModel shown = model_;
    if (bendTween_.isAnimating())
        for (int seg = 0; seg < shown.getNumSegments(); ++seg)
            shown.setBend(seg, juce::jlimit(-1.0f, 1.0f, drawnBend(seg)));
    return shown;
}

// A segment's bend glides like the nodes beside it: from the bend drawn now (a bend still gliding from an earlier step
// continues from where it is) to the restored one, so the line between two gliding dots bows into place with them.
void CurveEditorComponent::glideBendsFrom(const std::vector<float>& before) {
    if ((int)before.size() != model_.getNumSegments())
        return;
    for (int seg = 0; seg < model_.getNumSegments(); ++seg) {
        const float now = model_.getBend(seg);
        if (std::abs(before[(size_t)seg] - now) < 1e-6f) {
            bendTween_.erase(seg);
            continue;
        }
        bendTween_.retarget(seg, {before[(size_t)seg], 0.0f}, {now, 0.0f}, true);
    }
}

// The weight runs 1 -> 0 through the shared tween, so the morph takes the app's glide time, eases like every other
// restore and is skipped under Animations Off; Reduce Motion lands the new line and fades it in (alphaFor).
void CurveEditorComponent::morphFrom(std::vector<juce::Point<float>> before) {
    if (before.empty()) {
        morphTween_.clear();
        morphFrom_.clear();
        editMorph_ = {};
        return;
    }
    morphFrom_ = std::move(before);
    morphTween_.retarget(0, {0.0f, 1.0f}, {0.0f, 0.0f}, true);
}

CurveEditorComponent::EditBefore CurveEditorComponent::drawnBeforeEdit() const {
    const auto geometry = currentGeometry();
    return {drawnCurvePoints(geometry), drawnBendHandles(geometry)};
}

// The one path for a changed number of points: an undo or redo (setModel), a delete and an add. Dots that glided a key
// move or a restore belong to the old shape, so they stop; the line eases from what was drawn into the new shape, and
// the bend handles travel from where they were drawn.
void CurveEditorComponent::glideLineFrom(EditBefore before, EditMorph edit) {
    pointTween_.clear();
    bendTween_.clear();
    morphFrom(std::move(before.line));
    editMorph_ = edit;
    glideHandlesFrom(std::move(before.handles), true);
    glideDotSizes();
}

// The weight runs 1 -> 0 on the shared glide (Animations Off lands it; Reduce Motion lands it and fades what moved in
// through alphaFor). It is a tween of its own because morphFrom clears the line's.
void CurveEditorComponent::glideHandlesFrom(std::vector<DrawnHandle> before, bool topology) {
    before.erase(std::remove_if(before.begin(), before.end(), [](const DrawnHandle& h) { return h.alpha <= 0.01f; }),
                 before.end());
    handlesBefore_ = std::move(before);
    handleTopology_ = topology;
    handleTween_.retarget(0, {0.0f, 1.0f}, {0.0f, 0.0f}, true);
}

// A same-count edit (a key nudge, a hold's step, a scale) moves the handles with their segments through the point
// glide; only a segment that stops or starts sloping needs the handles' own glide. Restarting it on every step of a key
// hold would hold a fading-in handle near hidden, so it starts only when the set of handled segments changes.
void CurveEditorComponent::glideHandlesIfTheyChange(std::vector<DrawnHandle> before) {
    const auto geometry = currentGeometry();
    std::vector<int> now;
    for (int seg = 0; seg < model_.getNumSegments(); ++seg)
        if (bendHandleRoom(geometry, seg) > 0.01f)
            now.push_back(seg);
    std::vector<int> drawn;
    for (const auto& h : before)
        if (h.segment >= 0 && h.alpha > 0.01f)
            drawn.push_back(h.segment);
    if (drawn != now)
        glideHandlesFrom(std::move(before), false);
}

void CurveEditorComponent::hoverOver(const CurveHitResult& hit) {
    const auto geometry = currentGeometry();
    const auto fades = [&](CurveHitKind kind, int index) {
        return kind == CurveHitKind::BendHandle && index < model_.getNumSegments() &&
               bendHandleRoom(geometry, index) < 1.0f;
    };
    const bool glides = fades(hoveredKind_, hoveredIndex_) || fades(hit.kind, hit.index);
    auto before = glides ? drawnBendHandles(geometry) : std::vector<DrawnHandle>();
    hoveredKind_ = hit.kind;
    hoveredIndex_ = hit.index;
    if (glides) // handles still travelling to another shape go on from where they are
        glideHandlesFrom(std::move(before), handleTween_.isAnimating() && handleTopology_);
}

float CurveEditorComponent::handleWeight() const { return juce::jlimit(0.0f, 1.0f, handleTween_.offsetFor(0).y); }

// `bigger` has one dot more than `smaller`: the index of the extra dot when dropping it leaves `smaller` (same dots,
// same bend on every segment the extra dot does not touch), else -1. The first match wins for identical stacked dots.
static int extraDotIndex(const CurveModel& bigger, const CurveModel& smaller) {
    const auto sameDot = [](const CurveNode& a, const CurveNode& b) {
        return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-6f;
    };
    const int n = smaller.getNumNodes();
    for (int extra = 0; extra <= n; ++extra) {
        bool match = true;
        for (int i = 0; i < n && match; ++i)
            match = sameDot(smaller.getNode(i), bigger.getNode(i < extra ? i : i + 1));
        // The segments the extra dot touches (extra - 1 and extra in `bigger`) may differ; every other bend must not.
        for (int seg = 0; seg < smaller.getNumSegments() && match; ++seg) {
            if (seg == extra - 1)
                continue; // the segment that is split or merged
            const int inBigger = seg < extra - 1 ? seg : seg + 1;
            match = std::abs(smaller.getBend(seg) - bigger.getBend(inBigger)) < 1e-6f;
        }
        if (match)
            return extra;
    }
    return -1;
}

// Dots are matched by place, in order (both lists run left to right): a dot of one list the other has no match for.
static std::vector<int> unmatchedDots(const CurveModel& a, const CurveModel& b) {
    std::vector<int> unmatched;
    int j = 0;
    for (int i = 0; i < a.getNumNodes(); ++i) {
        int k = j;
        while (k < b.getNumNodes() &&
               (std::abs(b.getNode(k).x - a.getNode(i).x) > 1e-9 || std::abs(b.getNode(k).y - a.getNode(i).y) > 1e-6f))
            ++k;
        if (k < b.getNumNodes())
            j = k + 1;
        else
            unmatched.push_back(i);
    }
    return unmatched;
}

void CurveEditorComponent::selectRestoredNodes(const CurveModel& before) {
    std::vector<int> returned;
    for (const int i : unmatchedDots(model_, before))
        if (model_.getNode(i).isMovable())
            returned.push_back(i);
    if (!returned.empty()) {
        setSelection(returned, returned.front(), returned.front());
        return;
    }
    const auto gone = unmatchedDots(before, model_);
    if (gone.empty())
        return;
    const int count = model_.getNumNodes();
    int pick = -1;
    for (int i = std::min(gone.front(), count); i < count && pick < 0; ++i)
        if (model_.getNode(i).isMovable())
            pick = i;
    for (int i = std::min(gone.front(), count) - 1; i >= 0 && pick < 0; --i)
        if (model_.getNode(i).isMovable())
            pick = i;
    setSelectedIndex(pick);
}

std::optional<CurveEditorComponent::EditMorph> CurveEditorComponent::singleDotEdit(const CurveModel& before,
                                                                                   const CurveModel& after) {
    if (before.getMode() != after.getMode() || before.getMode() != CurveMode::Free)
        return std::nullopt;
    const int delta = after.getNumNodes() - before.getNumNodes();
    if (delta == 1) { // an add: the new dot grows in, the two segments it splits fade their handles in
        const int index = extraDotIndex(after, before);
        if (index >= 0)
            return EditMorph{true, index};
    } else if (delta == -1) { // a delete: the merged segment's handle fades in
        const int index = extraDotIndex(before, after);
        if (index >= 0)
            return EditMorph{true, -1};
    }
    return std::nullopt;
}

// An undo or redo that changes the point count by anything but one dot hides every dot and bend handle while the line
// morphs (the old dots are not the new ones). An add or delete, and an undo or redo of one, keeps them: the dots that
// exist on both sides stay put and drawn while the line eases, so only the dot that was added, or the bend handle of a
// segment that merged or split, fades in. Reduce Motion's fade-in of the landed line (morphTween_.alphaFor) applies to
// what is new, never to what was already there.
float CurveEditorComponent::dotMorphFade(int node) const {
    if (editMorph_.dotsStay && node != editMorph_.newNode)
        return 1.0f;
    return (1.0f - morphWeight()) * morphTween_.alphaFor(0);
}

float CurveEditorComponent::dotMorphScale(int node) const {
    if (editMorph_.switched)
        return 1.0f - morphWeight();
    if (!editMorph_.dotsStay || node != editMorph_.newNode)
        return 1.0f;
    return juce::jlimit(0.0f, 1.0f, 1.0f - morphWeight());
}

// A bend handle never pops. Where the handles rest now comes first (each on the drawn line, gliding with its segment);
// while the handles' glide runs, the ones drawn before it began decide how each appears or goes:
// - the point count or mode changed: each handle travels from the nearest old one by x (so a split segment's handle
//   becomes two, and an unchanged one stays put), an old handle nothing claimed fades out where it was, and with no
//   old handle at all the new ones fade in;
// - the same count (an undo or redo, a key nudge, a scale): a handle on both sides moves with the point glide (one
// still
//   fading in goes on from its alpha); one that appears (its segment stopped being flat) fades in at its place, and one
//   that vanishes fades out at the drawn segment's middle.
std::vector<CurveEditorComponent::DrawnHandle>
CurveEditorComponent::drawnBendHandles(const CurveEditorGeometry& geometry) const {
    std::vector<DrawnHandle> handles;
    if (readOnly_) { // none of its own; those of the curve it replaced fade out where they were
        const float leaving = handleTween_.isFading() ? 1.0f - handleTween_.alphaFor(0) : handleWeight();
        if (handleTween_.isAnimating())
            for (const auto& h : handlesBefore_)
                handles.push_back({h.at, h.alpha * leaving, -1});
        return handles;
    }
    const CurveModel shown = drawnModel();
    for (int seg = 0; seg < model_.getNumSegments(); ++seg) {
        auto handle = geometry.bendHandlePosition(seg);
        if (!handle.has_value())
            continue;
        handle->y = geometry.yForLevel(shown.valueAt(seg, 0.5f));
        *handle += segmentTweenOffset(seg, 0.5f, shown);
        // Crowded handles fade with the room they have; the pointed-at one stays.
        const bool pointedAt = hoveredKind_ == CurveHitKind::BendHandle && hoveredIndex_ == seg;
        const float room = pointedAt ? 1.0f : bendHandleRoom(geometry, seg);
        handles.push_back({*handle, bendTween_.alphaFor(seg) * room, seg});
    }
    if (!handleTween_.isAnimating())
        return handles;
    const float w = handleWeight();
    const float fadeIn = handleTween_.alphaFor(0);
    if (handleTopology_) {
        if (handlesBefore_.empty()) {
            for (auto& h : handles)
                h.alpha *= (1.0f - w) * fadeIn;
            return handles;
        }
        std::vector<bool> claimed(handlesBefore_.size(), false);
        for (auto& h : handles) {
            size_t nearest = 0;
            for (size_t i = 1; i < handlesBefore_.size(); ++i)
                if (std::abs(handlesBefore_[i].at.x - h.at.x) < std::abs(handlesBefore_[nearest].at.x - h.at.x))
                    nearest = i;
            claimed[nearest] = true;
            const auto& from = handlesBefore_[nearest];
            const bool moved = from.at.getDistanceFrom(h.at) > 0.5f;
            h.at = from.at + (h.at - from.at) * (1.0f - w);
            h.alpha = (h.alpha + (from.alpha - h.alpha) * w) * (moved ? fadeIn : 1.0f); // to rest, crowded or not
        }
        for (size_t i = 0; i < handlesBefore_.size(); ++i)
            if (!claimed[i])
                handles.push_back({handlesBefore_[i].at, handlesBefore_[i].alpha * w, -1});
        return handles;
    }
    const auto hasHandle = [&handles](int seg) {
        return std::any_of(handles.begin(), handles.end(), [seg](const DrawnHandle& h) { return h.segment == seg; });
    };
    for (auto& h : handles) {
        const auto from = std::find_if(handlesBefore_.begin(), handlesBefore_.end(),
                                       [&h](const DrawnHandle& b) { return b.segment == h.segment; });
        if (from == handlesBefore_.end())
            h.alpha *= (1.0f - w) * fadeIn;
        else // one still fading in when this glide began goes on from the alpha it had
            h.alpha += (from->alpha - h.alpha) * w;
    }
    for (const auto& b : handlesBefore_) {
        if (b.segment >= 0 && b.segment < model_.getNumSegments() && !hasHandle(b.segment)) {
            const int seg = b.segment;
            const juce::Point<float> middle{(geometry.nodePosition(seg).x + geometry.nodePosition(seg + 1).x) * 0.5f,
                                            geometry.yForLevel(shown.valueAt(seg, 0.5f))};
            handles.push_back({middle + segmentTweenOffset(seg, 0.5f, shown), b.alpha * w, -1});
        } else if (b.segment < 0) {
            handles.push_back({b.at, b.alpha * w, -1}); // still leaving from an earlier shape
        }
    }
    return handles;
}

std::vector<CurveEditorComponent::DrawnDot> CurveEditorComponent::getDrawnDotsForTest() const {
    std::vector<DrawnDot> dots;
    if (readOnly_)
        return dots;
    const auto geometry = currentGeometry();
    const auto ride = dotRideOffsets(geometry);
    for (int i = 0; i < model_.getNumNodes(); ++i)
        dots.push_back({geometry.nodePosition(i) + pointTween_.offsetFor(i) +
                            (ride.empty() ? juce::Point<float>() : ride[(size_t)i]),
                        pointTween_.alphaFor(i) * dotMorphFade(i)});
    return dots;
}

float CurveEditorComponent::morphWeight() const {
    return morphFrom_.empty() ? 0.0f : juce::jlimit(0.0f, 1.0f, morphTween_.offsetFor(0).y);
}

// The blend keeps every sample of either line in x order, or blends by length where dots stack at one x
// (line_morph::blend).
std::vector<juce::Point<float>> CurveEditorComponent::drawnCurvePoints(const CurveEditorGeometry& geometry) const {
    return line_morph::blend(morphFrom_, modelCurvePoints(geometry), morphWeight());
}

} // namespace synth::ui
