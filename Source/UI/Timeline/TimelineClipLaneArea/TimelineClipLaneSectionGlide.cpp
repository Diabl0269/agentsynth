// TimelineClipLaneArea -- the clips a restore, a section edit or a repeat stamp changed: each moved clip glides from
// where it was to its new place, and a clip that arrives or leaves with a section block grows from and shrinks toward
// that block's origin (its edge or middle, SectionMotionOrigins), so the block and its clips are one picture. A clip
// that comes or goes on its own (a repeat stamp) grows in from its left edge and shrinks toward its middle
// (ClipLaneEnterExit), and one a card's button made goes back into that button and out of it again. The class is
// declared in TimelineClipLaneArea.h.

#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/MotionOrigin.h"
#include "UI/Layout/ReorderDrag/ReorderDragAnimator.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowShift.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include <algorithm>

namespace synth::ui {

using namespace detail;

// Moves keep the clip's id (a moved section's clips do too), so a clip present before and after glides. A clip that
// arrives on a track that was already there grows in, and one that leaves from a track that is still there shrinks
// away; a new or deleted track's clips go with its row's own motion. A doc replaced with no clip surviving is a load:
// nothing grows or shrinks. An undo or redo is an edit even when no clip survives it (redoing the delete of the only
// clip's section), so its clips still come and go with motion. A clip that arrives exactly where one left (a repeat
// rewritten with new ids) is the same clip to the eye, so neither of the pair moves. When clips leave, the ones that
// move glide over the exit's time, so a clip closing up behind a shrinking one keeps step with it, as the blocks do.
// A clip starts where its track's row stood (ClipRowShift): rows that change places take their clips, and a folder row
// its preview (a move key over the header rows' own time), and rows that come or go carry their clips in the list's
// motion.
void TimelineClipLaneArea::glideChangedClips(const ClipLaneChange& change, const std::map<std::int64_t, ClipPlace>& now,
                                             const NoteStartsById& noteStartsNow) {
    const auto layout = getRowLayout();
    const auto rectOf = [&](const ClipPlace& p) {
        return computeClipRect(viewState_, layout, p.row, p.start, p.length).toFloat();
    };
    const ClipRowShift rows(enterExit_->trackOrder(), doc_->getTracks(), layout);
    const auto stoodAt = [&](std::int64_t id, const ClipPlace& p) {
        const auto* was = enterExit_->remembered(id);
        const auto row = was != nullptr ? rowRefOf(*doc_, was->home) : RowRef();
        return row.isValid() ? rectOf({p.start, p.length, row}).translated(0.0f, (float)rows.offsetOf(was->home.track))
                             : rectOf(p);
    };
    const auto anchorX = [&](double beat) { return (float)TimelineViewState::pixelOf(viewState_.beatToX(beat)); };
    const auto& tracks = doc_->getTracks();
    const bool anyLeaving = std::any_of(clipPlaces_.begin(), clipPlaces_.end(),
                                        [&](const auto& kv) { return now.find(kv.first) == now.end(); });
    const double glideMs = anyLeaving                      ? ClipLaneEnterExit::kExitMs
                           : enterExit_->rowsMovingByKey() ? ReorderDragAnimator::kSettleMs
                                                           : KeyedRectTween::kMs;
    if (rows.rowsMoved())
        glideFolderPreviews(rows, glideMs);
    std::vector<std::int64_t> arriving;
    int survivors = 0;
    // A clip a drop put down glides only from where its drag drew it (dropShown_), so it stays where it was let go. A
    // copy the drop's own stamp rewrote under a new id is the same picture: it is matched by where its ghost was, and
    // the copy it replaced leaves without a shrink (`landed`).
    std::vector<ClipPlace> landed;
    const auto fromDrop = [&](std::int64_t id, const ClipPlace& place, bool isNew) {
        const auto to = rectOf(place);
        auto shown = dropShown_.find(id);
        if (shown == dropShown_.end() && isNew) {
            shown = std::find_if(dropShown_.begin(), dropShown_.end(),
                                 [&](const auto& kv) { return kv.second.toNearestInt() == to.toNearestInt(); });
            if (shown != dropShown_.end())
                landed.push_back(place);
        }
        if (shown == dropShown_.end())
            return false;
        if (shown->second.toNearestInt() == to.toNearestInt())
            clipGlide_->erase(id);
        else
            clipGlide_->retarget(id, shown->second, to, true, glideMs);
        return true;
    };
    for (const auto& [id, place] : now) {
        const auto was = clipPlaces_.find(id);
        if (was == clipPlaces_.end()) {
            if (fromDrop(id, place, true))
                continue;
            if (change.covers(place.start) && layout.rowHeight(place.row) > 0 &&
                enterExit_->knewTrack(tracks[(size_t)place.row.track].id))
                arriving.push_back(id);
            continue;
        }
        ++survivors;
        const auto from = stoodAt(id, was->second);
        const bool still = was->second.start == place.start && was->second.length == place.length;
        if (still && from == rectOf(place) && rows.rowsCameOrWent())
            clipGlide_->erase(id); // a glide still running would be caught in the picture of the moving rows
        if ((still && from == rectOf(place)) || !change.covers(place.start) || fromDrop(id, place, false))
            continue;
        if (const auto* clip = doc_->getClip(synth::ClipId{id}))
            enterExit_->keepTrimmedNotes(*clip);
        const auto starts = noteStartsNow.find(id);
        noteGlide_[id] = synth::classifyClipNoteGlide(
            was->second.length, place.length, clipNoteStarts_[id],
            starts != noteStartsNow.end() ? starts->second : std::vector<synth::ClipNoteStart>{});
        clipGlide_->retarget(id, clipGlide_->drawnAt(id, from), rectOf(place), true, glideMs);
    }
    if (change.replaced && !change.restored && survivors == 0)
        return;

    std::vector<ClipLaneEnterExit::Ghost> leaving;
    std::vector<ClipPlace> leftFrom;
    for (const auto& [id, place] : clipPlaces_) {
        if (now.find(id) != now.end() || std::find(landed.begin(), landed.end(), place) != landed.end())
            continue;
        const auto* ghost = enterExit_->remembered(id);
        // Outside the bars a repeat stamp rewrote, what left is what the user removed or glued.
        if (ghost != nullptr && !change.covers(place.start) &&
            spaceWasTaken(ghost->home, place.start, place.length, now))
            continue;
        if (ghost == nullptr || layout.rowHeight(rowRefOf(*doc_, ghost->home)) <= 0)
            continue;
        leaving.push_back(*ghost);
        leaving.back().rect = stoodAt(id, place).toNearestInt();
        leaving.back().row = rowRefOf(*doc_, ghost->home);
        leaving.back().from = enterExit_->leavingScale(id);
        if (const auto* block = change.sections.exitAt(place.start)) {
            leaving.back().origin = block->origin;
            leaving.back().anchorX = anchorX(block->beat);
        } else {
            leaving.back().toward = enterExit_->growOrigin(id);
        }
        leftFrom.push_back({place.start, place.length, leaving.back().row});
    }
    std::erase_if(arriving, [&](std::int64_t id) {
        const auto& place = now.at(id);
        for (size_t i = 0; i < leftFrom.size(); ++i)
            if (leftFrom[i] == place) {
                leftFrom.erase(leftFrom.begin() + (std::ptrdiff_t)i);
                leaving.erase(leaving.begin() + (std::ptrdiff_t)i);
                return true;
            }
        return false;
    });

    if ((int)arriving.size() <= ClipLaneEnterExit::kMaxEnterExit)
        for (const auto id : arriving) {
            const auto& place = now.at(id);
            const auto to = rectOf(place);
            const float from = enterExit_->returningScale(id); // a clip coming back mid-exit starts where it is drawn
            const auto* block = change.sections.growAt(place.start);
            noteGlide_[id] = synth::ClipNoteGlide::Scale; // the notes fill in with the clip
            const auto button = block == nullptr ? enterExit_->growOrigin(id) : std::nullopt;
            // A clip with neither grows from its own centre, the origin its exit shrinks toward (Ghost's default): the
            // glide's easeOutCubic is the exit's easeInCubic played backwards.
            clipGlide_->retarget(id,
                                 block != nullptr ? scaledTowardOrigin(to, from, block->origin, anchorX(block->beat))
                                 : button.has_value()
                                     ? scaledTowardRect(to, from, *button)
                                     : scaledTowardOrigin(to, from, MotionOrigin::Centre, to.getCentreX()),
                                 to, true, glideMs);
        }
    for (auto& ghost : leaving)
        ghost.selected = removedSelected_.count(ghost.clip.id.value) != 0;
    enterExit_->startExits(std::move(leaving));
}

bool TimelineClipLaneArea::spaceWasTaken(synth::ClipRow home, double start, double length,
                                         const std::map<std::int64_t, ClipPlace>& now) const {
    constexpr double kEps = 1.0e-6;
    const auto row = rowRefOf(*doc_, home);
    return std::any_of(now.begin(), now.end(), [&](const auto& kv) {
        const auto& place = kv.second;
        if (!(place.row == row) || place.start >= start + length - kEps || place.start + place.length <= start + kEps)
            return false;
        const auto was = clipPlaces_.find(kv.first);
        return was == clipPlaces_.end() || place.length > was->second.length + kEps;
    });
}

// A delete, a cut, an erase, a range delete: whichever path removed it, a clip that is gone from the document shrinks
// into its own middle where it rested, and a clip that slid to close the gap glides over the same time. Not shown: a
// removed track's or lane's clips (they go with the row), a clip on a shut lane or folder, and one whose place a glue,
// a recording or a rewrite has filled. A split or a trim keeps its ids, so nothing leaves.
void TimelineClipLaneArea::exitRemovedClips(const std::map<std::int64_t, ClipPlace>& now) {
    enterExit_->dropCovered([&](const ClipLaneEnterExit::Ghost& g) {
        return spaceWasTaken(g.home, g.clip.startBeat, g.clip.lengthBeats, now);
    });
    const auto layout = getRowLayout();
    std::vector<ClipLaneEnterExit::Ghost> leaving;
    for (const auto& [id, place] : clipPlaces_) {
        const auto* was = now.find(id) == now.end() ? enterExit_->remembered(id) : nullptr;
        if (was == nullptr || spaceWasTaken(was->home, place.start, place.length, now))
            continue;
        const auto row = rowRefOf(*doc_, was->home);
        if (!row.isValid() || layout.rowHeight(row) <= 0)
            continue;
        leaving.push_back(*was);
        leaving.back().row = row;
        leaving.back().rect = computeClipRect(viewState_, layout, row, place.start, place.length);
        leaving.back().selected = removedSelected_.count(id) != 0;
        leaving.back().from = enterExit_->leavingScale(id);
        leaving.back().toward = enterExit_->growOrigin(id);
    }
    if (leaving.empty())
        return;
    for (const auto& [id, place] : now) {
        const auto was = clipPlaces_.find(id);
        if (was == clipPlaces_.end() || was->second.start == place.start || was->second.length != place.length ||
            !(was->second.row == place.row))
            continue;
        const auto from = computeClipRect(viewState_, layout, was->second.row, was->second.start, was->second.length);
        const auto to = computeClipRect(viewState_, layout, place.row, place.start, place.length).toFloat();
        noteGlide_[id] = synth::ClipNoteGlide::Shift;
        clipGlide_->retarget(id, clipGlide_->drawnAt(id, from.toFloat()), to, true, ClipLaneEnterExit::kExitMs);
    }
    enterExit_->startExits(std::move(leaving));
}

// A folder row has no clips, so its preview glides under a key no clip has: the track's id, negative.
void TimelineClipLaneArea::glideFolderPreviews(const ClipRowShift& rows, double glideMs) {
    const auto layout = getRowLayout();
    for (const auto& track : doc_->getTracks()) {
        const int offset = rows.offsetOf(track.id);
        if (track.kind != synth::TrackKind::Folder || offset == 0)
            continue;
        const auto rest = rowBounds(layout, *rows.rowOf(track.id)).toFloat();
        clipGlide_->retarget(-track.id.value,
                             clipGlide_->drawnAt(-track.id.value, rest.translated(0.0f, (float)offset)), rest, false,
                             glideMs);
    }
}

// The leaving clips, drawn by the same paintClip as a live one, scaled toward their origin (or faded, under Reduce
// Motion) where they rested at the last sync. Nothing is drawn once the exit has landed.
void TimelineClipLaneArea::paintClipGhosts(juce::Graphics& g, const TimelineRowLayout& layout) {
    const auto& ghosts = enterExit_->ghosts();
    if (ghosts.empty() || doc_ == nullptr)
        return;
    for (const auto& ghost : ghosts) {
        const float alpha = enterExit_->alphaOf(ghost);
        const auto row = clipRowAt(*doc_, ghost.row);
        const float scale = enterExit_->scaleOf(ghost);
        if (!row || scale <= 0.01f || alpha <= 0.01f)
            continue;
        const auto rest = ghost.rect.toFloat();
        const auto drawn = ghost.toward ? scaledTowardRect(rest, scale, *ghost.toward)
                                        : scaledTowardOrigin(rest, scale, ghost.origin, ghost.anchor());
        if (!drawn.toNearestInt().expanded(3).intersects(g.getClipBounds()))
            continue;
        juce::Graphics::ScopedSaveState save(g);
        g.addTransform(
            ghost.toward
                ? juce::RectanglePlacement(juce::RectanglePlacement::stretchToFit).getTransformToFit(rest, drawn)
                : transformTowardOrigin(rest, scale, ghost.origin, ghost.anchor()));
        if (alpha < 1.0f)
            g.beginTransparencyLayer(alpha);
        paintClip(g, ghost.clip, *row, layout, ghost.selected);
        if (alpha < 1.0f)
            g.endTransparencyLayer();
    }
}

} // namespace synth::ui
