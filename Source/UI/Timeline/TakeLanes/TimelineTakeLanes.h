#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/ReorderDrag/ReorderDragSession.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"
#include "UI/Timeline/TimelineRowLayout.h"
#include "UI/Timeline/TrackFolderFold.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace synth::ui {

class TrackTakesButton;

// The take lanes that fold out under an audio track (docs/timeline/take-comping.md): the Takes button in the track's
// header shows or hides them, and, opened, one lane per take sits directly under the track row with an empty one under
// the last. This owns the header cells, the lanes' heights and motion, and the edits of whole lanes; the rows' clips
// are drawn and edited by TimelineClipLaneArea. Open state is runtime-only (never saved). Message thread only.
class TimelineTakeLanes {
public:
    static constexpr int kRowHeight = 30; // one take lane at its default height, px (not zoom-scaled)
    static constexpr double kHeightStep = 1.25;

    explicit TimelineTakeLanes(juce::Component& headerParent);
    ~TimelineTakeLanes();

    /** Motion frames and a changed set of lanes: the panel pushes the geometry and lays out again. */
    std::function<void()> onLayoutChanged;
    /** Runs an edit as one undo step (the track header host's). Unset runs it as it is. */
    std::function<void(const std::function<void()>&)> performEdit;
    /** True (after saying why) when the track takes no edits, e.g. a frozen one. */
    std::function<bool(synth::TrackId)> refusesEdits;
    std::function<double()> secondsPerBeat;               // the song's, for what a beat of a file lasts
    std::function<const synth::TempoMapData*()> tempoMap; // the song's, or null; used where its tempo changes
    /** A lane took the keyboard: the panel's focused track follows. */
    std::function<void(synth::ClipRow)> onLaneFocused;
    /** A key on a lane's cell, and its right-click menu. */
    std::function<bool(synth::ClipRow, const juce::KeyPress&)> onLaneKey;
    std::function<void(synth::ClipRow)> onLaneMenu;
    /** A track's lanes start to close: their clips leave the selection. */
    std::function<void(synth::TrackId)> onLanesClosing;
    /** The track's Takes button in its header. */
    std::function<TrackTakesButton*(synth::TrackId)> takesButtonFor;
    /** The display text of the show/hide action's and the solo action's current bindings, for the tooltips. */
    std::function<juce::String()> toggleShortcutText;
    std::function<juce::String()> soloShortcutText;
    /** Up from the first lane, or lanes closing under the keyboard: it goes back up to the track. */
    std::function<void(synth::TrackId)> onFocusLeaveUp;
    /** Scrolls the track list for a lane held at its edge; gives the pointer's y in the list (screen y, press y). */
    std::function<float(int, int)> followReorderDrag;
    std::function<void()> reorderDragEnded;

    void setTimelineDoc(synth::TimelineDoc* doc) noexcept { doc_ = doc; }

    /** Re-derives the cells from the doc (call on every doc change). */
    void sync(bool animate = true);
    /** Per track, in doc order: the lanes' rows for the clip lane area, the empty one last. None while closed. */
    std::vector<std::vector<LaneSlot>> laneSlots() const;
    /** Per-track height of the open lanes (0 while closed), in doc track order, px. */
    std::vector<int> extraHeights() const;
    int blockHeight(synth::TrackId track) const;
    /** Places the lane headers of `track` with the first one's top at content y `firstY` (the track row's bottom edge)
     *  and refreshes its Takes button. `shown` is false while the track's own row is folded away (a closed folder),
     *  `alpha` its row's presence. */
    void placeHeadersFor(synth::TrackId track, int firstY, juce::Range<int> across, bool shown, float alpha);

    // ---- Open and closed ----

    /** True for a track that can have take lanes: an audio track. */
    bool canHaveLanes(synth::TrackId track) const;
    bool isExpanded(synth::TrackId track) const { return expanded_.count(track.value) > 0; }
    void setExpanded(synth::TrackId track, bool expanded);
    /** Opens or closes the lanes; false (nothing happens) for a track that can have none. */
    bool toggle(synth::TrackId track);
    /** How open the lanes are, 0 to 1 (mid-fold in between). */
    float openness(synth::TrackId track) const { return fold_.openness(track); }
    /** The lanes with a take, without the empty one. */
    int laneCount(synth::TrackId track) const;

    // ---- The keyboard ----

    /** The lane whose cell (or S) holds the keyboard. */
    std::optional<synth::ClipRow> focusedRow() const;
    /** The lane the keyboard was last on, while it exists. */
    std::optional<synth::ClipRow> activeRow() const { return active_; }
    /** Moves the keyboard one lane up (-1) or down (+1), opening closed lanes first; Up from the first goes back to
     *  the track. False when the track can have no lanes. */
    bool moveFocus(synth::TrackId track, int direction);
    bool focusLane(synth::ClipRow row);
    /** The open lanes' cells, top to bottom, for the header column's arrow keys. */
    std::vector<juce::Component*> keyboardStopsFor(synth::TrackId track) const;

