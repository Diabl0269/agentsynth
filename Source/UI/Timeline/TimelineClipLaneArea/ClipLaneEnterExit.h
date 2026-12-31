// ClipLaneEnterExit -- which doc changes the clip lane animates (a restore, a section edit, a repeat stamp), which side
// the section blocks such a change brings or takes away grow from and shrink to (the strip's rule,
// SectionMotionOrigins), and the pictures of the clips it took away, shrinking toward their block's origin where they
// were. The lane owns one; docs/layout/undo-glide.md ("Points, dots and clips") describes the motion. Message thread
// only.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/MotionOrigin.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineSectionStrip/SectionMotionOrigins.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace synth::ui {

/** What one refresh of the clip lane from the doc is. */
struct ClipLaneChange {
    bool intermediate = false;                    // between the steps of one section edit: the lane keeps its last sync
    bool animates = false;                        // a restore, a section edit, a repeat stamp or a row move by key
    bool replaced = false;                        // the doc was replaced (a load, an undo or a redo)
    bool restored = false;                        // an undo or a redo
    std::vector<std::pair<double, double>> spans; // a stamp: only clips starting in these spans move
    SectionMotionOrigins::Moves sections;         // the blocks that came and went, with their origins
    bool covers(double beat) const;
};

class ClipLaneEnterExit {
public:
    /** More clips than this coming or going in one change is a different song, not an edit: they land at once. */
    static constexpr int kMaxEnterExit = 64;
    static constexpr double kExitMs = 180.0;
    static constexpr double kReducedMs = 80.0;

    using Change = ClipLaneChange;

    /** `owner` is the clip lane: it must outlive this, is repainted by the exits and supplies their clock. */
    explicit ClipLaneEnterExit(juce::Component& owner);
    ~ClipLaneEnterExit();

    /** Reads the doc's counters and the section blocks that came and went at a refresh (`restored` from the lane's
     *  RestoreWatch) and, unless the refresh is intermediate, remembers the counters for the next one. */
    Change classify(const synth::TimelineDoc& doc, bool restored);
    /** Keeps a copy of every clip, the set of tracks and the placements at this sync, for the next change. */
    void remember(const synth::TimelineDoc& doc);
    bool knewTrack(synth::TrackId id) const { return tracks_.count(id.value) != 0; }
    /** The rows, top to bottom, at the last sync. */
    const std::vector<synth::TrackId>& trackOrder() const noexcept { return trackOrder_; }
    /** While on, a refresh animates as an undo of the same change would: the move keys step the track rows. */
    void setRowsMovingByKey(bool on) noexcept { rowsMovingByKey_ = on; }
    bool rowsMovingByKey() const noexcept { return rowsMovingByKey_; }

    /** One leaving clip: its copy from the last sync, the row and track it was on, where it rested, the origin and
     *  lane x it shrinks toward (its block's; by default its own middle) and the size it starts at. */
    struct Ghost {
        synth::Clip clip;
        RowRef row;
        synth::ClipRow home;
        juce::Rectangle<int> rect;
        MotionOrigin origin = MotionOrigin::Centre;
        std::optional<float> anchorX;
        float from = 1.0f;
        bool cover = false;                           // a split's old picture, fading off the clips that replaced it
        float alphaFrom = 1.0f;                       // the opacity it starts at
        bool selected = false;                        // drawn with the selected look it had when it was removed
        std::optional<juce::Rectangle<float>> toward; // a rect it shrinks into instead: the button it grew out of
        float anchor() const { return anchorX.value_or(rect.toFloat().getCentreX()); }
    };
    /** Clip `id` grew out of what `rectNow` answers (lane coordinates; none once it is gone): an undo sends it back
     *  there, a redo brings it out again. */
    void setGrowOrigin(std::int64_t id, std::function<std::optional<juce::Rectangle<float>>()> rectNow) {
        growOrigins_[id] = std::move(rectNow);
    }
    std::optional<juce::Rectangle<float>> growOrigin(std::int64_t id) const {
        const auto it = growOrigins_.find(id);
        return it != growOrigins_.end() ? it->second() : std::nullopt;
    }
    /** The clip `id` as remembered at the last sync, or null. */
    const Ghost* remembered(std::int64_t id) const;
    /** Starts `leaving` shrinking toward their origins (Reduce Motion: a fade; Animations Off or not showing:
     *  nothing). Exits still on screen carry on from where they are, so removals that arrive one refresh at a time
     *  leave together; with nothing new they are left alone. */
    void startExits(std::vector<Ghost> leaving);
    /** Drops the running pictures that `taken` says a clip now lies over (never a split's cover). */
    template <typename Taken>
    void dropCovered(Taken&& taken) {
        std::erase_if(ghosts_, [&](const Ghost& g) { return !g.cover && taken(g); });
        stopIfEmpty();
    }
    /** Ends every exit at once: the doc was replaced. */
    void dropExits();
    /** A split (a clip cut short, its rest now a new clip up to the old end) fades the old picture off the two halves.
     *  Call before remember(), on a change that does not otherwise animate. `rectOf` is where a clip rests. */
    void coverSplitClips(const synth::TimelineDoc& doc,
                         const std::function<juce::Rectangle<int>(const synth::Clip&, RowRef row)>& rectOf);
    /** Drops the pictures of clips that are back (`alive` says which ids are in the doc), keeping the size each was
     *  drawn at for returningScale. */
    template <typename Alive>
    void dropReturned(Alive&& alive) {
        returning_.clear();
        std::erase_if(ghosts_, [&](const Ghost& g) {
            const bool back = !g.cover && alive(g.clip.id.value);
            if (back && driver_.isRunning())
                returning_[g.clip.id.value] = scaleOf(g);
            return back;
        });
        stopIfEmpty();
    }
    /** A clip that is leaving while it still grows in was drawn at `scale` (0..1) of its size: its exit starts there.
     */
    void noteLeavingScale(std::int64_t id, float scale) { leavingScale_[id] = std::clamp(scale, 0.0f, 1.0f); }
    float leavingScale(std::int64_t id) const {
        const auto it = leavingScale_.find(id);
        return it != leavingScale_.end() ? it->second : 1.0f;
    }
    /** The size (0..1) a clip that just came back was drawn at while it left, so its grow starts there; 0 if none. */
    float returningScale(std::int64_t id) const {
        const auto it = returning_.find(id);
        return it != returning_.end() ? it->second : 0.0f;
    }
    void clear();

