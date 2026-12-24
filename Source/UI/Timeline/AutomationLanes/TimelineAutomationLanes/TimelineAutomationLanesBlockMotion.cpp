// Concern: TimelineAutomationLanes' motion when something in an open track's fold-out comes or goes. A lane block that
// arrives (added, duplicated, moved here, an undo bringing it back) grows from nothing to its height; one that leaves
// (deleted, moved to another track, an undo taking it away) shrinks to nothing in its old place, drawn as a picture
// taken just before it went. A modulator row that arrives (added, moved here from another lane) grows the same way,
// and one that leaves is a picture too, fading out in a gap that closes. Every height feeds the track layout
// (extraHeights), so the tracks below glide through the usual onLayoutChanged path. One AnimationDriver steps every
// tween (160 ms easeOutCubic, retargeted from where each one is when another starts); it lands at once off screen,
// under Reduce Motion and with Animations off. The room a dragged modulator row makes in another lane steps on the same
// driver (TimelineAutomationLanesDragGap.cpp). docs/layout/animation.md "Lane blocks and modulator rows".
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "AppUndoManager.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kBlockMs = 160.0;

int scaled(int height, float presence) { return std::max(0, (int)std::lround((double)height * (double)presence)); }
} // namespace

// Painted at its own resolution from the top-left corner, so a shrinking gap clips it instead of squashing it.
TimelineAutomationLanes::BlockPicture::BlockPicture(juce::Image image, float scale)
    : image_(std::move(image))
    , scale_(scale > 0.0f ? scale : 1.0f) {
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
}

void TimelineAutomationLanes::BlockPicture::paint(juce::Graphics& g) {
    if (image_.isValid())
        g.drawImageTransformed(image_, juce::AffineTransform::scale(1.0f / scale_));
}

std::unique_ptr<TimelineAutomationLanes::BlockPicture> TimelineAutomationLanes::pictureOf(juce::Component& parent,
                                                                                          juce::Rectangle<int> area) {
    const float scale = juce::Component::getApproximateScaleFactorForComponent(&parent);
    auto picture = std::make_unique<BlockPicture>(parent.createComponentSnapshot(area, true, scale), scale);
    parent.addAndMakeVisible(*picture);
    picture->setBounds(area);
    return picture;
}

// The same test every other timeline motion asks: on screen (or forced by a test), and neither Reduce Motion nor Off.
bool TimelineAutomationLanes::canAnimateBlocks() const {
    return FadeVisibility::canAnimateIn(&headerParent_) && !prefersReducedMotion();
}

juce::String TimelineAutomationLanes::laneMotionKey(synth::LaneId lane) {
    return "lane:" + juce::String((juce::int64)lane.value);
}

// Per lane: a routing moved between two lanes of the same jack keeps its key, and may leave one lane as it arrives in
// the other.
juce::String TimelineAutomationLanes::rowMotionKey(synth::LaneId lane, const juce::String& routingKey) {
    return juce::String((juce::int64)lane.value) + "|" + routingKey;
}

float TimelineAutomationLanes::arrivingPresence(const juce::String& key) const {
    const auto it = arriving_.find(key);
    return it != arriving_.end() ? it->second.now : 1.0f;
}

void TimelineAutomationLanes::growIn(const juce::String& key) {
    if (!canAnimateBlocks())
        return;
    arriving_[key] = {0.0f, 1.0f, 0.0f};
    startBlockMotion();
}

// A restart retargets every tween in flight from where it stands, so a second change mid-motion never jumps.
void TimelineAutomationLanes::startBlockMotion() {
    for (auto& [key, tween] : arriving_)
        tween.from = tween.now;
    for (auto& [key, travel] : travel_)
        travel.tween.from = travel.tween.now;
    for (auto& [key, tween] : crowdTweens_)
        tween.from = tween.now;
    for (auto& [row, tween] : heightTweens_)
        tween.from = tween.now;
    for (auto& leaving : leavingLanes_)
        leaving.presence.from = leaving.presence.now;
    for (auto& leaving : leaving_)
        leaving->presence.from = leaving->presence.now;
    for (auto& [key, gap] : dragGaps_)
        gap.from = gap.now;
    dragClosure_.from = dragClosure_.now;
    blockDriverRunning_ = true;
    blockDriver_.start(
        foldUpdater_, kBlockMs, easeOutCubic, [this](float t) { frameBlockMotion(t); }, [this] { landBlockMotion(); });
}

