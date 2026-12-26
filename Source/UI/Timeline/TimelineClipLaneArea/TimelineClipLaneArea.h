#pragma once

#include "Timeline/PeaksFile.h"
#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/DrumMachine/DrumLanes.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Library/SoundBrowser/SoundDropAdapter.h"
#include "UI/Timeline/ClipSelectionModel.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/RangeSelectionModel.h"
#include "UI/Timeline/RenderSpan.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineViewState.h"
#include <array>
#include <cmath>
#include <functional>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class AppUndoManager;  // Forward declaration (Source/AppUndoManager.h)
class RecordTapModule; // Forward declaration (Source/Modules/RecordTapModule.h)
class ShortcutManager; // Forward declaration (Source/ShortcutManager/ShortcutManager.h)

namespace synth {
class TransportService; // Forward declaration (Source/Transport/TransportService.h)
struct ClipEdgeRamps;
struct SongTempo;
} // namespace synth

// TimelineClipLaneArea — the clip-lane region of the timeline panel (below the ruler, filling
// TimelinePanelComponent::getLanesBounds() minus the ruler strip), with drag/trim/split/duplicate
// and marquee selection.
//
// Deliberately NOT a TimelineDoc::Listener itself: TimelinePanelComponent is already the doc's one
// listener, and its timelineChanged() routes a refreshFromDoc() call in here. setTimelineDoc()
// only stores the pointer and runs that same refresh once, so constructing this directly against
// a doc (as tests do, with no panel at all) is also fully functional.
//
// Non-owning refs/pointers, same null-safety contract as every other timeline sub-component:
// TimelineViewState&/ClipSelectionModel& are owned by TimelinePanelComponent and shared by
// reference; TimelineDoc*/AppUndoManager*/TransportService* are setters that may be null, and every
// interaction that needs one degrades to "read but don't mutate" rather than crashing.
//
// Positioned as a child directly over the rect TimelinePanelComponent::paint() paints the bar/beat
// grid into — JUCE paints a parent before its children, so clips land above the grid for free;
// playhead_ is added AFTER this component, so it stays topmost. No second place ever paints the
// grid.
//
// Every edit previews locally (a member offset/length, read back in paint() via
// effectiveGeometryFor()) and commits to the doc exactly once on mouseUp, through
// AppUndoManager::recordTimelineChange — so a multi-clip move or Delete is ONE undo step however
// many clips it touches (same contract GraphEditor::deleteSelection()/dragSelectionBy() keep for
// modules). A plain (non-Shift) drag-from-empty becomes a marquee, using the same
// deferred-empty-click trick as GraphEditor.cpp's pendingEmptyCanvasClick.
//
// Waveform painting is driven off assetRef (the MIDI-vs-audio discriminator); a committed clip's peaks are cached by
// assetRef (peaksCache_) and cleared on any doc change. A live take paints a growing strip from RecordTapModule.
//
// Authoring gestures (double-click, file drop) create content; an audio row hands the file out (onAudioFileDropped).
namespace synth::ui {

template <typename T>
class KeyedTween;
using KeyedRectTween = KeyedTween<juce::Rectangle<float>>;
class ClipLaneEnterExit;
class ClipRowShift;
class EdgeScrollTimer;
class SectionLimitHint;
class FadeAmount;
class LiveMidiTakeLayer;
class ClipFadeGainHandles;
class ClipRenderDrop;
class RestoreWatch;
class TrackFreezeUi;
struct ClipColourGlide;
class ClipProcess;
struct TrackChannelLinkSurface;
struct ClipLaneChange;
struct WaveformInk;
class WaveformSampleCache;
enum class WaveformSource : int;

//==============================================================================
// ---- The vertical time grid's THREE-LEVEL colour policy (shared, pure) ----
//
// Cubase's hierarchy: a bar line is unmistakable, a beat line is clearly there, and the current
// snap subdivision is a quiet-but-readable hint. Before this existed each surface picked its own
// alphas independently and the sub-beat level ended up a near-invisible hairline on every dark
// theme — the whole reason it is a shared, testable function rather than three magic numbers at
// three paint sites.
//
// It lives HERE, in the lane header, because the timeline's own vertical grid is painted by
// TimelinePanelComponent::paint() (this component is a transparent child sitting directly over
// that rect — see the class comment above; "no second place ever paints the grid" still holds).
// synth::ui::PianoRollComponent, which owns its own mapping and therefore genuinely does paint its
// own grid, includes this header for the same policy so the two surfaces can never drift.
/** Which level of the time grid a vertical line belongs to, weakest to strongest. Ordered so the
 *  enum's own ordering IS the visual hierarchy — a test can assert monotonicity by walking it. */
enum class GridLineLevel { Subdivision = 0, Beat, Bar };

/** Below this spacing a whole LEVEL of gridlines is dropped rather than drawn as a wall of
 *  touching pixels — Cubase does exactly the same, and the alternative (drawing them anyway) is
 *  strictly worse than no grid at all, because a solid block of subdivision lines swamps the beat
 *  and bar lines it is supposed to sit under. 3 px is the point where two adjacent lines still read
 *  as two lines on a 1x display. */
constexpr double kMinGridLinePixels = 3.0;

/** True when lines `spacingBeats` apart at `pixelsPerBeat` are still readable — the density guard
 *  above. A non-positive or non-finite spacing (Snap::Off has no subdivision at all) never draws. */
inline bool gridLevelIsReadable(double spacingBeats, double pixelsPerBeat) noexcept {
    if (!std::isfinite(spacingBeats) || !std::isfinite(pixelsPerBeat) || spacingBeats <= 0.0)
        return false;
    return spacingBeats * pixelsPerBeat >= kMinGridLinePixels;
}

/** One level's opacity. Monotonic by construction (Bar >= Beat >= Subdivision) and deliberately
 *  well clear of zero at the bottom: the subdivision level is a HINT, not a hairline, and the bug
 *  this replaced was a 0.14 alpha applied to a token that is itself only a shade off the
 *  background. */
inline float gridLineAlphaFor(GridLineLevel level) noexcept {
    switch (level) {
    case GridLineLevel::Subdivision:
        return 0.28f;
    case GridLineLevel::Beat:
        return 0.50f;
    case GridLineLevel::Bar:
        return 0.85f;
    }
    return 0.28f;
}

/** How far a grid line is lifted from its theme token towards the background's contrasting end.
 *  Raising alpha alone cannot fix a dark theme: `border` there is a dark grey a shade or two off
 *  bg0/bg1, so even at alpha 1.0 it is nearly the background. Mixing halfway to the contrasting
 *  extreme (white on a dark theme, black on a light one) is what makes the line a LINE, while
 *  keeping the theme's own hue in it rather than introducing a new token nobody can re-skin. */
constexpr float kGridLineContrastMix = 0.5f;

/** The exact colour a grid line of `level` is drawn in.
 *  @param base       the theme token the surface already uses for its grid (Theme::Colors::border
 *                    on both the piano roll and the lanes) — no new token is introduced.
 *  @param background what that surface fills behind the grid (bg0 on both), consulted only to
 *                    decide which way "more contrast" points. */
inline juce::Colour gridLineColourFor(GridLineLevel level, juce::Colour base, juce::Colour background) noexcept {
    // contrasting(1.0f) is JUCE's "clearly visible against this colour" — black or white.
    return base.interpolatedWith(background.contrasting(1.0f), kGridLineContrastMix).withAlpha(gridLineAlphaFor(level));
}

class TimelineClipLaneArea
    : public juce::Component
    , public juce::FileDragAndDropTarget
    , public SoundDropAdapter
    , public KeyboardContextMenuProvider
    , public juce::TooltipClient {
public:
    TimelineClipLaneArea(TimelineViewState& viewState, ClipSelectionModel& selection);
    ~TimelineClipLaneArea() override;

    void paint(juce::Graphics& g) override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    // Pressing/releasing Alt mid-drag toggles copy <-> move.
    void modifierKeysChanged(const juce::ModifierKeys& mods) override;
    void mouseMove(const juce::MouseEvent& e) override;
    // mouseEnter re-applies the active tool's cursor; mouseExit clears the Split tool's hover
    // preview. See TimelineClipLaneMouse.cpp for why each needs its own hook.
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    // Rebuilds the cached tool cursors for the new theme and re-applies the active one.
    void lookAndFeelChanged() override;
    // Double-clicking a clip opens the piano roll for it (onClipDoubleClicked). Double-clicking
    // empty lane space authors content on the row under the pointer instead (a MIDI clip, an audio
    // file prompt, or nothing on Automation) — see TimelineClipLaneMouse.cpp for the per-kind
    // contract and the loop-locator exception to the one-bar default.
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    // Non-owning callback; may be unset. TimelinePanelComponent wires this to
    // PianoRollComponent::openClip via its own openPianoRoll(ClipId).
    std::function<void(synth::ClipId)> onClipDoubleClicked;

    // "Loop the selection" (the P key — Cubase's locators-to-selection), fired with the selected
    // clips' [min startBeat, max endBeat] span in absolute doc beats. The OWNER points the transport
    // at it (MainComponent: setLoop(start, end, true)); this class holds a TransportService only to
    // read its time signature and must never command it. Non-owning; may be unset, in which case P
    // falls through like any other unhandled key.
    std::function<void(double startBeat, double endBeat)> onLoopRangeRequested;

    // Fired when an in-drag mechanism (edge scroll) moves the shared TimelineViewState; may be unset. The owner
    // repaints the ruler and panel: this component has no reference to the ruler.
    std::function<void()> onViewScrolledByDrag;
    /** Fired at the start of every mouse press on the clip lanes; may be unset. */
    std::function<void()> onPressed;

    // Whether a Move/Resize drag is in flight (follow-playhead must not page under it; Marquee, Draw and Range drag
    // no existing clip, so they do not count).
    const SectionLimitHint& getLimitHint() const noexcept;
    bool isDragInProgress() const noexcept {
        return dragMode_ == DragMode::Move || dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight ||
               dragMode_ == DragMode::Handle;
    }

    // Esc mid-drag (move, edge resize, stretch, marquee, range, draw): abandons the gesture. The document, the
    // preview and the undo history return to what they were before the press, and the release that follows commits
    // nothing. False, with nothing touched, when no drag is in flight.
    bool cancelDrag();

    // ---- Edit tools (synth::ui::EditTool — the Cubase-style tool row) ----

    // THE tool every pointer gesture in the lanes is interpreted through. TimelinePanelComponent
    // owns the one active tool for the whole timeline and pushes it in here; nothing in this class
    // ever changes it by itself. Switching tools cancels whatever gesture/preview is in flight. See
    // TimelineClipLaneEditTools.cpp for which tools are click-only vs. drag-capable and why.
    void setActiveTool(EditTool tool);
    EditTool getActiveTool() const noexcept { return activeTool_; }

    // What a clip edge drag does to the notes (the panel's Sizing field pushes it in). Option held during an
    // edge drag stretches that one drag instead.
    void setClipSizingMode(synth::ClipSizingMode mode) noexcept { clipSizingMode_ = mode; }
    synth::ClipSizingMode getClipSizingMode() const noexcept { return clipSizingMode_; }
    // The live edge drag's outcome for `clip` (the notes the lane paints), or nullopt when no edge drag of it is
    // in flight. The drop commits exactly this.
    std::optional<synth::ClipEdgeResult> resizePreviewFor(const synth::Clip& clip) const;
    // The text drawn on a clip during an edge drag ("75%" while stretching), empty when none (test hook).
    juce::String getSizingReadoutForTest() const { return sizingReadout(); }

    // The clip the Glue tool and "Glue with next" would join `id` into; invalid with nothing after it.
    synth::ClipId findGlueTarget(synth::ClipId id) const;
    // The key the clip uses (its own, else the transport's song key); nullopt when there is none.
    std::optional<synth::MusicalScale> resolvedKeyFor(const synth::Clip& clip) const;

    // The commit half of the inline rename editor, and the headless seam for it. One
    // recordTimelineChange; TimelineDoc::setClipName REJECTS a blank name, so a cleared field
    // keeps the old one instead of erasing it.
    void renameClip(synth::ClipId id, const juce::String& newName);

    // Opens the inline editor over `id`'s name area, pre-filled and selected. Return commits
    // (through renameClip), Escape cancels, and losing focus commits — the same three outcomes
    // every other in-place rename in this app has. A no-op when `id` does not resolve.
    void beginRenameClip(synth::ClipId id);
    // The live editor, or nullptr when no rename is in flight (test hook: a rename is otherwise
    // only observable as pixels).
    juce::TextEditor* getRenameEditorForTest() const noexcept { return renameEditor_.get(); }

    // ---- Range tool (EditTool::Range; see TimelineClipLaneRange.cpp) ----
    // The live time-range selection, owned here; the panel reads it for Copy/Cut.
    const RangeSelectionModel& getRangeSelection() const noexcept { return range_; }
    // A resolved range: covered tracks in row order plus its [startBeat, endBeat) span; on a take lane, that lane.
    struct RangeSpan {
        std::vector<synth::TrackId> tracks;
        double startBeat = 0.0;
        double endBeat = 0.0;
        synth::TakeLaneId lane{};
        std::vector<synth::ClipRow> rows() const;
    };
    // The live range resolved against the doc, or nullopt (no doc, no width, or a corner's track gone).
    std::optional<RangeSpan> getRangeSpan() const;
    // Sets the range directly (absolute beats; the headless seam for the drag). Clears the clip selection.
    void setRange(synth::ClipRow anchorRow, double anchorBeat, synth::TrackId extentTrack, double extentBeat);
    void clearRange();
    bool compRange(); // a range on a take lane becomes what the track plays; false when it did already
    // The same for a range, else for every selected clip of a take lane; empty when neither is on a lane.
    std::optional<bool> compSelection();
    bool compTake(synth::ClipRow lane, double fromBeat, double toBeat);     // one undo step
    bool handleLaneRangeKey(const juce::KeyPress& key, synth::ClipRow row); // the Range tool's keys on a take lane
    // Seconds per beat at the transport's tempo (120 bpm with no transport) — what range edits pass the doc.
    double secondsPerBeat() const;
    synth::SongTempo songTempo() const; // with the tempo map, for an edit that moves through a clip's audio
    // The range verbs the context menu and Delete/Shift+Delete apply.
    enum class RangeChoice { SplitAtEdges, Delete, DeleteCloseGap, MakeSection };
    // Applies one verb as ONE recordTimelineChange. False when there is no range or nothing changed.
    bool applyRangeChoice(RangeChoice choice);
    // Shift+Cmd+J: the shipped binding of "timelineMakeSection" (the fallback when no manager is set).
    static juce::KeyPress sectionKey() {
        return juce::KeyPress('j', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::commandModifier, 0);
    }
    // The union of the range's painted row rects, or an empty rect (test hook).
    juce::Rectangle<int> getRangeRectForTest() const { return rangeRect(); }
    bool isRangeDragActiveForTest() const noexcept { return dragMode_ == DragMode::Range; }

    // ---- Authoring: audio files (double-click an audio row, or drop files on one) ----

    // Fired with (audio track, floor-snapped start beat, the chosen/dropped file) — the OWNER
    // imports it and creates the clip (MainComponent::importAudioFileToClip), because importing
    // needs an AssetManager and the current bundle root, neither of which this class has (same
    // division as onRelinkAudioRequested). Non-owning; may be unset, in which case both gestures
    // are inert.
    std::function<void(synth::ClipRow, double startBeat, juce::File)> onAudioFileDropped;

    // How a double-click on an empty AUDIO row asks for a file. Defaults to a real async
    // juce::FileChooser filtered to the formats a juce::AudioFormatManager can read; a test injects
    // a lambda that calls `onChosen` synchronously with a fixture file (juce::FileChooser, like
    // juce::PopupMenu::showMenuAsync, never runs in a test process). `onChosen` must not be called
    // for a cancelled dialog.
    using AudioFileChooser = std::function<void(std::function<void(const juce::File&)> onChosen)>;
    void setAudioFileChooser(AudioFileChooser chooser) { audioFileChooser_ = std::move(chooser); }

    // Fired with (floor-snapped start beat, the dropped file) when an audio file (from the OS or a dragged Sound) is
    // dropped on the empty space under the last track: the OWNER makes a new audio track holding the clip. Unset: that
    // space takes no drop and shows no hint.
    std::function<void(double startBeat, juce::File)> onAudioFileDroppedBelowTracks;
    std::function<void(std::optional<synth::TrackId>, double startBeat, juce::File)> onMidiFileDropped;
    // A .mid's drop, its parts' places (for the highlight), and the rows they fill from `first` down.
    std::function<std::vector<int>(const juce::File&)> midiFileParts;
    std::vector<synth::TrackId> midiLandingTracks(synth::TrackId first) const;
    // Selects the clips an import or a paste just added; those in `growing` grow in as an undo's returning clips do.
    void showArrivedClips(const std::vector<synth::ClipId>& added, const std::vector<synth::ClipId>& growing);

    // ---- juce::FileDragAndDropTarget: audio and MIDI files from the OS, taken by extension ----
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    // The first droppable file only.
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    bool takesStretchedLoops() const override { return true; }

    // The track row under the cursor highlighted for a file drop, or -1. Test hook.
    int getFileDropRowForTest() const noexcept { return fileDropRow_.track; }
    // Test hooks: whether the new-track strip is lit, and where it is.
    bool isBelowTracksHintForTest() const noexcept { return belowTracksHint_; }
    juce::Rectangle<int> getBelowTracksStripForTest() const { return belowTracksStrip(); }
    // ---- Empty-row hint ----
    // The exact hint line an EMPTY row of this kind paints, so a test pins the text without decoding pixels. Empty for
    // Automation: nothing to author there.
    static juce::String emptyRowHintFor(synth::TrackKind kind);
    // Same, resolved against the doc: the hint row `trackIndex` paints; empty when it has clips or does not exist.
    juce::String getEmptyRowHintForTest(int trackIndex) const;

    // A Stretch edge drop on an AUDIO clip, with its new span; the owner records it. Unset: the clip resizes instead.
    std::function<void(synth::ClipId, double newStartBeat, double newLengthBeats)> onAudioClipStretchRequested;

    // An audio clip's "Relink audio..." and "Convert to melody" menu items, hidden when unset (why callbacks, not
    // choices: TimelineClipLaneEditTools.cpp). Convert gets the clip and whether to snap to key and grid, else as sung.
    std::function<void(synth::ClipId)> onRelinkAudioRequested;
    std::function<void(synth::ClipId, bool snapToKey)> onConvertToMelodyRequested;
    // Fired after "New variation of this part" with the placement now playing it and the toast text to show.
    std::function<void(synth::PlacementId, const juce::String&)> onVariationAdded;
    std::function<void(const juce::String&)> onClipCappedBySection; // a clip trimmed or held at its section's edge
    // The panel's frozen-track state: frozen clips paint dimmed and refuse gestures (TimelineClipLaneFrozen.cpp).
    void setFreezeUi(TrackFreezeUi* ui) { freezeUi_ = ui; }
    TrackFreezeUi* getFreezeUi() const noexcept { return freezeUi_; }
    // Render to audio track (TimelineClipLaneRenderToAudio.cpp): tracks with a mixer channel; unset hides the menu.
    std::function<std::vector<synth::TrackId>(const std::vector<synth::TrackId>&)> renderableTracks;
    // Fired by the menu items and the shortcut with the spans to render; the host refuses or renders them.
    std::function<void(std::vector<RenderSpan>)> onRenderToAudioRequested;
    bool renderSelectionToAudio(); // the shortcut: live range, else selected clips; false when neither
    // "Make a sound" (TimelineClipLaneMakeSound.cpp): menu item and key hand the clip and its screen area up.
    std::function<void(synth::ClipId, juce::Rectangle<int> screenArea)> onMakeSoundRequested;
    bool makeSoundForKey(const juce::KeyPress& key);

    // Panel-scoped Delete/Escape/P. Grabs focus on mouseDown, so pressing Delete right after a
    // click lands here rather than on whichever panel had focus before. Returns false when there
    // is nothing to act on so the key falls through.
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(juce::Component::FocusChangeType) override;
    void focusLost(juce::Component::FocusChangeType) override;
    // ---- Keyboard clip mode (TimelineClipLaneKeyboard.cpp) ----
    // Makes `id` the single selected clip the arrow keys step from; an unresolved id ends the mode.
    void setKeyboardClip(synth::ClipId id);
    // Invalid unless the selection is still exactly the keyboard clip.
    synth::ClipId getKeyboardClip() const;
    // Empty when there is no keyboard clip.
    juce::String getKeyboardClipAccessibilityText() const;
    // Both non-owning; may be unset.
    std::function<void(synth::ClipId)> onKeyboardClipChanged;
    std::function<void(synth::ClipRow)> onReturnToTrackHeaderRequested;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    /** Opens the right-click menu of the selected clip (the first one when several are selected),
     *  anchored at the clip. False when no selected clip has a place on screen. */
    bool showContextMenuForKeyboardFocus() override;

    /** The user's binding for the one rebindable key this component owns: P, loop the selection
     *  ("timelineLoopSelection" — the SAME action id TimelinePanelComponent's own P fallback
     *  resolves, so the two can never end up on different keys). Non-owning and may stay null, in
     *  which case P is the hardcoded default; installed, resolution is strict (an unset binding
     *  means no key), exactly as on PianoRollComponent::setShortcutManager.
     *
     *  Delete/Backspace and Escape stay FIXED and are deliberately absent from the shortcut table —
     *  they are platform conventions every surface in the app answers identically. */
    void setShortcutManager(const ShortcutManager* manager) noexcept { shortcuts_ = manager; }
    const ShortcutManager* getShortcutManager() const noexcept { return shortcuts_; }

    // The selected clips' [min startBeat, max endBeat] span in absolute doc beats, or nullopt when
    // nothing selected resolves to a clip. What P hands to onLoopRangeRequested.
    std::optional<std::pair<double, double>> getSelectedClipSpan() const;

    // Non-owning; may be null. Runs one refresh (see the class comment above) — the same thing
    // TimelinePanelComponent::timelineChanged() calls on every subsequent doc notification.
    void setTimelineDoc(synth::TimelineDoc* doc);
    synth::TimelineDoc* getTimelineDoc() const noexcept { return doc_; }
    // Fired with the start beat after "Make section" (menu or key) made one from the range: the panel opens its name.
    std::function<void(double startBeat)> onSectionMade;

    // Non-owning; may be null (no undo manager -> mutations apply directly, uncommitted to any
    // undo stack — the same degrade-gracefully contract TimelineTrackHeaderComponent::performEdit
    // uses when built without a host).
    void setUndoManager(AppUndoManager* undoManager) noexcept { undoManager_ = undoManager; }
    void setChannelLinkSurface(TrackChannelLinkSurface* link) noexcept; ///< a linked track's mute is its channel's
    juce::Colour drawnClipColour(const synth::Track& track, int trackIndex, const synth::Clip& clip) const;
    AppUndoManager* getUndoManager() const noexcept { return undoManager_; }

    // Non-owning; may be null. Consulted for its current time signature (beatsPerBar, for
    // Snap::Bar) — the same reasoning TimelinePanelComponent::paint()'s grid loop already uses —
    // and, since the double-click-spans-locators preference landed, for the LOOP LOCATORS. Still
    // read-only: this class must never command the transport (see onLoopRangeRequested).
    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }

