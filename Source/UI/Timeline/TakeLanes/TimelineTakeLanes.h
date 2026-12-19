#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"
#include "UI/Timeline/TimelineRowLayout.h"
#include "UI/Timeline/TimelineViewState.h"
#include "UI/Timeline/TrackFolderFold.h"
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace synth::ui {

class TrackTakesButton;

// The take lanes that fold out under an audio track holding recorded takes (docs/timeline/take-comping.md): the Takes
// button in the track's header shows or hides them, and, opened, one 30 px lane per take sits directly under the track
// row with the comp's played stretches lit. The panel owns one; it adds getBodies() over its lanes region and gives it
// the header list its header cells live in. Open state is runtime-only (never saved). Message thread only.
class TimelineTakeLanes {
public:
    static constexpr int kRowHeight = 30; // one take lane, px (not zoom-scaled)

    TimelineTakeLanes(TimelineViewState& viewState, juce::Component& headerParent);
    ~TimelineTakeLanes();

    /** Fold frames and a changed set of lanes: the panel pushes the geometry and lays out again. */
    std::function<void()> onLayoutChanged;
    /** Runs an edit as one undo step (the track header host's). Unset runs it as it is. */
    std::function<void(const std::function<void()>&)> performEdit;
    std::function<bool(juce::Graphics&, const Clip&, juce::Rectangle<int>, juce::Colour)> paintWaveform;
    std::function<double()> secondsPerBeat; // the song's, for what a beat of a take's file lasts
    std::function<double()> beatsPerBar;
    std::function<double()> playheadBeat;
    /** A lane took keyboard focus: the panel's selected track follows. */
    std::function<void(synth::TrackId)> onTrackFocused;
    /** The track's Takes button in its header (made on first use when `create`, else null when it has none yet). */
    std::function<TrackTakesButton*(synth::TrackId, bool create)> takesButtonFor;
    /** The display text of the show/hide action's current binding, for the button's tooltip. */
    std::function<juce::String()> toggleShortcutText;
    /** The display text of the solo action's current binding, for the S's tooltip. */
    std::function<juce::String()> soloShortcutText;
    /** The sparkle chip of `track` was pressed (or Make a sound's key): the panel grows out of `chip`. */
    std::function<void(synth::TrackId, juce::Component& chip)> onMakeSound;
    /** The display text of Make a sound's binding, for the chip's tooltip. */
    std::function<juce::String()> makeSoundShortcutText;
    /** Up from the first lane: the keyboard goes back up to the track's header (its Takes button). */
    std::function<void(synth::TrackId)> onFocusLeaveUp;

    void setTimelineDoc(synth::TimelineDoc* doc) noexcept { doc_ = doc; }
    juce::Component& getBodies() noexcept;
    void setBodiesOpen(bool open);

    /** Re-derives the cells and rows from the doc (call on every doc change). */
    void sync(bool animate = true);
    /** Per-track height of the open lanes (0 while closed), in doc track order, px. */
    std::vector<int> extraHeights() const;
    int blockHeight(synth::TrackId track) const;
    /** Places the lane headers of `track` with the first one's top at content y `firstY` (the track row's bottom edge)
     *  and refreshes its Takes button. `shown` is false while the track's own row is folded away (a closed folder),
     *  `alpha` its row's presence. */
    void placeHeadersFor(synth::TrackId track, int firstY, int width, bool shown, float alpha);
    /** Places every lane row from `layout`, offset by the vertical scroll. */
    void placeBodies(const TimelineRowLayout& layout);

    bool hasTakes(synth::TrackId track) const;
    /** True when one of the track's lanes holds keyboard focus. */
    bool holdsFocus(synth::TrackId track) const;
    bool isExpanded(synth::TrackId track) const { return expanded_.count(track.value) > 0; }
    void setExpanded(synth::TrackId track, bool expanded);
    /** Opens or closes the lanes of a track that has takes; false (nothing happens) for one that has none. */
    bool toggle(synth::TrackId track);
    int laneCount(synth::TrackId track) const;
    /** How open the lanes are, 0 to 1 (mid-fold in between). */
    float openness(synth::TrackId track) const { return fold_.openness(track); }

    /** Moves the keyboard focus one lane up (-1) or down (+1), opening the lanes first when they are closed; Up from
     * the first lane goes back to the track's header. False when the track has no takes. */
    bool moveFocus(synth::TrackId track, int direction);
    /** The active lane swipes the bar under the playhead into the composite. */
    bool compBarFromActiveLane();
    /** One swipe: [from, to) now plays lane (set, take) of `track`. One undo step. */
    bool swipe(synth::TrackId track, int setId, int take, double from, double to);
    /** Solos take `take` of set `setId` (it plays alone over its span), or, when it already is, plays the composite
     *  again. One undo step, saved with the project. */
    bool toggleSolo(synth::TrackId track, int setId, int take);
    /** The active lane's S: the same as pressing it. False when no lane has been active. */
    bool soloActiveTake();
    /** Opens Make a sound for `track` out of its first lane's chip, or out of its Takes button while the lanes are
     * folded. False without takes. */
    bool makeSound(synth::TrackId track);
    /** Keeps the composite of the track's newest set: its takes are forgotten, its clips stay. One undo step. */
    bool keepComposite(synth::TrackId track);

    TakeBody* bodyFor(synth::TrackId track, int setId, int take) const;
    TakeHeader* headerFor(synth::TrackId track, int setId, int take) const;
    /** Test seams. */
    void landFoldForTest() { fold_.landForTest(); }
    bool isFolding() const noexcept { return fold_.isFolding(); }

private:
    using Key = std::tuple<std::int64_t, int, int>; // track, set id, take index
    struct Lane {
        std::unique_ptr<TakeHeader> header;
        std::unique_ptr<TakeBody> body;
    };
    struct Bodies : juce::Component {
        Bodies();
        void setOpen(bool open);
        void childrenChanged() override;

    private:
        bool open_ = true;
    };

    std::vector<Key> rowsOf(synth::TrackId track) const;
    double secondsPerBeatNow() const { return secondsPerBeat ? secondsPerBeat() : 0.5; }
    void edit(const std::function<void()>& mutation);
    void makeLane(const Key& key);
    void refreshLane(const Key& key, const synth::Track& track, int trackIndex);
    juce::Component* focusStopOf(const Key& key) const;
    void syncTakesButton(synth::TrackId track);

    TimelineViewState& viewState_;
    juce::Component& headerParent_;
    synth::TimelineDoc* doc_ = nullptr;
    std::unique_ptr<Bodies> bodies_;
    TrackFolderFold fold_;
    std::set<std::int64_t> expanded_;
    std::map<Key, Lane> lanes_;
    Key active_{0, 0, 0};
    bool hasActive_ = false;
};

} // namespace synth::ui