void TimelineAutomationLanes::frameBlockMotion(float t) {
    const auto step = [t](FoldTween& tween) { tween.now = tween.from + (tween.to - tween.from) * t; };
    for (auto& [key, tween] : arriving_)
        step(tween);
    for (auto& [key, travel] : travel_)
        step(travel.tween);
    for (auto& [key, tween] : crowdTweens_)
        step(tween);
    for (auto& [row, tween] : heightTweens_)
        step(tween);
    for (auto& leaving : leavingLanes_)
        step(leaving.presence);
    for (auto& leaving : leaving_)
        step(leaving->presence);
    for (auto& [key, gap] : dragGaps_)
        step(gap);
    step(dragClosure_);
    if (onLayoutChanged)
        onLayoutChanged();
}

// Everything that arrived is whole and everything that left is gone; the pictures and the faded rows go with it.
void TimelineAutomationLanes::landBlockMotion() {
    blockDriver_.stop(foldUpdater_);
    blockDriverRunning_ = false;
    arriving_.clear();
    for (const auto& [id, header] : headers_)
        if (travel_.count(laneMotionKey(id)) > 0)
            followLaneColour(id, std::nullopt, 1.0f);
    travel_.clear();
    travelShift_.clear();
    for (const auto& [lane, entry] : modulators_)
        for (size_t i = 0; i < entry.rows.size() && i < entry.infos.size(); ++i)
            if (const auto tween = crowdTweens_.find(entry.infos[i].key()); tween != crowdTweens_.end())
                entry.rows[i]->setCrowdMix(tween->second.to);
    crowdTweens_.clear();
    heightTweens_.clear();
    leavingLanes_.clear();
    leaving_.clear();
    landDragGaps(); // a gap still open (the drag hovers on) stays open
    if (onLayoutChanged)
        onLayoutChanged();
}

// A mod row dragged across the size where three lines no longer fit eases into the one-line look (its controls fade
// while the title line grows) and back, on the same block clock as every other row motion. It lands at once off screen,
// under Reduce Motion and with Animations Off, and for a row's first layout. The saved fold is not touched.
void TimelineAutomationLanes::easeRowCrowd(ModulatorRow& row) {
    const auto& key = row.getInfo().key();
    const float target = row.isCrowdTarget() ? 1.0f : 0.0f;
    const auto running = crowdTweens_.find(key);
    if (running != crowdTweens_.end() && running->second.to == target) {
        row.setCrowdMix(running->second.now);
        return;
    }
    const float shown = running != crowdTweens_.end() ? running->second.now : row.getCrowdMix();
    if (shown == target || !canAnimateBlocks()) {
        crowdTweens_.erase(key);
        row.setCrowdMix(target);
        return;
    }
    crowdTweens_[key] = {shown, target, shown};
    row.setCrowdMix(shown);
    startBlockMotion();
}

void TimelineAutomationLanes::stepBlockMotionForTest(float t) {
    if (!blockDriverRunning_)
        return;
    if (t >= 1.0f)
        landBlockMotion();
    else
        frameBlockMotion(t);
}

// The track's blocks top to bottom: its lanes (an amount lane is a block of no height) and headings, with every leaving
// block right under the one it followed. One whose block above has gone too closes the list.
std::vector<TimelineAutomationLanes::BlockRef> TimelineAutomationLanes::blocksOf(const synth::Track& track) const {
    std::vector<BlockRef> blocks;
    std::set<juce::String> listed;
    const auto leavingAfter = [this, &blocks, &track](const juce::String& after) {
        for (const auto& leaving : leavingLanes_)
            if (leaving.track == track.id && leaving.after == after)
                blocks.push_back({nullptr, &leaving, scaled(leaving.height, leaving.presence.now)});
    };
    leavingAfter({});
    for (const auto& entry : entriesOf(track)) {
        const auto key = entry.lane != nullptr ? laneMotionKey(entry.lane->id) : headingMotionKey(entry.heading->key);
        const int height = entry.lane != nullptr ? laneBlockHeight(*entry.lane) : headingHeight(*entry.heading);
        blocks.push_back({entry.lane, nullptr, height, entry.heading});
        listed.insert(key);
        leavingAfter(key);
    }
    for (const auto& leaving : leavingLanes_)
        if (leaving.track == track.id && leaving.after.isNotEmpty() && listed.count(leaving.after) == 0)
            blocks.push_back({nullptr, &leaving, scaled(leaving.height, leaving.presence.now)});
    return blocks;
}