    /** Non-owning, may be null. Only the double-click-spans-locators preference is read from here,
     *  and it is read AT USE TIME (`mouseDoubleClick`) rather than cached, so flipping it in
     *  Settings takes effect on the next double-click with nothing to re-push — the same
     *  read-at-use-time idiom `timelineLoopSelectionArms` follows in TimelinePanelComponent::
     *  keyPressed. Null (or no user-settings file) means "take the default", which is ON. */
    void setApplicationProperties(juce::ApplicationProperties* props) noexcept { appProperties_ = props; }

    /** The clip span a double-click at `clickedBeat` should author on a MIDI row: the loop-locator
     *  span when the preference is on, the transport has a valid loop range, and `clickedBeat`
     *  lands inside it; otherwise nullopt, meaning "the one-bar default". `clickedBeat` is the RAW
     *  (unsnapped) beat — see TimelineClipLaneMouse.cpp for why. Public and pure so a test can ask
     *  it directly instead of synthesising a double-click. */
    std::optional<std::pair<double, double>> locatorSpanForDoubleClick(double clickedBeat) const;

    // Prunes the selection of any clip id the doc no longer has and repaints. THE refresh seam —
    // called once by setTimelineDoc() and, thereafter, by TimelinePanelComponent::timelineChanged()
    // on every effective doc mutation.
    void refreshFromDoc();
    /** A Drum Kit track's clips draw the kit's shown pads as their rows; set by the panel, which owns the app host. */
    std::function<bool(synth::TrackId, KitRows&)> kitRowsProvider;
    std::function<bool()> kitsExistProvider;
    /** Re-reads every track's kit rows; repaints when they changed (a pad switched on or off on the card). */
    void refreshKitRows();
    // ---- Waveform peaks (committed clips) ----