    /** A clip that a change only cut shorter keeps drawing its old notes while its edge glides over them. Call before
     *  remember(), with the clip as it is now. */
    void keepTrimmedNotes(const synth::Clip& now);
    /** Forgets the kept notes; the lane calls it at a refresh with no glide running. */
    void dropTrimmedNotes() { trimmed_.clear(); }
    /** The notes to draw for `clip`: the doc's, or while `gliding` the ones it had before it was cut shorter. */
    const std::vector<synth::MidiNote>& notesToDraw(const synth::Clip& clip, bool gliding) const;

    const std::vector<Ghost>& ghosts() const noexcept { return ghosts_; }
    /** The scale (toward the picture's origin) one picture is drawn at now, the first picture's, and the opacity. */
    float scaleOf(const Ghost& ghost) const {
        return fades(ghost) ? 1.0f : std::max(0.0f, ghost.from * (1.0f - exitProgress(ghost.origin, t_)));
    }
    float alphaOf(const Ghost& ghost) const noexcept {
        return ghost.alphaFrom * (fades(ghost) ? 1.0f - easeInCubic(t_) : 1.0f);
    }
    float scale() const { return ghosts_.empty() ? 1.0f : scaleOf(ghosts_.front()); }
    float alpha() const noexcept { return ghosts_.empty() ? 1.0f : alphaOf(ghosts_.front()); }

    void forceAnimateForTest(bool force) noexcept { forceAnimateForTest_ = force; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }
    bool isExitingForTest() const noexcept { return driver_.isRunning(); }

private:
    bool canAnimate() const;
    bool fades(const Ghost& ghost) const noexcept { return fade_ || ghost.cover; }
    void stopIfEmpty() {
        if (ghosts_.empty())
            driver_.stop();
    }
    void repaintGhosts() const;

    juce::Component& owner_;
    std::map<std::int64_t, Ghost> clips_; // every clip at the last sync, by id (rect left empty)
    std::set<std::int64_t> tracks_;
    std::vector<synth::TrackId> trackOrder_;
    bool rowsMovingByKey_ = false;
    std::map<std::int64_t, synth::Clip> trimmed_; // the new span of each cut clip, with the notes it had before
    std::vector<PlacementSpan> placements_;
    SectionMotionOrigins origins_;
    std::map<std::int64_t, float> returning_;
    std::map<std::int64_t, std::function<std::optional<juce::Rectangle<float>>()>> growOrigins_; // setGrowOrigin
    std::map<std::int64_t, float> leavingScale_; // noted between classify and startExits
    std::int64_t seenEdit_ = 0, seenStamp_ = 0, seenReplace_ = 0;
    bool primed_ = false;

    std::vector<Ghost> ghosts_;
    float t_ = 0.0f;
    bool fade_ = false;
    bool forceAnimateForTest_ = false;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
};

} // namespace synth::ui