// The block above `key` in the old order that is still listed in the new one.
juce::String
TimelineAutomationLanes::blockAfter(synth::TrackId track, const juce::String& key,
                                    const std::map<synth::TrackId, std::vector<juce::String>>& order) const {
    const auto before = shownOrder_.find(track);
    const auto now = order.find(track);
    if (before == shownOrder_.end() || now == order.end())
        return {};
    const auto at = std::find(before->second.begin(), before->second.end(), key);
    for (auto i = std::distance(before->second.begin(), at); i-- > 0;) {
        const auto& above = before->second[static_cast<size_t>(i)];
        if (std::find(now->second.begin(), now->second.end(), above) != now->second.end())
            return above;
    }
    return {};
}

// Called by syncPools with the lane blocks each open track shows now, before the headers of the lanes that went are
// dropped. Only a track that was open before and still is moves: opening or folding a track, or a project load (the
// whole doc replaced outside an undo or redo), lands at once. A lane that turned into a modulator's amount band, or
// one that came and went within one change (an edit in several steps, never drawn), has no block to shrink.
void TimelineAutomationLanes::noteLaneBlockChanges(const std::map<synth::TrackId, std::vector<synth::LaneId>>& shown) {
    const bool loaded = doc_->getReplaceCount() != replaceCountSeen_ && (undo_ == nullptr || !undo_->isRestoring());
    replaceCountSeen_ = doc_->getReplaceCount();
    const bool animate = canAnimateBlocks() && !loaded;
    std::map<synth::TrackId, std::vector<juce::String>> order;
    for (const auto& track : doc_->getTracks())
        if (isVisibleLane(track))
            for (const auto& entry : entriesOf(track))
                order[track.id].push_back(entry.lane != nullptr ? laneMotionKey(entry.lane->id)
                                                                : headingMotionKey(entry.heading->key));
    const auto has = [](const std::vector<synth::LaneId>& ids, synth::LaneId id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    for (const auto& [track, before] : shownBlocks_) {
        const auto now = shown.find(track);
        if (now == shown.end())
            continue;
        for (const auto lane : before) {
            if (has(now->second, lane))
                continue;
            // A lane another track shows now moved there: the growth started for it is that track's, not this block's.
            const bool movedOn =
                std::any_of(shown.begin(), shown.end(), [&](const auto& other) { return has(other.second, lane); });
            const auto arriving = arriving_.find(laneMotionKey(lane));
            if (!movedOn && arriving != arriving_.end() && arriving->second.now <= 0.0f) {
                arriving_.erase(arriving);
                continue;
            }
            const auto placed = placedBlockHeights_.find(lane);
            if (!animate || placed == placedBlockHeights_.end() ||
                (doc_->getLane(lane) != nullptr && isAmountLane(lane)))
                continue;
            retireBlock(laneMotionKey(lane), headerFor(lane), editorFor(lane), placed->second, track,
                        blockAfter(track, laneMotionKey(lane), order));
        }
        for (const auto lane : now->second)
            if (!has(before, lane) && animate)
                growIn(laneMotionKey(lane));
    }
    noteHeadingChanges(order, animate);
    shownBlocks_ = shown;
    shownOrder_ = std::move(order);
}

// A picture of the block as it stands now (its header and modulator rows; its curve and bands), shrinking where it was.
void TimelineAutomationLanes::retireBlock(const juce::String& key, juce::Component* header, juce::Component* body,
                                          int height, synth::TrackId track, const juce::String& after) {
    if (header == nullptr || height <= 0)
        return;
    LeavingLane leaving;
    leaving.key = key;
    leaving.track = track;
    leaving.after = after;
    leaving.height = height;
    leaving.header = pictureOf(headerParent_, {0, header->getY(), header->getWidth(), height});
    if (body != nullptr)
        leaving.body = pictureOf(*bodies_, {0, body->getY(), bodies_->getWidth(), height});
    leavingLanes_.push_back(std::move(leaving));
    startBlockMotion();
}

void TimelineAutomationLanes::placeLeavingLaneHeader(const LeavingLane& leaving, int y, int width) {
    if (leaving.header == nullptr)
        return; // an empty gap: the block itself is gliding to its new home
    leaving.header->setBounds(placingLeft_, y, width, scaled(leaving.height, leaving.presence.now));
    leaving.header->setAlpha(leaving.presence.now);
}

// The lanes-region half of each leaving block, in the same content rows the header column gives it.
void TimelineAutomationLanes::placeLeavingLaneBodies(const TimelineRowLayout& layout) {
    if (leavingLanes_.empty())
        return;
    const int scroll = (int)std::llround(viewState_.trackScrollY);
    const auto& tracks = doc_->getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i) {
        const auto& track = tracks[(size_t)i];
        if (!isVisibleLane(track))
            continue;
        int y = layout.trackTop(i) + layout.trackRowHeight(i) + takeBlockOf(track.id);
        for (const auto& block : blocksOf(track)) {
            if (block.leaving != nullptr && block.leaving->body != nullptr) {
                block.leaving->body->setBounds(0, y - scroll, bodies_->getWidth(), block.height);
                block.leaving->body->setAlpha(block.leaving->presence.now);
            }
            y += block.height;
        }
    }
}