    // May be unset (no waveform is drawn). Installing one invalidates the cache.
    void setPeaksResolver(std::function<juce::File(const juce::String& assetRef)> resolver);

    // Drops every cached file read and repaints (refreshFromDoc() does too); for a file changed under its ref.
    void invalidatePeaksCache();

    // Asset ref -> the file's header sample rate (0 = unknown); see TimelineClipLaneArea.cpp.
    void setAssetSampleRateResolver(std::function<double(const juce::String& assetRef)> resolver);
    void setAssetSecondsResolver(std::function<double(const juce::String&)> resolver);
    synth::ClipEdgeRamps clipEdgeRamps(const synth::Track& track, const synth::Clip& clip);

    void setAssetSamplesResolver(
        std::function<bool(const juce::String&, std::int64_t, int, juce::AudioBuffer<float>&)> resolver);
    WaveformSource getLastWaveformSourceForTest() const noexcept { return lastWaveformSource_; }
    // ---- Missing-asset placeholder ----

    // May be unset (every non-empty assetRef then resolves). Installing one invalidates the caches.
    void setAssetExistsResolver(std::function<bool(const juce::String& assetRef)> resolver);

    // ---- The live-recording strip ----

    // One in-flight audio take (`active == false`: nothing recording); peaks come from `copyPeaks`, else `tap`.
    struct LiveRecordingInfo {
        bool active = false;
        synth::TrackId track;     // the armed track the strip paints on
        synth::TakeLaneId lane;   // the take lane recorded into, where the strip paints then
        double punchBeat = 0.0;   // the strip's fixed left edge
        double currentBeat = 0.0; // the strip's growing right edge — the transport's current position
        const RecordTapModule* tap = nullptr;
        std::function<void(std::vector<std::pair<float, float>>&, std::vector<float>&)> copyPeaks; // peaks, then rms
        int numChannels = 2; // channels per peak bucket in the source
    };

