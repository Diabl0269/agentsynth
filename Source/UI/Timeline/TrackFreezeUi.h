#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/UIAnimation.h"
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

class AppUndoManager;

// TrackFreezeUi (docs/timeline/freeze.md): what the timeline's surfaces share about frozen tracks. The panel owns one;
// the track headers, the clip lane and the mixer read it.
//   - Motion: how frozen each track looks, 0 (live) to 1 (frozen). One 160 ms tween (80 ms under Reduce Motion, none
//     under Animations Off) eases every track that changed in the same edit, so the header's lit chip and the clips'
//     dimming move together and a reversal starts from where the look is. A project load, a new document or a track the
//     tween has not seen lands at once; a freeze that finishes, an unfreeze, an undo and a redo ease.
//   - The lock: a frozen track's clips refuse every gesture (the document refuses the edit itself; this makes the lane
//     not attempt it and say why), once per gesture in the status bar.
namespace synth::ui {

class TrackFreezeUi {
public:
    static constexpr double kFadeMs = 160.0;
    static constexpr double kReducedMs = 80.0;
    static constexpr std::uint32_t kRepeatQuietMs = 1500; // the same refusal is not shown again inside this

    explicit TrackFreezeUi(juce::Component& owner);

    // ---- What the host does (set by MainComponent) ----
    std::function<void(synth::TrackId)> onFreezeRequested;   // starts the render; the track freezes when it ends
    std::function<void(synth::TrackId)> onUnfreezeRequested; // one undo step
    std::function<void(const juce::String&)> onMessage;      // the status bar
    /** Called on every frame of a running fade and when one lands, so the owner repaints what shows the look. */
    std::function<void()> onFrame;

    /** Freezes `track` or, when it is frozen, unfreezes it: what the chip, the menu item and the key do. A track that
     *  cannot freeze (a folder, an Automation track) is left alone. */
    void toggle(const synth::TimelineDoc& doc, synth::TrackId track) const;

    // ---- Motion ----
    /** Makes the tween follow `doc`'s freeze state. Call on every doc change; `undo` tells an undo or redo (which ease)
     *  from a project load (which lands at once). */
    void sync(const synth::TimelineDoc& doc, const AppUndoManager* undo);
    /** How frozen `track` looks: 0 to 1. */
    float amount(synth::TrackId track) const;
    /** The same for a surface that may have no TrackFreezeUi: the doc's own state when `ui` is null or has not seen
     *  the track. */
    static float amountOf(const TrackFreezeUi* ui, const synth::Track& track);
    bool isFading() const noexcept { return driver_.isRunning(); }
    /** Test seams: land a fade in flight; show it `t` (0..1) of the way through. */
    void landForTest() { land(); }
    void forgetRefusalForTest() { lastRefusedAt_ = 0; }
    void stepForTest(float t) { frame(t); }

    // ---- The lock ----
    /** True when `track` is frozen, so an edit of its clips must not be attempted. */
    static bool isTrackFrozenForUi(const synth::TimelineDoc& doc, synth::TrackId track);
    /** True when the clip lives on a frozen track. */
    static bool isClipFrozenForUi(const synth::TimelineDoc& doc, synth::ClipId clip);
    /** The gate every lane gesture asks: true (and the status bar says "Unfreeze <track> to edit it", unless it just
     *  did) when `track` is frozen, so the caller does nothing. `ui` may be null (a lane with no panel): the answer
     *  is the same, with no message. */
    static bool refuseEdit(TrackFreezeUi* ui, const synth::TimelineDoc& doc, synth::TrackId track);
    static bool refuseClipEdit(TrackFreezeUi* ui, const synth::TimelineDoc& doc, synth::ClipId clip);

    /** The right-click menu of a clip on a frozen track: Unfreeze first, then the edits it refuses, greyed. */
    static juce::PopupMenu buildFrozenClipMenu(TrackFreezeUi* ui, const synth::TimelineDoc& doc, synth::TrackId track);

private:
    void noteRefusal(const synth::TimelineDoc& doc, synth::TrackId track);
    void frame(float t);
    void land();

    juce::Component& owner_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    std::map<std::int64_t, float> amounts_;
    std::map<std::int64_t, float> targets_;
    std::map<std::int64_t, float> from_;
    const synth::TimelineDoc* doc_ = nullptr;
    std::int64_t replaceCount_ = 0;
    RestoreWatch restoreWatch_;
    bool watching_ = false;
    synth::TrackId lastRefused_;
    std::uint32_t lastRefusedAt_ = 0;
};

} // namespace synth::ui