//==============================================================================
// Leaving modulator rows

// What a leaving row still takes of its lane's block: its shrinking gap, while its lane is on screen.
int TimelineAutomationLanes::leavingRowHeight(const LeavingModulator& leaving) const {
    if (leaving.presence.now <= 0.0f || modulators_.count(leaving.lane) == 0)
        return 0;
    return scaled(leaving.height, leaving.presence.now);
}

// The leaving rows standing just before the lane's `slot`th row (`slot` == count: after the last); a slot past the
// rows the lane has now closes the list.
int TimelineAutomationLanes::leavingRowsHeightAt(synth::LaneId lane, int slot) const {
    const int count = modulatorCount(lane);
    int height = 0;
    for (const auto& leaving : leaving_)
        if (leaving->lane == lane && std::min(leaving->slot, count) == slot)
            height += leavingRowHeight(*leaving);
    return height;
}

// Where the leaving row's gap starts under its lane row, px: the rows before its slot and the leaving rows ahead of it
// in that slot.
int TimelineAutomationLanes::leavingRowOffset(const LeavingModulator& leaving) const {
    const int count = modulatorCount(leaving.lane);
    const int slot = std::min(leaving.slot, count);
    int offset = slot > 0 ? modulatorOffset(leaving.lane, slot - 1) + modulatorRowHeightFor(leaving.lane, slot - 1) +
                                trayExtentOf(leaving.lane, slot - 1)
                          : trayExtentOf(leaving.lane);
    offset += dragGapAt(leaving.lane, slot);
    for (const auto& other : leaving_) {
        if (other.get() == &leaving)
            break;
        if (other->lane == leaving.lane && std::min(other->slot, count) == slot)
            offset += leavingRowHeight(*other);
    }
    return offset;
}

// Places the lane's leaving rows of `slot` from `y` down, returning the height they take. Each picture is cut by its
// gap down to no height (setBounds repaints the old and new bounds every frame, the last one included); one whose gap
// never opened (Reduce Motion) stays where it stood while its fade ends.
int TimelineAutomationLanes::placeLeavingRows(synth::LaneId lane, int slot, int y, int width) {
    const int count = modulatorCount(lane);
    int taken = 0;
    for (const auto& leaving : leaving_) {
        if (leaving->lane != lane || std::min(leaving->slot, count) != slot)
            continue;
        const int height = leavingRowHeight(*leaving);
        if (height > 0 || leaving->shrinks)
            leaving->row->setBounds(placingLeft_, y + taken, width, height);
        taken += height;
    }
    return taken;
}

void TimelineAutomationLanes::placeLeavingBands(const TimelineRowLayout& layout, int scroll) {
    for (const auto& leaving : leaving_) {
        const int height = leavingRowHeight(*leaving);
        if (height <= 0 && !leaving->shrinks)
            continue;
        const auto row = laneRowContentBounds(leaving->lane, layout);
        if (row.isEmpty())
            continue;
        const int top = row.getY() + laneRowHeight(leaving->lane) + leavingRowOffset(*leaving);
        leaving->band->setBounds(0, top - scroll, row.getWidth(), height);
    }
}

} // namespace synth::ui