    // THE 10 Hz update for every in-flight audio take, one strip each; call every tick (an empty list clears them).
    void updateLiveRecordings(const std::vector<LiveRecordingInfo>& takes);
    // One take (or none): a one-entry updateLiveRecordings().
    void updateLiveRecording(const LiveRecordingInfo& info);

    // Test hook: how many times updateLiveRecording() actually issued a repaint (not merely was called).
    int getLiveStripRepaintCountForTest() const noexcept { return liveStripRepaintCount_; }
    int getClipsPaintedForTest() const noexcept { return clipsPainted_; } // clips drawn since construction
    LiveMidiTakeLayer& getLiveMidiTakes();                                // a recording MIDI take
    /** Tests/test mode: "none", "summary" or "columns" - the waveform `id` is drawn with right now. */
    juce::String getWaveformShapeForTest(synth::ClipId id);

    /** Test-mode: adds the hidden `timelineClipPitches` child that reports every clip's note pitches (see the unit). */
    void addTestModeProbe();

    // ---- Context-menu hook ("showMenuAsync doesn't run headless" idiom) ----
    // Every tool action is ALSO a menu item; see TimelineClipLaneEditTools.cpp for why Rename is
    // the one entry applyClipContextChoice treats as a no-op (its commit path is renameClip()).
    enum class ClipContextChoice {
        SplitAtPointer,
        Duplicate,
        Delete,
        ToggleMute,
        GlueWithNext,
        Rename,
        DuplicateLinked,
        MakeUnique,
        FitToKey,
        FitSelectionToKey, // every selected clip to its own key; the clicked clip alone when it is not in a selection
        NewVariationOfPart // the clip's track becomes its own in a new variation of the section the clip is in
    };

