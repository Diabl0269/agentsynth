// ClipLaneEnterExit.cpp
//
// A section edit runs as several doc steps, each with its own notification (delete the old bars, open the new ones,
// stamp the music); only the last step bumps getSectionEditRevision(), so the steps before it are skipped and the
// lane diffs the finished edit against the state before it. Exits follow docs/layout/animation.md: they ask whether
// the lane can animate once when they start, run on one AnimationDriver and stop by themselves.

#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include <cmath>

namespace synth::ui {

ClipLaneEnterExit::ClipLaneEnterExit(juce::Component& owner)
    : owner_(owner)
    , vblank_(&owner) {}

ClipLaneEnterExit::~ClipLaneEnterExit() { driver_.stop(); }

bool ClipLaneChange::covers(double beat) const {
    if (spans.empty())
        return true;
    for (const auto& [start, end] : spans)
        if (beat >= start && beat < end)
            return true;
    return false;
}

// A restore and a section edit move every clip that changed; a repeat stamp only the clips in the placements it
// rewrote, so the clip the user is editing (in the placement that was the source) never glides back to where it was.
ClipLaneEnterExit::Change ClipLaneEnterExit::classify(const synth::TimelineDoc& doc, bool restored) {
    Change change;
    leavingScale_.clear(); // noted afresh by this refresh, before its exits start
    const auto edit = doc.getSectionEditRevision();
    if (primed_ && doc.isSectionEditUnfinished() && edit == seenEdit_) {
        change.intermediate = true;
        return change;
    }
    const auto stamp = doc.getSectionStampRevision();
    const auto replace = doc.getReplaceCount();
    change.replaced = primed_ && replace != seenReplace_;
    change.restored = restored;
    const bool edited = primed_ && edit != seenEdit_;
    const bool stamped = primed_ && stamp != seenStamp_;
    if (change.replaced && !restored)
        origins_.clear(); // a load
    else if (primed_)
        change.sections = origins_.diff(placements_, placementSpansOf(doc), restored);
    seenEdit_ = edit;
    seenStamp_ = stamp;
    seenReplace_ = replace;
    primed_ = true;
    if (restored || edited || rowsMovingByKey_) {
        change.animates = true;
    } else if (stamped) {
        for (const auto id : doc.getLastStampedPlacements())
            if (const auto* placement = doc.getPlacement(id))
                if (const auto* section = doc.getSection(placement->section))
                    change.spans.emplace_back(placement->startBeat, placement->startBeat + section->lengthBeats);
        change.animates = !change.spans.empty();
    }
    return change;
}

void ClipLaneEnterExit::remember(const synth::TimelineDoc& doc) {
    clips_.clear();
    tracks_.clear();
    trackOrder_.clear();
    placements_ = placementSpansOf(doc);
    for (const auto& row : everyClipRowOf(doc)) {
        if (!row.ref.isLane()) {
            tracks_.insert(row.track->id.value);
            trackOrder_.push_back(row.track->id);
        }
        for (const auto& clip : *row.clips)
            clips_[clip.id.value] = Ghost{clip, row.ref, row.docRow(), {}};
    }
}

const ClipLaneEnterExit::Ghost* ClipLaneEnterExit::remembered(std::int64_t id) const {
    const auto it = clips_.find(id);
    return it != clips_.end() ? &it->second : nullptr;
}

void ClipLaneEnterExit::keepTrimmedNotes(const synth::Clip& now) {
    constexpr double kEps = 1e-6;
    trimmed_.erase(now.id.value);
    const auto* was = remembered(now.id.value);
    if (was == nullptr || now.lengthBeats > was->clip.lengthBeats - kEps)
        return;
    const double shift = was->clip.startBeat - now.startBeat;
    auto old = was->clip.notes;
    for (auto& note : old)
        note.startBeat += shift; // on the beat it was on
    const auto holds = [&](const synth::MidiNote& outer, const synth::MidiNote& inner) {
        return outer.pitch == inner.pitch && outer.startBeat <= inner.startBeat + kEps &&
               outer.startBeat + outer.lengthBeats >= inner.startBeat + inner.lengthBeats - kEps;
    };
    auto kept = now; // the clip's own notes first, each drawn as it was, then what the cut took whole
    std::vector<bool> matched(old.size(), false);
    for (auto& note : kept.notes) {
        const auto it = std::find_if(old.begin(), old.end(), [&](const synth::MidiNote& o) { return holds(o, note); });
        if (it == old.end())
            return; // more than a cut changed
        matched[(size_t)(it - old.begin())] = true;
        note = *it;
    }
    for (size_t i = 0; i < old.size(); ++i)
        if (!matched[i])
            kept.notes.push_back(old[i]);
    trimmed_[now.id.value] = std::move(kept);
}

const std::vector<synth::MidiNote>& ClipLaneEnterExit::notesToDraw(const synth::Clip& clip, bool gliding) const {
    const auto it = gliding ? trimmed_.find(clip.id.value) : trimmed_.end();
    const bool same =
        it != trimmed_.end() && it->second.startBeat == clip.startBeat && it->second.lengthBeats == clip.lengthBeats;
    return same ? it->second.notes : clip.notes;
}

void ClipLaneEnterExit::clear() {
    driver_.stop();
    trimmed_.clear();
    if (!ghosts_.empty())
        repaintGhosts();
    ghosts_.clear();
    clips_.clear();
    tracks_.clear();
    trackOrder_.clear();
    placements_.clear();
    origins_.clear();
    returning_.clear();
    growOrigins_.clear();
    leavingScale_.clear();
    primed_ = false;
}

bool ClipLaneEnterExit::canAnimate() const {
    return forceAnimateForTest_ ? !animationsOff() : FadeVisibility::canAnimateIn(&owner_);
}

// A picture stays between the rect it rests in and its anchor (it shrinks toward its block's origin, which can lie
// outside the clip, or fades), so a frame repaints that span and a little around it for the clip outline.
void ClipLaneEnterExit::repaintGhosts() const {
    juce::Rectangle<int> area;
    for (const auto& ghost : ghosts_) {
        const auto x = (int)std::floor(ghost.anchor());
        const auto span = ghost.toward ? ghost.rect.getUnion(ghost.toward->getSmallestIntegerContainer())
                                       : ghost.rect.getUnion({x, ghost.rect.getY(), 1, ghost.rect.getHeight()});
        area = area.isEmpty() ? span : area.getUnion(span);
    }
    if (!area.isEmpty())
        repaintMotionArea(owner_, area.expanded(3));
}

void ClipLaneEnterExit::dropExits() {
    driver_.stop();
    if (!ghosts_.empty())
        repaintGhosts();
    ghosts_.clear();
}

// A split's cover and a real exit over the same beats of one row would show the removed part twice, so the exit wins.
void ClipLaneEnterExit::startExits(std::vector<Ghost> leaving) {
    leavingScale_.clear();
    if (leaving.empty())
        return; // whatever is still leaving carries on
    const auto replaces = [&](const Ghost& old) {
        return std::any_of(leaving.begin(), leaving.end(), [&](const Ghost& g) {
            return g.clip.id == old.clip.id || (old.cover && !g.cover && g.home == old.home &&
                                                g.clip.startBeat < old.clip.startBeat + old.clip.lengthBeats &&
                                                g.clip.startBeat + g.clip.lengthBeats > old.clip.startBeat);
        });
    };
    if (driver_.isRunning())
        for (const auto& old : ghosts_)
            if (!replaces(old)) {
                auto carried = old;
                carried.from = scaleOf(old);
                carried.alphaFrom = alphaOf(old);
                leaving.push_back(std::move(carried));
            }
    dropExits();
    if (!canAnimate() || (int)leaving.size() > kMaxEnterExit)
        return; // nothing to show: the clips are simply gone
    ghosts_ = std::move(leaving);
    fade_ = prefersReducedMotion();
    t_ = 0.0f;
    repaintGhosts();
    // Linear time: each picture eases it by its origin (scaleOf), like the strip's block above it.
    driver_.start(
        vblank_, motionMs(kExitMs, kReducedMs), [](float t) { return t; },
        [this](float t) {
            t_ = t;
            repaintGhosts();
        },
        [this] {
            repaintGhosts();
            ghosts_.clear();
        });
}

void ClipLaneEnterExit::coverSplitClips(
    const synth::TimelineDoc& doc, const std::function<juce::Rectangle<int>(const synth::Clip&, RowRef row)>& rectOf) {
    constexpr double kSameBeat = 1.0e-6;
    std::vector<Ghost> covering;
    for (const auto& row : everyClipRowOf(doc))
        for (const auto& left : *row.clips) {
            const auto was = clips_.find(left.id.value);
            if (was == clips_.end())
                continue;
            const auto& old = was->second.clip;
            const double end = old.startBeat + old.lengthBeats;
            const double cut = left.startBeat + left.lengthBeats;
            if (was->second.home != row.docRow() || std::abs(left.startBeat - old.startBeat) > kSameBeat ||
                cut > end - kSameBeat)
                continue;
            const bool rest = std::any_of(row.clips->begin(), row.clips->end(), [&](const synth::Clip& right) {
                return clips_.count(right.id.value) == 0 && std::abs(right.startBeat - cut) <= kSameBeat &&
                       std::abs(right.startBeat + right.lengthBeats - end) <= kSameBeat;
            });
            if (!rest)
                continue;
            covering.push_back(was->second);
            covering.back().rect = rectOf(old, was->second.row);
            if (covering.back().rect.isEmpty()) { // on a shut lane
                covering.pop_back();
                continue;
            }
            covering.back().cover = true;
        }
    startExits(std::move(covering));
}

} // namespace synth::ui