    // ---- Whole-lane edits, one undo step each; false when nothing changed ----

    /** A new empty lane under `row` (under the track itself: the first). The keyboard goes to it. */
    bool insertLaneBelow(synth::ClipRow row);
    bool duplicateLane(synth::ClipRow row);
    /** The keyboard goes to the lane that takes its place. */
    bool removeLane(synth::ClipRow row);
    bool moveLane(synth::ClipRow row, int delta);
    bool renameLane(synth::ClipRow row, const juce::String& name);
    /** Opens the lane's name for editing. */
    bool beginRename(synth::ClipRow row);
    /** Plays the lane alone, or the track again when it was the soloed one. */
    bool toggleSolo(synth::ClipRow row);
    /** Forgets every lane; what the track plays stays. */
    bool keepComposite(synth::TrackId track);
    /** Every lane of the track one step taller (+1), shorter (-1), or back at the default (0). */
    bool stepHeight(synth::TrackId track, int direction);

    TakeHeader* headerFor(synth::ClipRow row) const;

    // ---- The reorder drag ----

    bool isReorderDragging() const noexcept { return drag_.animator().isDragging(); }
    /** The list scrolled under a resting pointer. */
    void reaimReorderDrag(int screenY);

    /** Test seams. */
    void landMotionForTest();
    void stepLaneMotionForTest(float t) { laneFold_.stepForTest(t); }
    bool isFolding() const noexcept { return fold_.isFolding() || laneFold_.isFolding(); }
    ReorderDragSession& dragSessionForTest() noexcept { return drag_; }

private:
    using Key = std::pair<std::int64_t, std::int64_t>; // track, lane
    static Key keyOf(synth::ClipRow row) { return {row.track.value, row.lane.value}; }

    /** A lane that is gone from the doc and still shrinking away above row `index`. */
    struct Leaving {
        std::int64_t track;
        std::int64_t lane;
        int index;
    };

    std::vector<synth::ClipRow> rowsOf(const synth::Track& track) const;
    std::vector<LaneSlot> slotsOf(const synth::Track& track) const;
    float presenceOf(synth::ClipRow row) const;
    int drawnOffsetOf(const synth::Track& track, int lane) const;
    std::vector<float> laneStarts(const synth::Track& track) const;
    double heightScaleOf(const synth::Track& track) const;

    void edit(const std::function<void()>& mutation);
    bool refuses(synth::TrackId track) const { return doc_ == nullptr || (refusesEdits && refusesEdits(track)); }
    void makeHeader(synth::ClipRow row);
    void refreshHeader(synth::ClipRow row, const synth::Track& track, int trackIndex);
    void syncTakesButton(synth::TrackId track);
    void retargetMotion(bool animate);
    void noteLaneChanges(const synth::Track& track, std::map<std::int64_t, TrackFolderFold::Pose>& start);
    void startGlide(const synth::Track& track, const std::vector<std::int64_t>& before);
    void relayout();

    void beginDrag(synth::ClipRow row, int screenY);
    void dragTo(int screenY);
    void endDrag();
    void beginHeightDrag(synth::ClipRow row);
    void dragHeight(int deltaPx);
    void endHeightDrag();

    juce::Component& headerParent_;
    synth::TimelineDoc* doc_ = nullptr;
    TrackFolderFold fold_;     // each track's lanes, all together
    TrackFolderFold laneFold_; // one lane coming or going; keyed by lane id, an empty lane by its track's, negated
    std::set<std::int64_t> expanded_;
    std::map<Key, std::unique_ptr<TakeHeader>> headers_;
    std::map<std::int64_t, std::vector<std::int64_t>> knownLanes_; // each track's lane ids at the last sync
    std::vector<Leaving> leaving_;
    std::map<std::int64_t, int> firstY_; // where each track's lanes start in the header list
    std::optional<synth::ClipRow> active_;

    ReorderDragSession drag_;
    std::int64_t dragTrack_ = 0;
    std::vector<std::int64_t> dragLanes_; // the order the drag started from
    int dragPressY_ = 0;
    bool committingDrag_ = false;

    juce::VBlankAnimatorUpdater glideUpdater_;
    AnimationDriver glide_; // lanes whose order a key or an undo changed
    std::map<std::int64_t, float> glideFrom_;
    float glideLeft_ = 0.0f;

    struct HeightDrag {
        synth::TrackId track;
        int rowsAbove = 1; // rows from the first to the dragged edge
        double startScale = 1.0;
        double scale = 1.0;
    };
    std::optional<HeightDrag> heightDrag_;
};

} // namespace synth::ui