    // The clip's context menu exactly as a right-click at `localPos` would show it (empty with no clip).
    juce::PopupMenu buildClipContextMenu(synth::ClipId id, juce::Point<int> localPos);
    // The clips a clip-menu action on `clicked` covers: the whole selection when `clicked` is one of two or more
    // selected clips, else just `clicked`.
    std::vector<synth::ClipId> clipsForMenuAction(synth::ClipId clicked) const;
    // The Range tool's right-click menu; empty without a range.
    juce::PopupMenu buildRangeContextMenu();
    std::vector<RenderSpan> renderSpansForRange() const;
    std::vector<RenderSpan> renderSpansForClips(synth::ClipId clicked) const;
    std::vector<synth::TrackId> renderableTracksIn(const std::vector<RenderSpan>& spans) const;
    void addRenderToAudioItem(juce::PopupMenu& menu, const std::vector<RenderSpan>& spans);
    bool matchesRenderToAudioKey(const juce::KeyPress& key) const;
    // Linked copies of the selected MIDI clips, tiled after the selection as one undo step; false if none.
    bool duplicateLinkedSelection();
    // The section a clip belongs to when that section plays more than once (the clip then draws the link mark).
    struct SectionFollow {
        juce::String name;
        int plays = 0;    // placements that share this track's music; 0: the clip follows nothing
        bool own = false; // the track belongs to the placement's variation (`letter`), not to every placement
        int letter = 0;
    };
    SectionFollow sectionFollowOf(const synth::Clip& clip) const;
    // "Follows Verse (plays 3 times). ..." or, for an owned track, "Belongs to Verse B (plays 2 times). ...".
    static juce::String sectionFollowTooltip(const SectionFollow& follow);
    // Names the link mark under the pointer; empty anywhere else.
    juce::String getTooltip() override;
    juce::String linkTooltipAt(juce::Point<int> localPos) const;
    // Where a linked clip painted at `clipRect` draws its link mark (empty when too narrow for one).
    static juce::Rectangle<int> linkMarkBounds(juce::Rectangle<int> clipRect);

    // Applies one context-menu choice in one undo step. `pointerBeat` is in absolute (doc) beats, UNSNAPPED: the
    // split case snaps it itself.
    void applyClipContextChoice(synth::ClipId id, ClipContextChoice choice, double pointerBeat);
    void glueClips(synth::ClipId id, synth::ClipId target); // exactly these two, in one undo step
    void addVariationOfPart(synth::ClipId id);

    // ---- Pure geometry (no doc, no component state) — what GeometryMapsBeatsAndRows tests ----
    // The clip rect for a known view state / track row / beat span. `rowHeight` is passed in
    // rather than read from a theme so this stays callable with no LookAndFeel installed at all.
    // Uniform-rows convenience wrapper over the layout overload below.
    static juce::Rectangle<int> computeClipRect(const TimelineViewState& viewState, int trackIndex, double startBeat,
                                                double lengthBeats, int rowHeight);
    static juce::Rectangle<int> computeClipRect(const TimelineViewState& viewState, const TimelineRowLayout& layout,
                                                RowRef row, double startBeat, double lengthBeats);

    // ---- Waveform bucket geometry — pure, no doc/component/LookAndFeel state ----
    // A half-open [firstBucket, firstBucket + bucketCount) range into `peaks.buckets` (bucket
    // INDICES, not raw pair indices — multiply by peaks.numChannels to reach a `buckets[]` slot).
    // Both fields are 0 when nothing in `peaks` overlaps the clip's span at all.
    struct BucketRange {
        int firstBucket = 0;
        int bucketCount = 0;
    };

    // Which buckets of `peaks` cover this clip's visible span, given where inside the asset it
    // starts reading (`sourceStartSeconds`, seconds) and the beats<->seconds conversion (`bpm`).
    // `sampleRate` is the fallback source rate, used when `peaks.sampleRate` is 0. Clamped to
    // `[0, totalBuckets]` — a clip past the end of the peaks data (or no buckets at all) returns a
    // zero-length range rather than an out-of-bounds one.
    static BucketRange bucketRangeForClip(const synth::PeaksFile::Data& peaks, double lengthBeats,
                                          double sourceStartSeconds, double bpm, double sampleRate);

    int getRowHeight() const; // the clip-row height this instance lays out at (themed, with a headless fallback)
    // THE row geometry for the current doc, theme and zoom (the panel's header column reads it too).
    TimelineRowLayout getRowLayout() const;
    // Extra height under each track's clip row (by track index); empty = uniform rows.
    void setTrackExtraHeights(std::vector<int> extraHeights);
    // Per-track clip-row height (by track index, px); 0 or missing = getRowHeight(); negative = hidden.
    void setTrackRowHeightOverrides(std::vector<int> rowHeights);
    // How open each track's rows are, 1 = fully shown to 0 = hidden: a folder collapsing or opening over its members.
    void setTrackFoldFactors(std::vector<float> factors);
    // A track's height scale shown mid-drag in place of its saved Track::heightScale.
    void setTrackHeightPreview(synth::TrackId track, double scale);
    void clearTrackHeightPreview();
    // The heights of each track's open take lane rows (by track index, top first, the empty row last). They lie in
    // the track's extra height, which must hold them.
    void setTakeLaneHeights(std::vector<std::vector<LaneSlot>> heights);
    // False over a track's automation lanes and over the Automation track's section row.
    bool hitTest(int x, int y) override;

    void setRowsMovingByKey(bool on); // on around a move-key edit: its clips glide with their rows
    // The live rect for a clip id from its CURRENT doc geometry (never a mid-drag preview): where a test aims a mouse
    // event. Empty if the id does not resolve (doc null, or no such clip).
    juce::Rectangle<int> getClipRect(synth::ClipId id) const;

    bool isMarqueeActiveForTest() const noexcept { return dragMode_ == DragMode::Marquee; }

    // ---- Tool-gesture test hooks (preview state is otherwise only observable as pixels) ----

    // The Split tool's hovered clip and SNAPPED beat; the pair is the repaint gate (requestToolPreviewRepaint).
    struct SplitPreview {
        synth::ClipId clip;
        double beat = 0.0;
    };
    std::optional<SplitPreview> getSplitPreviewForTest() const;
    // The Draw tool's ghost rect while a drag is in flight, or an empty rect.
    juce::Rectangle<int> getDrawGhostRectForTest() const;
    // Whether the in-flight move drag is an Alt copy-drag rather than a plain move.
    bool isCopyDragForTest() const noexcept { return dragMode_ == DragMode::Move && copyDrag_; }
    // The rects the copy-drag ghosts occupy now, in dragClips_ order; empty unless a copy-drag is in flight.
    std::vector<juce::Rectangle<int>> getDragGhostRectsForTest() const;
    // How firmly the copy ghosts are drawn now, 0 to 1.
    float getCopyGhostFadeForTest() const noexcept;
    // The (startBeat, lengthBeats) a clip PAINTS at this instant (a drag's preview); nullopt: no such id.
    std::optional<std::pair<double, double>> getEffectiveGeometryForTest(synth::ClipId id) const;
    // Where a clip is drawn right now (trails its place while a restore or snapped drag step glides).
    juce::Rectangle<int> getDrawnClipRectForTest(synth::ClipId id) const;
    /** Tests: the x the clip's `index`th note is drawn at right now (its start edge), gliding included. */
    double getDrawnNoteXForTest(synth::ClipId id, int index) const;
    KeyedRectTween& getClipGlideForTest() noexcept { return *clipGlide_; }
    ClipFadeGainHandles& getHandlesForTest() noexcept { return *handles_; }
    ClipProcess& clipProcess() noexcept { return *process_; } // Reverse and Normalize
    // The audio clip editor draws its clip large with the lane's painter and caches; false when no waveform resolves.
    bool paintWaveformFor(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect, juce::Colour onLane);
    ClipLaneEnterExit& getEnterExitForTest() noexcept { return *enterExit_; }
    /** Tests: the clip body colours' undo glide (ClipColourGlide.h). */
    ClipColourGlide& getColourGlideForTest() noexcept { return *clipColours_; }
    // The track-row offset the in-flight move/copy drag would apply; 0 when any clip's drop is illegal.
    int getPreviewRowDeltaForTest() const noexcept { return previewRowDelta_; }
    const ClipRenderDrop& getRenderDropForTest() const noexcept { return *renderDrop_; }

protected:
    // THE paint-count seam for the tool previews (the Split tool's hover line and the Draw tool's
    // ghost) — a test subclasses this and counts. Every repaint a preview costs goes through it and
    // nowhere else. See TimelineClipLaneEditTools.cpp for the state-change gate that keeps pointer
    // movement inside one snap cell from repainting anything.
    virtual void requestToolPreviewRepaint(juce::Rectangle<int> region);

    // Opens a clip's right-click menu. The default implementation shows a real juce::PopupMenu via
    // showMenuAsync. Protected virtual so a headless test can override it — see
    // TimelineClipLaneEditTools.cpp for why a real menu must never be reached from a test.
    virtual void showClipContextMenu(synth::ClipId id, juce::Point<int> localPos);
    // The range's right-click menu; protected virtual for the same headless reason.
    virtual void showRangeContextMenu(juce::Point<int> localPos);

    // ---- Edge auto-scroll (see EdgeAutoScroll.h) ----
    // One tick of the edge scroll (edgeScroll_), run only while a Move/Resize drag's pointer sits in an edge zone;
    // virtual so a test can stand in for it (TimelineClipLaneMouse.cpp has the arming).
    virtual void autoScrollTick();

public:
    // Test seam: drives one edge-scroll frame (and its autoScrollTick()) without the display (see the timer's own
    // comment for why the callback can't be exercised at wall-clock speed in a headless test run).
    void tickAutoScrollForTest();
    // Whether the edge-scroll timer is currently armed — the gating half of the timer contract a
    // test pins (started only inside the zone with a drag live, stopped the instant either isn't
    // true anymore).
    bool isAutoScrollTimerRunningForTest() const noexcept;

private:
    enum class DragMode { None, Move, ResizeLeft, ResizeRight, Marquee, Draw, Range, Handle };
    friend class ClipFadeGainHandles;
    friend class ClipProcess;
    friend class ClipRenderDrop;
    friend class LiveMidiTakeLayer;

    synth::ClipSizingMode dragSizingMode() const noexcept;
    juce::String sizingReadout() const;
    std::optional<std::pair<double, double>> audioStretchDrop() const;
    void paintSizingReadout(juce::Graphics& g, juce::Rectangle<int> clipRect) const;

    struct ClipHit {
        synth::ClipId id;
        juce::Rectangle<int> rect;
        enum class Zone { Body, LeftEdge, RightEdge } zone = Zone::Body;
    };

    struct Geometry {
        double start = 0.0;
        double length = 0.0;
    };

    using DragOrigin = ClipDragOrigin;
    std::vector<ClipRowView> clipRows(const TimelineRowLayout& layout) const; // empty with no doc

    std::optional<ClipHit> hitTestClip(juce::Point<int> pos) const;
    std::vector<std::pair<synth::ClipId, juce::Rectangle<int>>> collectClipRects() const;
    void glideRestoredClips();
    void selectReturnedClips(const std::vector<synth::ClipId>& returned);
    void paintClipGhosts(juce::Graphics& g, const TimelineRowLayout& layout);
    juce::Rectangle<int> drawnClipRect(synth::ClipId id, juce::Rectangle<int> resting) const;
    // The x a note's resting `restingX` is drawn at while the clip glides from its old place (RestoreGlide.cpp).
    double glidedNoteX(synth::ClipId id, double restingX, juce::Rectangle<int> restingRect) const;
    Geometry effectiveGeometryFor(const synth::Clip& clip) const;
    // The row a clip PAINTS in right now: its own, except while a plain move drag previews a cross-track drop.
    RowRef effectiveRowFor(synth::ClipId id, RowRef row, const TimelineRowLayout& layout) const;
    double currentBeatsPerBar() const;
    double snappedBeatAt(double rawBeat) const;
    // The snap grid line at or AFTER `rawBeat` — floorSnappedBeatAt's mirror.
    double ceilSnappedBeatAt(double rawBeat) const;
    // The smallest length the Draw tool will create: one snap division, or kMinClipLengthBeats
    // when the grid is off.
    double minDrawLengthBeats() const;
    // The snap grid line at or BEFORE `rawBeat` (never after it), clamped to >= 0. Snap::Off
    // passes the raw beat through.
    double floorSnappedBeatAt(double rawBeat) const;

    // The clip row (a track's, or an open take lane) `pos.y` falls on; nullopt below the last row or with no doc.
    std::optional<ClipRowView> rowAt(juce::Point<int> pos) const;
    // The row's full-width rect (the same y/height computeClipRect gives that row).
    juce::Rectangle<int> rowBounds(const TimelineRowLayout& layout, RowRef row) const;

    // ---- Authoring (double-click on empty lane space) ----
    // A clip on `track` at `startBeat`, as ONE recordTimelineChange, selected, then
    // onClipDoubleClicked. `lengthOverride` unset (the Draw tool and every other caller) means the
    // one-bar default; see locatorSpanForDoubleClick for who passes something else.
    void createMidiClipAt(synth::TrackId track, double startBeat, std::optional<double> lengthOverride = std::nullopt);
    // Asks audioFileChooser_ for a file and reports it through onAudioFileDropped.
    void requestAudioFileFor(synth::ClipRow row, double startBeat);
    // The real async chooser audioFileChooser_ defaults to (see setAudioFileChooser).
    void launchAudioFileChooser(std::function<void(const juce::File&)> onChosen);
    bool isReadableAudioFile(const juce::File& file) const;
    juce::File firstDroppableFileIn(const juce::StringArray& files) const;
    // The row `x, y` would drop onto, or -1.
    RowRef dropRowFor(const juce::StringArray& files, int x, int y) const;
    void setFileDropRows(RowRef row, std::vector<RowRef> others);
    const std::vector<int>& partsOfDraggedMidi(const juce::File& file);

    // ---- Tool gestures (everything below is inert while EditTool::Select is active) ----
    // One press with a non-Select tool. Split/Glue/Erase/Mute act immediately on press; Draw
    // anchors a drag. See TimelineClipLaneEditTools.cpp for why the click tools route straight
    // into applyClipContextChoice.
    void handleToolMouseDown(const juce::MouseEvent& e);
    // Draw: press anchors on the floor-snapped beat of a Midi row (other kinds are inert), drag
    // grows the ghost, release creates the clip.
    void beginDrawGesture(const juce::MouseEvent& e);
    void updateDrawGesture(const juce::MouseEvent& e);
    void commitDrawGesture();
    // Both preview writers repaint only the union of the old and new preview regions — see
    // requestToolPreviewRepaint.
    void updateSplitPreview(juce::Point<int> pos);
    void clearToolPreviews();
    // The rect a split line at (clip, beat) occupies.
    juce::Rectangle<int> splitPreviewBounds(synth::ClipId clip, double beat) const;
    void paintSplitPreview(juce::Graphics& g);
    // The ghosted destinations of a copy-drag (originals stay put — see effectiveGeometryFor/effectiveRowFor).
    void paintDragGhosts(juce::Graphics& g);
    // ONE dragged clip's ghost rect — the geometry source shared with getDragGhostRectsForTest().
    juce::Rectangle<int> dragGhostRectFor(const TimelineRowLayout& layout, const DragOrigin& origin) const;
    void paintDrawGhost(juce::Graphics& g);

    // ---- Range tool gesture + painting ----
    // Press: a fresh range at the pointer, or (Shift, range live) an extension of the current one.
    void beginRangeGesture(const juce::MouseEvent& e);
    void updateRangeGesture(juce::Point<int> pos);
    void endRangeGesture();
    // The (track, snapped beat) under `pos`, rows clamped into the doc's; nullopt with no doc/rows.
    std::optional<std::pair<synth::ClipRow, double>> rangePointAt(juce::Point<int> pos) const;
    juce::Rectangle<int> rangeRect() const;
    std::vector<RowRef> rangeRows() const;
    void paintRange(juce::Graphics& g);

    // ---- Tool cursors (built once per theme — never per mouse move) ----
    void rebuildToolCursors();
    void applyToolCursor();
    /** Grab (copy while Alt-copying) cursor once a Move drag has actually moved the clips. */
    void updateMoveCursor();
    // Option pressed or released mid-drag: switches a Move drag between copy and move (DragGlide.cpp).
    void setCopyDrag(bool copy);
    // Where each clip a drag shows moving rests now.
    std::map<std::int64_t, juce::Rectangle<float>> dragRestRects() const;

    // ---- Inline rename ----
    // Tears the editor down and, when `commit`, pushes its text through renameClip().
    void finishRename(bool commit);
    // ---- Keyboard clip mode ----
    bool handleKeyboardClipKey(const juce::KeyPress& key);
    bool returnToTrackHeader(synth::ClipId id); // false when `id` names no clip
    bool matchesClipAction(const juce::KeyPress& key, const juce::String& actionId,
                           const juce::KeyPress& fallback) const;
    synth::ClipId keyboardVerbTarget() const;
    void moveKeyboardClipByStep(synth::ClipId id, int direction);
    void moveSelectionByRow(int step);
    std::vector<const std::vector<synth::Clip>*> openRows() const;
    double keyboardGridStepBeats() const;
    void publishKeyboardClip();
    void scrollClipIntoView(const synth::Clip& clip);
    void paintKeyboardClipRing(juce::Graphics& g);
    void refreshKeyboardClip();

    void beginMarquee(juce::Point<int> anchor, bool additive);
    void updateMarquee(juce::Point<int> current);
    void endMarquee();

    void paintRow(juce::Graphics& g, const ClipRowView& row, const TimelineRowLayout& layout);
    void paintClip(juce::Graphics& g, const synth::Clip& clip, const ClipRowView& row, const TimelineRowLayout& layout);
    void paintLitSpans(juce::Graphics& g, const synth::Clip& clip, const ClipRowView& row, juce::Rectangle<float> body,
                       juce::Rectangle<int> rect, juce::Colour fill);
    void paintMarquee(juce::Graphics& g);
    void paintLinkMark(juce::Graphics& g, juce::Rectangle<int> clipRect, bool dimmed) const;

    // Paints a committed audio clip's waveform in `rect`, inked for `onLane` (or in `ink`); no-op if unresolved.
    void paintWaveform(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect, juce::Colour onLane,
                       const WaveformInk* ink = nullptr);
    static void paintWaveformColumns(juce::Graphics& g, juce::Rectangle<int> rect,
                                     const std::vector<std::pair<float, float>>& buckets, const std::vector<float>& rms,
                                     int numChannels, int firstBucket, int bucketCount, const WaveformInk& ink);
    bool paintWaveformFromSamples(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect,
                                  const synth::PeaksFile::Data& data, double bpm, double transportRate,
                                  const WaveformInk& ink);
    // What paintWaveform draws for a clip `width` px wide (see waveformShapeFor / getWaveformShapeForTest).
    enum class WaveformShape { None, Summary, Columns };
    WaveformShape waveformShapeFor(const synth::Clip& clip, int width);
    static void paintWaveformSummary(juce::Graphics& g, juce::Rectangle<int> rect, const synth::PeaksFile::Data& data,
                                     int firstBucket, int bucketCount);
    // Cache lookup/lazy-load for one assetRef; nullptr if empty, unresolvable or unreadable (misses are cached too;
    // only invalidatePeaksCache()/refreshFromDoc() forget).
    const synth::PeaksFile::Data* findPeaksData(const juce::String& assetRef);
    // Cache lookup/lazy-resolve for one assetRef's existence; no resolver -> true (see setAssetExistsResolver).
    bool assetExists(const juce::String& assetRef);
    // Hatch + dimmed fill for a clip whose assetRef does not resolve, plus a "missing: <name>" label if wide enough.
    void paintMissingAssetPlaceholder(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect);
    struct LiveStrip {
        LiveRecordingInfo info;
        std::vector<std::pair<float, float>> peaks;
        std::vector<float> rms;
        juce::Rectangle<int> rect;
    };
    void paintLiveRecordingStrip(juce::Graphics& g, const LiveStrip& strip);
    // The dim hint line for a row with no clips (see emptyRowHintFor); skipped when too small to read.
    void paintEmptyRowHint(juce::Graphics& g, const ClipRowView& row, juce::Rectangle<int> bounds);
    // The accent wash marking the audio row an OS file drop would land on.
    void paintFileDropHighlight(juce::Graphics& g, juce::Rectangle<int> bounds);
    // The faint outline of an audio row that would take the Sound being dragged.
    void paintSoundDropOutline(juce::Graphics& g, juce::Rectangle<int> bounds);
    // The new-track strip under the last track: faint while a Sound is dragged, full while a drop would land.
    void paintBelowTracksStrip(juce::Graphics& g);
    juce::Rectangle<int> belowTracksStrip() const;
    bool isBelowTracks(juce::Point<int> pos) const;
    void setBelowTracksHint(bool on, bool midi);
    // The backdrops of the rows that are not clip rows: a track's automation lanes, the Automation
    // track's section row.
    void paintAutomationRows(juce::Graphics& g, const TimelineRowLayout& layout);

    TimelineViewState& viewState_;
    std::map<std::int64_t, ClipPlace> clipPlaces_;
    std::map<std::int64_t, juce::Rectangle<float>> dropShown_; // a drop's clips and copies as its drag drew them
    using NoteStartsById = std::map<std::int64_t, std::vector<synth::ClipNoteStart>>;
    void glideChangedClips(const ClipLaneChange& change, const std::map<std::int64_t, ClipPlace>& now,
                           const NoteStartsById& noteStartsNow);
    void glideFolderPreviews(const ClipRowShift& rows, double glideMs);
    // The notes' relative starts at the same sync, and how a restore's glide moves each clip's notes (ClipNoteGlide).
    std::map<std::int64_t, std::vector<synth::ClipNoteStart>> clipNoteStarts_;
    std::map<std::int64_t, synth::ClipNoteGlide> noteGlide_;
    std::unique_ptr<KeyedRectTween> clipGlide_;
    std::unique_ptr<ClipLaneEnterExit> enterExit_; // clips a section edit, stamp or restore brings or takes away
    std::unique_ptr<RestoreWatch> restoreWatch_;
    std::unique_ptr<ClipColourGlide> clipColours_; // clip body colours by clip id: restore and mute
    std::unique_ptr<ClipProcess> process_;
    const AppUndoManager* watchedUndo_ = nullptr;
    // Screen area the real clip menu opens at while showContextMenuForKeyboardFocus() runs; empty = at the mouse.
    std::optional<juce::Rectangle<int>> keyboardMenuAnchor_;
    ClipSelectionModel& selection_;
    std::unique_ptr<juce::Component> testModeProbe_; // reports the clips' pitches to test mode; no size, no input
    synth::TimelineDoc* doc_ = nullptr;
    std::vector<int> trackExtraHeights_;                 // see setTrackExtraHeights
    std::vector<std::vector<LaneSlot>> takeLaneHeights_; // see setTakeLaneHeights
    std::vector<int> trackRowHeightOverrides_;           // see setTrackRowHeightOverrides
    std::vector<float> trackFoldFactors_;                // see setTrackFoldFactors
    TrackFreezeUi* freezeUi_ = nullptr;                  // see setFreezeUi; null for a lane with no panel
    synth::TrackId heightPreviewTrack_;
    double heightPreviewScale_ = 1.0;
    AppUndoManager* undoManager_ = nullptr;
    synth::TransportService* transport_ = nullptr;
    // Non-owning, may stay null (see setApplicationProperties). Read at use time, never cached.
    struct NoteRows {
        std::vector<int> pitches; // empty: not a Drum Kit track
        int rowOf(int pitch) const;
    };
    NoteRows noteRowsFor(const synth::Track& track, const synth::Clip& clip) const;
    std::vector<std::pair<synth::TrackId, KitRows>> kitRows_; // the Drum Kit tracks only
    juce::ApplicationProperties* appProperties_ = nullptr;
    // Non-owning, may stay null (see setShortcutManager). const — this component only reads.
    const ShortcutManager* shortcuts_ = nullptr;

    DragMode dragMode_ = DragMode::None;
    synth::ClipId activeClip_;
    juce::Point<int> mouseDownPos_;
    // The beat under the pointer at mouseDown; every drag delta is computed from this, not from a pixel offset
    // (see updateDragPreviewFromLastPointer).
    double mouseDownBeat_ = 0.0;
    // The last pointer position mouseDrag() saw (local): what an auto-scroll tick, which has no MouseEvent,
    // re-derives the drag preview from.
    juce::Point<int> lastDragPointer_;
    std::unique_ptr<EdgeScrollTimer> edgeScroll_; // the edge scroll's clock and the drag's edge intent

    // Re-runs the Move/Resize preview maths mouseDrag() runs, from `lastDragPointer_` (what an auto-scroll tick and a
    // pointer move share), easing the drawn clips onto each new snapped step.
    void updateDragPreviewFromLastPointer();
    void stepDragPreview();
    void refreshLimitHint();
    std::unique_ptr<SectionLimitHint> limitHint_;
    // Arms/disarms the edge-scroll timer for the CURRENT lastDragPointer_/dragMode_. Called after
    // every mouseDrag update and once from mouseUp.
    void updateAutoScrollArming();

    // Deferred-deselect (see class comment): a plain press on empty space that never drags clears on mouseUp.
    bool pendingEmptyClick_ = false;

    // ---- Move preview (one or many clips, one shared snapped delta) ----
    std::vector<DragOrigin> dragClips_;
    double previewDeltaBeats_ = 0.0;
    // The selection's shared row offset, 0 unless EVERY dragged clip's destination row accepts its payload.
    int previewRowDelta_ = 0;
    // Alt held NOW (re-read every drag event) — see mouseDown (TimelineClipLaneMouse.cpp) for the copy-drag contract.
    bool copyDrag_ = false;
    std::unique_ptr<FadeAmount> copyGhostFade_;    // the copy ghosts' fade
    std::unique_ptr<ClipRenderDrop> renderDrop_;   // a MIDI drag over an audio track renders there
    std::unique_ptr<ClipFadeGainHandles> handles_; // an audio clip's fade and gain handles
    std::unique_ptr<juce::Component> liveMidi_;    // the LiveMidiTakeLayer, created at first use

    // ---- Edit tool ----
    EditTool activeTool_ = EditTool::Select;
    // One cached cursor per tool, rebuilt only on a theme change (see rebuildToolCursors) — building one
    // renders an icon into an Image, which is far too much work for a mouse-move.
    std::array<juce::MouseCursor, kAllEditTools.size()> toolCursors_;
    bool toolCursorsBuilt_ = false;

    // ---- Range tool (see TimelineClipLaneRange.cpp) ----
    RangeSelectionModel range_;
    RangeSelectionModel rangeBeforeGesture_; // what a cancelled range drag puts back
    void cancelRangeGesture();

    // ---- Split tool hover preview (the (clip, snapped beat) pair IS the repaint gate) ----
    synth::ClipId splitPreviewClip_;
    double splitPreviewBeat_ = 0.0;

    // ---- Draw tool gesture ----
    synth::TrackId drawTrack_;
    int drawRow_ = -1;
    double drawAnchorBeat_ = 0.0;
    double drawEndBeat_ = 0.0;
    bool drawDragged_ = false;
    void cancelDrawGesture();

    // ---- Keyboard clip mode ----
    synth::ClipId keyboardClip_, lostKeyboardClip_; // the latter: the keyboard clip a delete took
    juce::String announcedKeyboardText_;

    // ---- Inline rename ----
    std::unique_ptr<juce::TextEditor> renameEditor_;
    synth::ClipId renamingClip_;

    // ---- Resize preview (always the single grabbed clip, even inside a wider selection) ----
    double resizeOriginalStart_ = 0.0;
    double resizeOriginalLength_ = 0.0;
    bool resizeHeldBySection_ = false; // an edge drag is held at its section placement's edge
    double previewStart_ = 0.0;        // left-edge trim only (end stays fixed)
    double previewLength_ = 0.0;       // both edges
    synth::ClipSizingMode clipSizingMode_ = synth::ClipSizingMode::Trim;
    bool stretchOnce_ = false; // Option held during this edge drag

    // ---- Marquee ----
    juce::Point<int> marqueeAnchor_;
    juce::Rectangle<int> marqueeRect_;
    bool marqueeAdditive_ = false;
    std::vector<synth::ClipId> marqueeBaseSelection_;

    // ---- Waveform peaks cache ----
    std::function<juce::File(const juce::String& assetRef)> peaksResolver_;
    std::map<juce::String, synth::PeaksFile::Data> peaksCache_;
    std::function<double(const juce::String& assetRef)> assetSampleRateResolver_;

    std::unique_ptr<WaveformSampleCache> sampleCache_; // cleared with the peaks cache
    WaveformSource lastWaveformSource_{};
    // ---- Asset-existence cache (see setAssetExistsResolver) ----
    std::function<bool(const juce::String& assetRef)> assetExistsResolver_;
    std::map<juce::String, bool> assetExistsCache_;
    double assetSeconds(const juce::String& assetRef); // cached like assetExistsCache_
    std::function<double(const juce::String&)> assetSecondsResolver_;
    std::map<juce::String, double> assetSecondsCache_;
    std::map<std::int64_t, int> linkGroupSizes_; // rebuilt at the top of every paint()

    // ---- The live-recording strip ----
    std::vector<LiveStrip> liveStrips_;
    int liveStripRepaintCount_ = 0;
    int clipsPainted_ = 0;

    // ---- Authoring / file drop ----
    // Registered with the basic formats once, in the constructor: it answers "can this extension be
    // read" for a drag and supplies the chooser's filter. Never used to open a file.
    juce::AudioFormatManager audioFormats_;
    AudioFileChooser audioFileChooser_;
    std::unique_ptr<juce::FileChooser> fileChooser_; // kept alive for the duration of launchAsync
    RowRef fileDropRow_;                             // invalid = nothing highlighted
    std::vector<RowRef> fileDropOtherRows_;          // further rows a multi-part .mid would fill
    juce::File draggedMidi_;                         // the dragged .mid, read once per drag
    std::vector<int> draggedMidiParts_;
    bool belowTracksHint_ = false, belowTracksMidi_ = false; // a drop would make a new (MIDI) track

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineClipLaneArea)
};

} // namespace synth::ui
