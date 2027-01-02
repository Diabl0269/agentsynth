#pragma once

#include "Music/MusicalScale.h"
#include "PianoRollTypes.h"
#include "Timeline/ClipKey.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/PianoRoll/NoteColour.h"
#include "UI/PianoRoll/NoteSelectionModel.h"
#include "UI/PianoRoll/ScaleAssistPanel.h"
#include "UI/PianoRoll/VelocityLane/VelocityLaneSlide.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/FollowPlayhead.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include "UI/Timeline/TimelineViewState.h"
#include <array>
#include <cmath>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace synth::ui {
struct GrooveState;
}
class AppUndoManager;  // Forward declaration (Source/AppUndoManager.h)
class ShortcutManager; // Forward declaration (Source/ShortcutManager/ShortcutManager.h)
namespace synth {
class TransportService; // Forward declaration (Source/Transport/TransportService.h)
}

// PianoRollComponent — the per-clip note editor shown INSIDE the timeline panel's lanes region (no
// separate window). TimelinePanelComponent swaps this in for synth::ui::TimelineClipLaneArea (same
// rect, same z-order slot, below the playhead overlay) when a clip is double-clicked, and swaps
// back on the back button, Escape-with-nothing-selected, or the edited clip disappearing.
//
// Non-owning refs/pointers (TimelineViewState&, TimelineDoc* / AppUndoManager* / TransportService*)
// may be null and degrade to "read but don't mutate". Every edit previews locally and commits to
// the doc exactly once on mouse-up via AppUndoManager::recordTimelineChange, so a multi-note
// move/resize/velocity-scrub/delete is ONE undo step however many notes it touches.
//
// The roll owns its OWN horizontal (beatToX/xToBeat) and vertical (yForPitch/pitchForY) mapping, independent of the
// panel-wide TimelineViewState (consulted only for the shared snap division) and of the panel-wide
// TimelinePlayheadOverlay (this class implements TimelinePlayheadOverlay::LocalPlayheadClient to draw its own playhead
// instead) — see PianoRollComponent.cpp for the full coordinate-system contract every unit in this directory shares.
// Notes are clip-relative in the doc (MidiNote::startBeat); every doc read/write here converts to absolute beats via
// clip->startBeat and back. Gesture table: docs/timeline/piano-roll.md#select-tool-gestures.
namespace synth::ui {

class PianoRollVelocityLane; // UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h
class PianoRollHeaderChip;   // PianoRollHeaderChip.h
class CardSegmentedSwitch;   // UI/Graph/CardWidgets/CardSegmentedSwitch.h
class EditorTabWalk;         // UI/Layout/EditorTabWalk.h
class SectionLimitHint;      // UI/Timeline/SectionLimitHint.h
class EdgeScrollTimer;       // UI/Timeline/EdgeScrollTimer.h
class ClipLoopPreview;       // UI/Layout/ClipLoopPreview.h
class HearNotes;             // UI/Layout/HearNotes.h
class PianoRollFixes;        // PianoRollFixes.h

class HeaderMoreButton;
class PianoRollComponent
    : public juce::Component
    , public juce::TooltipClient
    , public KeyboardContextMenuProvider
    , public TimelinePlayheadOverlay::LocalPlayheadClient
    , private juce::Timer
    , public ClipLoopHooks {
public:
    static constexpr int kKeysColumnWidth = 44;
    // The scale-assist panel's fixed width when open, carved from the LEFT of the keys column —
    // see leftGutterWidth() and PianoRollComponent.cpp's coordinate-system contract.
    static constexpr int kScalePanelWidth = 170;
    // The CHIP TOOLBAR row's height — the roll's own chrome strip, at the very top of its rect and ABOVE the ruler band
    // (see setRulerBandHeight and the layout note in resized()). Named as its own constant, and the single place the
    // row's height is decided, because more context toolbars are expected here: adding one is a second `removeFromTop`
    // in the one carve-up, not a hunt through every y-coordinate in the file.
    static constexpr int kToolbarHeight = 20;
    // Default vertical zoom, and its clamps (Cmd+Shift+wheel scales it — see mouseWheelMove).
    static constexpr double kPixelsPerSemitone = 10.0;
    static constexpr double kMinPixelsPerSemitone = 4.0;
    static constexpr double kMaxPixelsPerSemitone = 40.0;
    // Floor under a new/resized note's length when Snap is Off: 1/16 of a beat, matching
    // TransportService::kMinLoopLengthBeats (finer than the snap selector's finest division —
    // Snap Off is exactly the mode that wants sub-grid freedom).
    // With Snap ON a NEW note is exactly one snap division long (1 bar quantise -> a 1-bar note).
    static constexpr double kMinNoteLengthBeats = 0.0625;
    // Resize handle zone at a note's right edge, in px (no left-edge resize in v1).
    static constexpr int kResizeZonePx = 5;
    // Local playhead line: same width/strip margin the panel overlay uses, so the line reads as one stroke across the
    // ruler and the roll. canvasTop()/setRulerBandHeight()/getRulerBandHeight() — see PianoRollEditTools.cpp.
    int canvasTop() const noexcept;
    // The y where the note canvas ends: the component's bottom, less the velocity strip when shown.
    int canvasBottom() const noexcept;
    void setRulerBandHeight(int heightPx);
    int getRulerBandHeight() const noexcept;

    static constexpr float kPlayheadLineWidth = TimelinePlayheadOverlay::kLineWidth;
    static constexpr int kPlayheadStripHalfWidth = TimelinePlayheadOverlay::kStripHalfWidth;
    // Momentary "Q was pressed" highlight, in ms. Driven by a ONE-SHOT juce::Timer (it stops itself
    // in the first callback) and repainting only the button's own rect — bounded, never a loop.
    static constexpr int kQuantiseFlashMs = 120;
    // Velocity a keys-column press auditions at. Fixed, and deliberately not 127: a virtual keyboard
    // has no velocity sensor, and previewing everything at full blast misrepresents how the patch
    // actually sounds under the notes the user is writing. ~0.8 of full scale.
    static constexpr int kKeysColumnVelocity = 102;

    explicit PianoRollComponent(TimelineViewState& viewState);
    ~PianoRollComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    // Pressing/releasing Option mid-drag toggles copy <-> move; see PianoRollCopyDrag.cpp.
    void modifierKeysChanged(const juce::ModifierKeys& mods) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    // Cmd+wheel        -> horizontal zoom around the beat under the cursor
    // Cmd+Shift+wheel  -> vertical zoom (pixels per semitone) around the pitch under the cursor
    // Shift+wheel / trackpad deltaX -> horizontal scroll
    // plain wheel      -> vertical (pitch) scroll
    // Nothing bubbles to the panel: the roll's zoom/scroll are its own, so the shared TimelineViewState must not move
    // when the wheel lands here. See PianoRollMouse.cpp for the full per-branch contract.
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    // Trackpad pinch: plain = horizontal and vertical zoom around the pinch point, Shift or Option = vertical only, Cmd
    // = horizontal only — the same mapping TimelinePanelComponent::mouseMagnify binds for the lanes.
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    // Hover-only work: the Split tool's cut-position preview and the Select tool's resize-zone
    // cursor — see PianoRollMouse.cpp for the state-change gating that keeps this free while idle.
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    // Theme switch: drops the tool-cursor cache and re-applies the active tool's cursor — see PianoRollEditTools.cpp.
    void lookAndFeelChanged() override;
    // Ends any note audition in flight when hidden — see onAuditionNote and PianoRollAudition.cpp.
    void visibilityChanged() override;

    // Panel-scoped Delete/Escape. Returns false (key falls through) when there is nothing to act
    // on, the same TimelineClipLaneArea contract.
    bool keyPressed(const juce::KeyPress& key) override;

    // ---- Focused note and screen reader (PianoRollAccessibility.cpp) ----

    // The focused note: the one the selection holds (Alt+Left/Right land on it); invalid otherwise; ringed in focus.
    synth::NoteId getFocusedNote() const noexcept;
    int getSelectedNoteCount() const noexcept { return selection_.size(); }
    decltype(auto) getSelectedNoteIds() const { return selection_.getSelected(); }
    // What a screen reader says for the grid: the focused note ("C4, bar 2 beat 1, length 1/8,
    // velocity 100"), else the clip's name and note count. Empty while no clip is open.
    juce::String getAccessibilityValueText() const;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void focusGained(juce::Component::FocusChangeType) override;
    void focusLost(juce::Component::FocusChangeType) override;

    // juce::TooltipClient — the "Q" button's tooltip (the header's buttons are drawn shapes, not
    // child juce::Buttons, so the tooltip is resolved by position).
    juce::String getTooltip() override;
    juce::String getTooltipFor(juce::Point<int> pos) const;

    // Non-owning; may be null (same degrade-gracefully contract as every timeline sub-component's setter).
    void setTimelineDoc(synth::TimelineDoc* doc) noexcept;
    synth::TimelineDoc* getTimelineDoc() const noexcept;
    void setUndoManager(AppUndoManager* undoManager) noexcept;
    AppUndoManager* getUndoManager() const noexcept;
    // Snap::Bar's beatsPerBar (as in TimelineClipLaneArea::setTransport) and the song key a following clip uses.
    void setTransport(synth::TransportService* transport) noexcept;
    // Message thread, cheap: re-shows a following clip's key when the song key changed (the transport poll).
    void refreshSongKey();

    // The user's bindings for this surface's own keys (resolution contract: PianoRollZoom.cpp).
    void setShortcutManager(const ShortcutManager* manager) noexcept;
    const ShortcutManager* getShortcutManager() const noexcept;

    // The app-level scroll/zoom-wheel-invert preferences — see PianoRollZoom.cpp.
    void setScrollInverted(bool inverted) noexcept;
    bool isScrollInverted() const noexcept;
    void setZoomScrollInverted(bool inverted) noexcept;
    bool isZoomScrollInverted() const noexcept;

    // Anchored horizontal/vertical zoom (menu/keyboard path, not the wheel) — see PianoRollZoom.cpp.
    void zoomHorizontal(double factor);
    void zoomVertical(double factor);

    // ---- Keys column labels ----

    // AllNotes labels every key row (subject to the row-height floor below); OctavesOnly labels
    // only the C rows — see keyLabelFor (PianoRollScaleAssist.cpp) for the per-row decision.
    enum class KeyLabelMode { AllNotes, OctavesOnly };

    void setKeyLabelMode(KeyLabelMode mode) noexcept;
    KeyLabelMode getKeyLabelMode() const noexcept;

    static juce::String keyLabelFor(int pitch, KeyLabelMode mode, int rowHeightPx);
    // The colour paintKeysColumn draws a row's label in — see PianoRollPainting.cpp.
    static juce::Colour labelColourFor(juce::Colour keyFill) noexcept;

    // ---- Note colouring & scale context ----

    // The per-pitch-class colour overrides (NoteColour.h) a note's fill is resolved through. See
    // synth::ui::resolveNoteColour for the precedence (out-of-scale beats an override beats the theme default).
    void setNoteColourOverrides(const synth::ui::NoteColourOverrides& overrides);

    // The scale the grid checks notes/rows against — `isInScale` empty means no scale at all; see
    // PianoRollComponent.cpp for the pitchVisibilityOn/out-of-scale contract in full.
    void setScaleContext(std::function<bool(int)> isInScale, bool pitchVisibilityOn);
    /// A row as drawn now (mid scale-change fade; see pianoroll::ScaleFade) and the fade itself, for the tests.
    pianoroll::ScaleFade::Row shownRowFor(int pitch) const;
    pianoroll::ScaleFade& scaleFadeForTest() noexcept { return scaleFade_; }

    // ---- Scale assist panel ----

    // Non-owning; may stay null (tests pass null) — see PianoRollScaleAssist.cpp.
    void setPropertiesFile(juce::PropertiesFile* props);

    synth::ui::ScaleAssistPanel& getScaleAssistPanel() noexcept;
    const synth::ui::ScaleAssistPanel& getScaleAssistPanel() const noexcept;
    void toggleScalePanel();
    /** The scale panel is on its way in or fully shown, with a clip open in the roll. */
    bool isScalePanelShowing() const noexcept { return isOpen() && scalePanelVisible_; }
    juce::Rectangle<int> getScaleButtonBounds() const noexcept;

    // Fit notes to a scale (PianoRollScaleAssist.cpp: undo-step shape, which scale each resolves).
    void quantisePitchesToScale(const synth::MusicalScale& scale);
    bool quantisePitchesToActiveScale();
    bool isPitchQuantiseEnabled() const;

    const synth::ui::SectionLimitHint& getLimitHint() const noexcept;
    // `hintShown`: the drag that asked already showed the section-limit hint, so a held Extend adds no toast.
    bool extendClipTo(synth::ClipId clipId, double lengthBeats, bool hintShown = false);
    // The mouse-up entry: prompts to extend, or just toasts when the clip already ends at its section's end.
    void askToExtendClipToFitNotes(synth::ClipId clipId, double requiredLengthBeats);
    void applyExtendPromptAnswer(synth::ClipId clipId, double requiredLengthBeats, bool extend, bool hintShown = false);

    // Fills the open clip with a fresh random pattern — see PianoRollScaleAssist.cpp for the full
    // contract (addToExisting replace-vs-overlay semantics, grid-step/scale resolution).
    void generateRandomNotesIntoClip(const synth::MusicalScale* scale, int minPitch, int maxPitch, juce::Random& rng,
                                     bool addToExisting = false);

    // ---- Velocity strip (PianoRollVelocity.cpp) ----

    // Shown by default; persisted through the properties file when one is set.
    void setVelocityLaneVisible(bool visible, bool animate = true); // slides unless animate is false
    bool isVelocityLaneVisible() const noexcept;
    void toggleVelocityLane();
    // The strip's remembered height before layout's own clamp; dragged on its top edge, persisted.
    int getVelocityLaneHeight() const noexcept;
    // Adds a random offset in [-range, +range] to each selected note (all notes when none is
    // selected), clamped to [1, 127]; one undo step.
    void humanizeVelocities(int range);
    void setHumanizeRandomSeed(juce::int64 seed);
    // Sets the selected notes (all when none is selected) to the typed 1..127 value, one undo step;
    // false (and the box reverts) for anything else.
    bool applyVelocityValueText(const juce::String& text);
    PianoRollVelocityLane& getVelocityLane() noexcept;
    juce::TextEditor& getVelocityValueBox() noexcept;
    juce::Rectangle<int> getVelocityChipBounds() const noexcept;
    juce::Rectangle<int> getVelocityGroupBounds() const noexcept;   // frame round chips, caption and box
    juce::Rectangle<int> getVelocityCaptionBounds() const noexcept; // the "Set" text before the box
    juce::Rectangle<int> getHumanizeChipBounds() const noexcept;

    // ---- Edit tools (Cubase-style; see EditTool.h) ----

    // The active tool — see PianoRollEditTools.cpp for the Select-vs-other-five gesture contract.
    void setActiveTool(EditTool tool);
    EditTool getActiveTool() const noexcept;

    // ---- Note clipboard ----

    // ClipboardNote is defined in PianoRollTypes.h; re-exposed here as a nested-type alias so
    // PianoRollComponent::ClipboardNote keeps resolving exactly as it did when it was nested.
    using ClipboardNote = pianoroll::ClipboardNote;

    // copySelectedNotes/canPasteNotes/pasteNotesAtPlayhead/duplicateSelectedNotes/cutSelectedNotes/
    // selectAllNotes/repeatSelectedNotes — see PianoRollClipboardAndKeys.cpp for the full contract
    // of each (anchor/paste rules, undo-step shape, clipboard-vs-duplicate distinction).
    bool copySelectedNotes();
    bool canPasteNotes() const noexcept;
    bool pasteNotesAtPlayhead();
    bool duplicateSelectedNotes();
    bool cutSelectedNotes();
    bool selectAllNotes();
    bool repeatSelectedNotes(int count);
    bool hasNoteSelection() const noexcept;

    // ---- Entry/exit (panel API surface: openPianoRoll/closePianoRoll/isPianoRollOpen forward
    // straight to these three) ----

    // openClip/closeRoll — see PianoRollComponent.cpp for the full open/close contract.
    void openClip(synth::ClipId id);
    void closeRoll();
    bool isOpen() const noexcept;
    synth::ClipId getClipId() const noexcept;

    // Fired when the roll asks to be closed (back button, Escape, clip gone), not by a direct closeRoll().
    std::function<void()> onCloseRequested;
    // Fired just before requestClose() empties the roll, so the owner can picture it as it was.
    std::function<void()> onAboutToClose;
    // "Drum machine" was picked on the view switch, shown while the open clip is on a Drum Kit track.
    std::function<void(synth::ClipId)> onDrumMachineRequested;
    void setDrumKitTrack(bool isDrumKit);
    void setViewSwitchSlot(juce::Rectangle<int> slot, juce::Rectangle<int> backChip); // the drum view's, so both match
    std::pair<int, int> headerRestWidths() const; // the header after the switch: full, and narrowed but whole
    HeaderMoreButton& getMoreButton() noexcept { return *moreButton_; }

    // Fired by P with notes selected: the selection's [start, end] in absolute beats.
    std::function<void(double startBeat, double endBeat)> onLoopRangeRequested;
    std::function<void(const juce::String&)>
        onClipHeldBySection; // a toast: the clip could not grow past its section's end (SectionCapMessages.h)

    std::function<void()> onSnapToggled; // after toggleSnap() flips the shared snap flag (ClipboardAndKeys.cpp)
    std::function<void(bool enabled)> onSnapKeyToggled; // J only (not the Q button), after onSnapToggled

    // Fired whenever the roll's OWN horizontal mapping changed — see PianoRollComponent.cpp.
    std::function<void()> onHorizontalViewChanged;

    /** NOTE AUDITION — "clicking a note plays it". Fired with `on == true` on a mouse-down that hits
     *  a note (Select tool only), `on == false` on the release, and as a noteOff/noteOn PAIR
     *  whenever a Move drag carries the grabbed note onto a different pitch.
     *
     *  THE CONTRACT, because a missed `false` is a note stuck on until the app quits: exactly one
     *  `false` follows every `true`, emitted from mouse-up, a gesture cancelled by a tool switch,
     *  openClip/closeRoll, visibilityChanged, and the destructor. See PianoRollAudition.cpp. */
    std::function<void(int pitch, float velocity01, bool on)> onAuditionNote;

    // The roll's own zoom/scroll, exposed for the panel's ruler mapping override.
    const TimelineViewState& getRollViewState() const noexcept;

    // kKeysColumnWidth plus the scale-assist panel's CURRENT animated width — see
    // PianoRollComponent.cpp for the full seam contract.
    int leftGutterWidth() const noexcept;

    // Flips the shared snap switch, flashes the Snap chip and fires onSnapToggled — see
    // PianoRollClipboardAndKeys.cpp.
    void toggleSnap();

    // "Show only scale notes" — the row filter; see PianoRollComponent.cpp for the full contract.
    void toggleScaleFilter();
    bool isScaleFilterOn() const noexcept;
    bool isRowFilterActive() const noexcept;

    // ---- Follow playhead ---- the contract is in PianoRollPainting.cpp (setPlayheadBeat).
    void setFollowPlayhead(bool follow) noexcept;
    void setFollowStyle(FollowMode mode, int pointPercent) noexcept;
    bool isFollowPlayhead() const noexcept;

    // THE refresh seam, called on every doc mutation — see PianoRollComponent.cpp.
    void refreshFromDoc();
    // ---- The roll's OWN horizontal mapping ----
    // Absolute beat <-> this component's x — see PianoRollComponent.cpp.
    double beatToX(double absBeat) const noexcept;
    double xToBeat(double x) const noexcept;
    double getPixelsPerBeat() const noexcept;
    double getFirstVisibleBeat() const noexcept;
    double getPixelsPerSemitone() const noexcept;
    // Pins the horizontal mapping directly — see PianoRollComponent.cpp.
    void setHorizontalView(double pixelsPerBeat, double firstVisibleBeat);
    void setPixelsPerSemitone(double pixelsPerSemitone);

    // ---- TimelinePlayheadOverlay::LocalPlayheadClient ----
    // While open, the panel overlay hands the drawn beat here instead of drawing inside this rect
    // — see PianoRollPainting.cpp (setPlayheadBeat) for the full contract.
    bool isLocalPlayheadActive() const override { return isOpen(); }
    /** Play clip: the button and the running loop; the hooks to wire are ClipLoopHooks. */
    ClipLoopPreview& getClipLoop() noexcept { return *clipLoop_; }
    const ClipLoopPreview& getClipLoop() const noexcept { return *clipLoop_; }
    HearNotes& getHearNotes() noexcept { return *hearNotes_; }
    int getHearNotesCount() const noexcept;
    void setPlayheadBeat(double absoluteBeat) override;

    double getPlayheadBeat() const noexcept;
    int getPlayheadLineX() const noexcept;

    // ---- Test hooks; each one's contract is beside its definition in the matching PianoRoll<Concern>.cpp ----
    synth::ui::EditorTabWalk& getTabWalk() noexcept { return *tabWalk_; }
    juce::Rectangle<int> getBackButtonBounds() const noexcept;
    juce::Rectangle<int> getQuantiseButtonBounds() const noexcept;
    juce::Rectangle<int> getQuantiseLengthButtonBounds() const noexcept;
    juce::Rectangle<int> getQuantisePitchButtonBounds() const noexcept;
    juce::Rectangle<int> getScaleFilterButtonBounds() const noexcept;
    juce::Rectangle<int> getKeysColumnBounds() const noexcept;
    juce::Rectangle<int> getNoteGridBounds() const noexcept;
    int getFirstVisiblePitchForTest() const noexcept;
    synth::ui::WheelScrollRouter& getWheelForTest() noexcept { return wheel_; }
    double getTopRowPositionForTest() const noexcept;
    void setTopRowPositionForTest(double position) noexcept;
    double getMinTopRowPositionForTest() const noexcept;
    double getMaxTopRowPositionForTest() const noexcept;
    bool isMarqueeActiveForTest() const noexcept;
    NoteSelectionModel& getSelectionForTest() noexcept;
    void tickAutoScrollForTest();
    bool isCopyDragForTest() const noexcept;
    std::vector<pianoroll::NoteGeometry> getCopyGhostsForTest() const;
    pianoroll::NoteGeometry getShownGeometryForTest(synth::NoteId id) const;
    bool isAutoScrollTimerRunningForTest() const noexcept;
    const std::vector<int>& getVisiblePitchesForTest() const noexcept;
    int blackKeyInsetForTest() const noexcept;
    synth::ui::NotePaint notePaintFor(const synth::MidiNote& note) const;
    double getGridDivisionForTest() const noexcept;
    double getDrawnGridDivisionForTest() const noexcept;
    int getGridLineCountForTest(double spacingBeats) const noexcept;
    bool isQuantiseFlashingForTest() const noexcept;
    bool isQuantiseEnabled() const;
    juce::String getNoteStartsText() const;
    /** Snap, then swing / drift (percent) or copy a clip's feel; selected notes or all; one undo step. */
    bool performGroove(double swing, double drift, synth::ClipId feelFrom = {}, double amountPercent = 100.0);
    bool showGroovePanel(); // under the Groove chip (Shift+Q); false when the grid is off or it closed the open one
    synth::ui::GrooveState* getGrooveStateForTest() const noexcept { return groove_.get(); }
    /** A Functions-menu verb on the selected notes, or every note when none is selected; one undo step, the notes
     *  glide. False when no note changes. */
    bool performMidiFunction(const synth::midifn::Request& request);
    PianoRollFixes& getFixes() const noexcept { return *fixes_; } // the fixes offered for the open clip
    pianoroll::NoteGlide& noteGlideForTest() noexcept { return *noteGlide_; }
    synth::ui::NoteOverrideGlide& noteColourGlideForTest() noexcept { return *noteColours_; }
    juce::Rectangle<int> getNoteRect(synth::NoteId id) const;
    int yForPitch(int pitch) const noexcept;
    int pitchForY(int y) const noexcept;
    bool hasSplitPreviewForTest() const noexcept;
    double getSplitPreviewBeatForTest() const noexcept;
    synth::NoteId getSplitPreviewNoteForTest() const noexcept;
    int getClipboardSizeForTest() const noexcept;
    double getDrawPreviewLengthForTest() const noexcept;
    void setScalePanelOpenProgressForTest(float progress);
    float getScalePanelOpenProgressForTest() const noexcept;
    float getScalePanelAnimFromForTest() const noexcept;
    bool isScalePanelAnimatingForTest() const noexcept;
    bool isScalePanelTargetVisibleForTest() const noexcept;
    synth::ui::VelocityLaneSlide& velocityLaneSlideForTest() noexcept;
    void setVelocityLaneSlideProgressForTest(float progress);
    int getAuditionPitchForTest() const noexcept;
    bool isAuditionActiveForTest() const noexcept;
    int getPressedKeyForTest() const noexcept;

    double getResizeDeltaForTest() const noexcept;
    int getResizeNoteCountForTest() const noexcept;
    bool isResizeUnquantizedForTest() const noexcept;
    double getLastExtendPromptLengthForTest() const noexcept;
    synth::ClipId getLastExtendPromptClipForTest() const noexcept;
    // Header chips, in screen order. Scale, ScaleFilter and Velocity paint lit when on.
    enum class HeaderButtonId {
        None,
        Back,
        Quantise,
        QuantiseLength,
        QuantisePitches,
        Groove,
        Functions,
        Scale,
        ScaleFilter,
        Velocity,
        Humanize
    };
    HeaderButtonId getHoveredHeaderButtonForTest() const noexcept;
    /** A header chip's current bounds in this component's coordinates (empty before the first layout). */
    juce::Rectangle<int> getHeaderChipBounds(HeaderButtonId which) const noexcept;
    bool isHeaderButtonHoveredForTest(HeaderButtonId which) const noexcept;
    /** The keyboard/screen-reader button over a header chip (null for None). */
    juce::Button* getHeaderChipButtonForTest(HeaderButtonId which) noexcept;
    /** Paints the focused-note ring as if the roll held keyboard focus (no native window headless). */
    void setFocusRingForcedForTest(bool forced) noexcept;
    juce::PopupMenu buildNoteContextMenu(synth::NoteId id); ///< the note's right-click menu (PianoRollNoteMenu.cpp)
    bool showContextMenuForKeyboardFocus() override;        ///< Shift+F10 on the focused note

protected:
    // Paint-count seams for tests (the local playhead line, the Split-tool hover preview, and the
    // header buttons' hover wash respectively) — see PianoRollPainting.cpp for the full contract.
    virtual void requestRepaintStrip(juce::Rectangle<int> strip);
    virtual void requestRepaintPreviewStrip(juce::Rectangle<int> strip);
    virtual void requestRepaintHeaderButtonStrip(juce::Rectangle<int> strip);

    /** Raised on mouse-up when a resize leaves a note past the clip's end — asks whether to grow the
     *  clip to fit or leave it overrunning. Protected virtual so a headless test can override it
     *  instead of the real async juce::AlertWindow; see PianoRollAudition.cpp for the full contract. */
    virtual void promptExtendClipToFitNotes(synth::ClipId clipId, double requiredLengthBeats);

    // THE edge-auto-scroll timer's seam — see PianoRollMouse.cpp for the full contract.
    virtual void autoScrollTick();

private:
    friend class PianoRollFixes;
    enum class DragMode { None, Move, Resize, Marquee, VelocityScrub, DrawNew };

    // NoteHit/NoteOrigin are defined in PianoRollTypes.h; re-exposed as nested-type aliases so
    // PianoRollComponent::NoteHit / ::NoteOrigin keep resolving exactly as when they were nested.
    using NoteHit = pianoroll::NoteHit;
    using NoteOrigin = pianoroll::NoteOrigin;

    std::optional<NoteHit> hitTestNote(juce::Point<int> pos) const;
    std::vector<std::pair<synth::NoteId, juce::Rectangle<int>>> collectNoteRects() const;
    juce::Rectangle<int> computeNoteRect(double absStartBeat, double absLengthBeats, int pitch) const;
    double currentBeatsPerBar() const;
    // currentGridBeats (magnetism only) vs drawnGridBeats (drawing only, survives snap-off) — see
    // PianoRollScaleAssist.cpp for why the two must never be merged back into one function.
    double currentGridBeats() const;
    double drawnGridBeats() const;
    double snappedBeatAt(double rawBeat) const;
    void clampToClipWindow(double& start, double& length) const;
    juce::Rectangle<int> gridRegion() const noexcept;

    // ---- Row mapping (visiblePitches_) ---- see PianoRollComponent.cpp for the full contract of
    // rebuildVisiblePitches/nearestVisibleRowIndex/rowShiftedPitch (called from setScaleContext,
    // openClip, refreshFromDoc; the seam every pitch<->row path routes through).
    void rebuildVisiblePitches();
    size_t nearestVisibleRowIndex(int pitch) const noexcept;
    int rowShiftedPitch(int originPitch, long long rowDelta) const noexcept;

    // ---- topRowPosition_ (the continuous vertical scroll anchor) ----
    // setTopRowPosition/minTopRowPosition/maxTopRowPosition — see PianoRollComponent.cpp for the
    // full contract, including why the anchor is kept fractional rather than a whole row.
    bool setTopRowPosition(double raw) noexcept;
    double minTopRowPosition() const noexcept;
    double maxTopRowPosition() const noexcept;

    synth::ui::NotePaint resolveNoteColourFor(int pitch, int velocity, bool selected, bool muted) const;

    // Pixel width of the narrower black-key overlay — see PianoRollPainting.cpp.
    static constexpr float kBlackKeyWidthFraction = 0.62f;
    static int blackKeyWidthPx(int columnWidth) noexcept;

    // NoteGeometry/LineRange are defined in PianoRollTypes.h; re-exposed as nested-type aliases so
    // PianoRollComponent::NoteGeometry / ::LineRange keep resolving exactly as when nested.
    using NoteGeometry = pianoroll::NoteGeometry;
    using LineRange = pianoroll::LineRange;
    NoteGeometry effectiveGeometryFor(const synth::MidiNote& note) const;

    // createNoteAt/computeNewNoteAnchor/commitNewNote/beginMoveOrResize/beginVelocityScrub/
    // beginMarquee/updateMarquee/endMarquee — gesture-start helpers; see PianoRollEditTools.cpp for
    // the full contract of each (the one-undo-step shape). A new note starts at the left line of the
    // grid cell under `pos` and is one division long; Snap Off starts exactly at `pos`.
    void createNoteAt(juce::Point<int> pos);
    bool computeNewNoteAnchor(juce::Point<int> pos, double& startOut, double& lengthOut, int& pitchOut) const;
    void commitNewNote(double startBeat, double lengthBeats, int pitch);
    void beginMoveOrResize(const NoteHit& hit, juce::Point<int> pos);
    void beginVelocityScrub(juce::Point<int> pos);
    void beginMarquee(juce::Point<int> anchor, bool additive);
    void updateMarquee(juce::Point<int> current);
    void endMarquee();

    // ---- Option+drag copy (PianoRollCopyDrag.cpp) ---- message thread only.
    void setCopyDrag(bool copy);
    void updateMoveCursor(); // grab/copy while a move drag is live, else back to the tool cursor
    void commitCopyDrag();
    bool cancelNoteDrag(); // Esc: true when any note drag was in flight and is now abandoned
    void startGhostSettle(bool dropped);
    void clearGhostSettle();
    void paintCopyGhosts(juce::Graphics& g);

    // ---- Edge auto-scroll (see EdgeAutoScroll.h) ---- updateDragPreviewFromLastPointer/
    // updateAutoScrollArming — see PianoRollMouse.cpp for the full contract.
    void updateDragPreviewFromLastPointer();
    juce::Point<int> pointerKeptInGrid() const; // lastDragPointer_ inside the grid: where the preview is drawn
    void updateAutoScrollArming();

    // ---- Tool gestures (everything below acts on a single click; see setActiveTool) ---- see
    // PianoRollEditTools.cpp for the full contract of each.
    void handleToolMouseDown(juce::Point<int> pos);
    std::optional<double> splitBeatFor(const synth::MidiNote& note, int x) const;
    void performSplit(synth::NoteId id, juce::Point<int> pos);
    std::optional<synth::NoteId> glueCandidateFor(const synth::MidiNote& note) const;
    void performGlue(synth::NoteId id);
    void performErase(synth::NoteId id);
    void performMuteToggle(synth::NoteId id);

    // ---- Split-tool hover preview ----
    void updateSplitPreview(juce::Point<int> pos);
    void clearSplitPreview();
    juce::Rectangle<int> splitPreviewStrip() const;

    // ---- Tool cursors (built once per theme, never per mouse move) ----
    void rebuildToolCursors();
    juce::MouseCursor cursorForActiveTool();
    void applyToolCursor();
    void updateHoverCursor(juce::Point<int> pos);

    // ---- Header chip hover (PianoRollPainting.cpp) ----
    juce::Rectangle<int> headerButtonBoundsFor(HeaderButtonId which) const noexcept;
    void updateHeaderButtonHover(juce::Point<int> pos);
    HeaderButtonId headerButtonAt(juce::Point<int> pos) const noexcept;
    // The one action a chip performs, shared by a click and by its keyboard button.
    void activateHeaderButton(HeaderButtonId which);
    juce::String headerTooltipText(HeaderButtonId which) const;
    void initHeaderChips(); // the keyboard and screen-reader buttons over the painted chips
    void layoutHeaderChips();
    void syncHeaderChipStates();
    // Announces the grid's value text when it changed since the last announcement.
    void refreshAccessibilityValue();
    void paintFocusedNoteRing(juce::Graphics& g);

    // ---- Clipboard plumbing ---- see PianoRollClipboardAndKeys.cpp for the full contract of each
    // (anchor-block rules, clip-window clamp, one-undo-step shape).
    std::vector<ClipboardNote> captureSelectionEntries(double& earliestStartOut, double& spanBeatsOut) const;
    bool buildPastedNotes(const std::vector<ClipboardNote>& entries, double anchorBeat,
                          std::vector<synth::MidiNote>& out) const;
    bool commitPastedNotes(const std::vector<synth::MidiNote>& notes);

    // ---- Arrow-key editing ---- see PianoRollClipboardAndKeys.cpp for the full contract
    // (shared-delta clamping, row-vs-semitone stepping).
    bool loopSelectedNotes();
    bool nudgeSelectedNotes(int direction);
    bool transposeSelectedNotes(int semitones);
    bool transposeSelectedNotesByRow(int rowDelta);

    // ---- Alt+Left/Right note navigation (selection only — never a mutation, never an undo step)
    // ---- see PianoRollClipboardAndKeys.cpp for the full contract (canonical order, anchor edge).
    bool selectAdjacentNote(bool forward);
    void scrollNoteIntoView(const synth::MidiNote& note, bool glide = false);

    // ---- Rebindable surface keys ---- see PianoRollZoom.cpp for the full resolution contract
    // (strict-once-installed, the Shift-chord normalisation matchesAction routes through).
    bool matchesAction(const juce::KeyPress& key, const juce::String& actionId, const juce::KeyPress& fallback) const;

    // ---- Dynamic shortcut-hint tooltips (see synth::shortcutHintFor) ---- rebuilt fresh on every
    // call, no cache needed — see PianoRollAudition.cpp.
    juce::String quantiseTooltipText() const;
    juce::String quantiseLengthTooltipText() const;
    juce::String quantisePitchTooltipText() const;
    juce::String scaleTooltipText() const;
    juce::String scaleFilterTooltipText() const;
    juce::String velocityTooltipText() const;

    // ---- Header chip glyphs (drawn vector paths — see paintHeader, PianoRollPainting.cpp) ----
    static void drawQuantiseGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour);
    static void drawQuantiseLengthGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour);
    static void drawQuantisePitchGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour);
    static void drawScaleFilterGlyph(juce::Graphics& g, juce::Rectangle<int> chip, juce::Colour colour);

    // The in-flight resize's length for one snapshotted note — see PianoRollScaleAssist.cpp.
    double resizePreviewLengthFor(const NoteOrigin& origin) const noexcept;

    // ---- Anchored zoom, shared by the wheel, the pinch and the public zoom API ---- see
    // PianoRollZoom.cpp.
    void zoomHorizontalAroundX(double factor, double anchorGridX);
    void zoomVerticalAroundY(double factor, double anchorY);
    double wheelZoomFactor(const juce::MouseWheelDetails& wheel) const noexcept;

    void performQuantise();
    void performQuantiseLength();
    std::vector<std::pair<synth::NoteId, double>> grooveMoves(double sw, double dr, synth::ClipId from, double a,
                                                              const std::map<synth::NoteId, double>& units) const;
    std::map<synth::NoteId, double> drawDriftUnits(); // one random draw, -1 to 1, per note of the open clip
    void paintGrooveGhosts(juce::Graphics& g);
    void showFunctionsMenu(bool byKey = false);                  // PianoRollMidiFunctions.cpp
    void commitGlidingEdit(const std::function<void()>& mutate); // one undo step; the notes ease to their new place
    juce::String functionsTooltipText() const;
    std::optional<synth::midifn::Request> functionRequestForKey(const juce::KeyPress& key) const;
    juce::String grooveTooltipText() const;
    void flashQuantiseButton();
    void flashQuantiseLengthButton();
    void timerCallback() override; // one-shot: ends the quantise flash and stops itself
    void requestClose();

    double maxNoteEndAmong(const std::vector<synth::NoteId>& ids) const;

    // ---- Note audition (see onAuditionNote) ---- see PianoRollAudition.cpp for the full contract.
    void startAudition(int pitch, int velocity);
    void retriggerAudition(int pitch);
    void stopAudition();

    // ---- Scale assist panel plumbing (toggleScalePanel is public — see the accessors above) ----
    // see PianoRollScaleAssist.cpp for the full contract of each.
    void setScalePanelVisible(bool visible, bool animate = true);
    void applyScalePanelOpenProgress(float progress);
    void finishScalePanelAnimation();
    synth::ResolvedClipKey resolvedKeyForOpenClip() const;
    std::optional<synth::MusicalScale> activeScaleForOpenClip() const;
    void pushScaleContextFromClip();
    void restoreScaleForOpenClip();
    void commitClipScale(std::optional<synth::MusicalScale> scale, bool pitchVisibilityOn, bool carryRange = false);

    // ---- Velocity strip plumbing ---- see PianoRollVelocity.cpp.
    void initVelocityControls();
    void initClipLoop();  // PianoRollClipPreview.cpp
    void initHearNotes(); // PianoRollAudition.cpp, with hearNote
    void hearNote(int pitch, int velocity);
    void hearNote(synth::NoteId id);
    int velocityLaneHeightPx() const noexcept; // the animated band the grid gives up
    int velocityLaneFullHeightPx() const noexcept;
    void setVelocityLaneHeight(int height);
    int clampedVelocityLaneHeight(int desiredHeight) const noexcept;
    void onVelocityLaneResized(int desiredHeight);
    void onVelocityLaneResizeCommitted(int desiredHeight);
    void layoutVelocityControls(juce::Rectangle<int>& header, juce::Rectangle<int>& canvas, bool showCaption,
                                bool shown);
    void commitVelocities(const std::vector<std::pair<synth::NoteId, int>>& targets);
    std::vector<synth::NoteId> velocityTargetIds() const;
    void syncVelocityValueBox();
    void showHumanizeMenu();
    void clearVelocityPreview();

    // ---- Keys-column audition ---- see PianoRollAudition.cpp for the full contract.
    bool isKeysColumnPoint(juce::Point<int> pos) const noexcept;
    void beginKeysColumnPress(juce::Point<int> pos);
    void updateKeysColumnPress(juce::Point<int> pos);
    void endKeysColumnPress();
    juce::Rectangle<int> keyRowRect(int pitch) const noexcept;

    void paintKeysColumn(juce::Graphics& g);
    void paintHeader(juce::Graphics& g);
    void paintGrid(juce::Graphics& g);
    // `lineColour`/`background` feed the shared three-level colour policy — see PianoRollPainting.cpp.
    void paintGridLines(juce::Graphics& g, juce::Colour lineColour, juce::Colour background);
    void paintNote(juce::Graphics& g, const synth::MidiNote& note);
    void paintPlayhead(juce::Graphics& g);
    void paintMarquee(juce::Graphics& g);
    void paintDrawPreview(juce::Graphics& g);
    void paintSplitPreview(juce::Graphics& g);

    // LineRange is defined in PianoRollTypes.h (aliased above, near NoteGeometry).
    LineRange visibleLineRange(double spacingBeats) const noexcept;

    juce::Rectangle<int> playheadStripFor(int x) const noexcept;

    TimelineViewState& viewState_; // shared: SNAP ONLY (see the class comment)
    // The roll's own zoom/scroll. Reuses TimelineViewState purely for its clamped zoomAroundX/scrollBeats math; its x
    // origin is the GRID's left edge, which beatToX/xToBeat offset by leftGutterWidth().
    TimelineViewState rollView_;
    double pixelsPerSemitone_ = kPixelsPerSemitone;

    synth::TimelineDoc* doc_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    synth::TransportService* transport_ = nullptr;
    // Non-owning, may stay null; read only (rebinding is the Settings window's job).
    const ShortcutManager* shortcuts_ = nullptr;
    // App-level scroll-direction preference; false == natural == the juce::Viewport convention.
    bool scrollInverted_ = false;
    // App-level ZOOM-direction preference (false: wheel up zooms in); see setZoomScrollInverted.
    bool zoomScrollInverted_ = false;
    synth::ClipId clipId_;
    NoteSelectionModel selection_;
    RestoreWatch restoreWatch_;             ///< tells a refresh inside or after an undo or redo
    std::vector<synth::NoteId> knownNotes_; ///< the open clip's note ids at the last refresh

    // The continuous vertical scroll anchor: the FRACTIONAL index into visiblePitches_ of the row
    // whose top edge sits at y == canvasTop() — see PianoRollComponent.cpp's coordinate-system
    // contract and setTopRowPosition (the one seam every writer goes through).
    double topRowPosition_ = 60.0;

    // firstVisiblePitch_ is the HIGHEST pitch drawn at the grid's top row (y == canvasTop()),
    // clamped to [0, 127] — see yForPitch/pitchForY. Named to match the design doc's "scroll
    // position", even though (unlike TimelineViewState::firstVisibleBeat, the beat at x==0) this
    // one is the TOP of the range rather than conceptually its start, because pitch increases
    // upward while beats increase rightward. DERIVED from topRowPosition_ (never written
    // directly outside setTopRowPosition) — visiblePitches_[floor(clamp(topRowPosition_))] — so it
    // is always a member of visiblePitches_, exactly like before; see PianoRollComponent.cpp.
    int firstVisiblePitch_ = 60;

    // ---- Row mapping / scale context ----
    // Every pitch that currently gets a row, ascending. All 128 when no filter is active — see
    // rebuildVisiblePitches. Populated in the constructor so yForPitch/pitchForY are well-defined
    // even before openClip or setScaleContext is ever called.
    std::vector<int> visiblePitches_;
    // Empty (the default) means "no scale at all" — see setScaleContext.
    std::function<bool(int)> isInScale_;
    bool pitchVisibilityOn_ = false;

    // ---- Note colouring ----
    std::unique_ptr<synth::ui::NoteOverrideGlide> noteColours_; // null until the first setNoteColourOverrides()

    // ---- Keys column label density ----
    KeyLabelMode keyLabelMode_ = KeyLabelMode::AllNotes;

    DragMode dragMode_ = DragMode::None;
    synth::NoteId activeNote_;
    juce::Point<int> mouseDownPos_;
    // The BEAT under the pointer at mouseDown: drags measure from it, not from the press pixel, which a mid-drag
    // scroll would reinterpret (as TimelineClipLaneArea::mouseDownBeat_).
    double mouseDownBeat_ = 0.0;
    // The pitch under the pointer at mouseDown, kept as a PITCH so it survives a mid-gesture row rebuild; read it
    // through nearestVisibleRowIndex.
    int mouseDownPitch_ = 60;
    // The last pointer position mouseDrag() saw: an auto-scroll tick has no MouseEvent of its own.
    juce::Point<int> lastDragPointer_;

    // ---- Move preview (one or many notes, one shared snapped beat delta + ROW delta) ----
    std::vector<NoteOrigin> dragNotes_;
    double previewDeltaBeats_ = 0.0;
    // A delta in visiblePitches_ ROW INDICES, not semitones: with pitch-visibility collapsing
    // out-of-scale rows, adding a raw semitone count straight to a note's pitch could land it on a
    // pitch that is not itself a row right now. Every consumer (effectiveGeometryFor's Move
    // branch, the mouseUp commit) resolves it through rowShiftedPitch, never by direct addition.
    // In the common unfiltered case (every pitch visible) this is numerically identical to a
    // semitone delta, because row index == pitch there.
    int previewDeltaPitch_ = 0;

    // ---- Resize preview (one or many notes, one shared LENGTH delta) ----
    //
    // previewLength_ is the GRABBED note's own new length — what the pointer literally says, and the
    // only value the snap/floor maths is applied to. previewLengthDelta_ is that minus
    // resizeOriginalLength_, and it is what every OTHER note in resizeNotes_ gets, so a chord
    // resizes by one shared amount rather than every note snapping to the same absolute end (which
    // would collapse a staggered group onto one edge). Same "one shared delta, origins snapshotted
    // at mouse-down" shape as the Move and VelocityScrub previews above.
    double resizeOriginalLength_ = 0.0;
    double previewLength_ = 0.0;
    double previewLengthDelta_ = 0.0;
    // Every note the gesture is resizing: the selection when the grabbed note is part of it (which,
    // after mouseDown's "select what you grabbed" step, it always is), otherwise just the grabbed
    // note. Separate from dragNotes_ so a Resize and a Move can never read each other's snapshot.
    std::vector<NoteOrigin> resizeNotes_;
    // Cmd+drag on a right edge: no grid, floor kMinNoteLengthBeats. Latched at mouse-down, never re-read mid-gesture.
    bool resizeUnquantized_ = false;
    // Cmd+drag on a note BODY: the move ignores the grid, the same way Cmd+drag on the right EDGE
    // ignores it for a resize (one modifier, one meaning — "do this smoothly"). Latched at mouse-down
    // for the same reason resizeUnquantized_ is.
    bool moveUnquantized_ = false;
    // Move drag currently placing COPIES (Option held now, re-read every drag event).
    bool copyDrag_ = false;
    bool dragCursorShown_ = false; // the grab/copy cursor is up and must be restored on release
    // Post-drop / post-cancel ghost tween; runs on scalePanelVblankUpdater_ (created lazily).
    std::optional<pianoroll::GhostSettle> ghostSettle_;
    synth::ui::AnimationDriver ghostAnim_;
    pianoroll::ScaleFade scaleFade_;                  // PianoRollScaleFade.cpp
    std::unique_ptr<pianoroll::NoteGlide> noteGlide_; // made in the constructor
    // Cmd+CLICK on a note is an additive-select TOGGLE, but Cmd+DRAG is an unsnapped move — and at
    // mouse-down the two are indistinguishable. So the note is ADDED immediately (the drag needs it in
    // the selection) and, if the gesture turns out not to have moved anything, mouse-up undoes that:
    // a note that was ALREADY selected before the press is removed, completing the toggle. Same
    // deferred-classification trick pendingEmptyClick_ uses for the empty-grid press.
    synth::NoteId cmdToggleNote_;
    bool cmdToggleWasSelected_ = false;
    // The length the last overrun prompt asked for (0.0 = never prompted) — a test hook, and the one
    // piece of the prompt that outlives the async alert. See promptExtendClipToFitNotes.
    double lastExtendPromptLength_ = 0.0;
    // See setRulerBandHeight. 0 = no ruler above us, which is the standalone/test geometry.
    int rulerBandHeight_ = 0;
    // The clip that prompt was raised FOR. Recorded alongside the length purely so a test can pin
    // the capture; the real answer path carries the id in the alert's own callback, not through here
    // (a member would be overwritten by a second prompt before the first was answered).
    synth::ClipId lastExtendPromptClip_;

    // ---- Keys-column audition (a virtual keyboard down the roll's left gutter) ----
    // The pitch whose key is currently held down there, or -1. Distinct from auditionPitch_: that is
    // "what is sounding" (a note click sets it too), this is "the KEY the pointer is on", and it is
    // what paintKeysColumn draws pressed.
    int keysColumnPitch_ = -1;
    bool keysColumnPressing_ = false;

    // ---- Note audition (see onAuditionNote) ----
    // auditionActive_ is the single source of truth for "we have emitted a noteOn nobody has matched
    // with a noteOff yet". Every cancel path calls stopAudition(), which is a no-op when this is
    // false — so calling it unconditionally is always safe and never double-fires.
    bool auditionActive_ = false;
    int auditionPitch_ = -1;
    // The velocity the gesture started on, carried across a drag retrigger: a Move drag changes
    // pitch, never velocity, so re-reading the (possibly mid-preview) note would be both wrong and
    // dependent on the doc still holding the note.
    int auditionVelocity_ = 100;

    // Velocity-scrub preview (one or many notes, one shared delta).
    int previewDeltaVelocity_ = 0;

    // ---- Draw-tool preview (a note that does not exist in the doc yet) ----
    double drawStartBeat_ = 0.0; // clip-relative
    double drawLengthBeats_ = 0.0;
    int drawPitch_ = 60;

    // ---- Marquee (any drag that STARTED on empty grid — see mouseDown's comment) ----
    juce::Point<double> marqueeAnchor_; // where the box started, as {beat, pitch row}: it scrolls with the notes
    juce::Rectangle<int> marqueeRect_;
    bool marqueeAdditive_ = false;
    std::vector<synth::NoteId> marqueeBaseSelection_;

    // Deferred-deselect, the same trick TimelineClipLaneArea::pendingEmptyClick_ (and, before it,
    // GraphEditor's pendingEmptyCanvasClick) uses: a PLAIN press on empty grid is ambiguous at
    // mouse-down time — it becomes a replace-marquee if it ever moves, and a deselect if it does
    // not — so neither is committed until mouseDrag or mouseUp says which one happened. Only the
    // Select tool ever sets it, and setActiveTool clears it with the rest of the in-flight gesture.
    bool pendingEmptyClick_ = false;

    // ---- Local playhead (fed by TimelinePlayheadOverlay; no timer of our own) ----
    double playheadBeat_ = 0.0;
    int playheadLineX_ = 0;
    bool hasPlayheadX_ = false;
    // See setFollowPlayhead. Off by default.
    bool followPlayhead_ = false;
    FollowMode followMode_ = FollowMode::Page;
    int followPointPercent_ = kDefaultFollowPointPercent;
    // Follow's auto-page branch (setPlayheadBeat) is suspended -- i.e. it never moves rollView_ --
    // until this goes back to false. Set whenever the user changes the horizontal view on their
    // own terms (openClip's fresh fit-to-clip framing counts: a stale follow position from the
    // PREVIOUS clip must not fight the pattern the user just opened) or scrolls/zooms the roll
    // manually; cleared only by an explicit setFollowPlayhead(true), which is the one gesture that
    // says "snap to the playhead now". Without this, follow re-pages on the very next tick after
    // either action, which reads as "the notes editor opens on an empty view" and "scrolling snaps
    // back" respectively -- see setPlayheadBeat's follow branch in PianoRollPainting.cpp.
    bool followSuspended_ = false;

    bool quantiseFlash_ = false;
    bool quantiseLengthFlash_ = false;

    // ---- Scale assist panel ----
    // A child component, always present (addChildComponent — so it starts invisible), toggled by
    // the header's "Scale" button and restored from PropertiesFile in setPropertiesFile. Owned by
    // value: it outlives openClip/closeRoll exactly like the note clipboard, so switching clips
    // never rebuilds it.
    synth::ui::ScaleAssistPanel scalePanel_;
    juce::Rectangle<int> scaleButtonBounds_;
    // Non-owning; may stay null (see setPropertiesFile). Only ever used to persist THIS roll's own
    // "was the panel open" flag — the panel persists its OWN user scales through the same pointer,
    // handed to it directly in setPropertiesFile.
    juce::PropertiesFile* propertiesFile_ = nullptr;

    // ---- Scale-panel slide animation (in/out — see setScalePanelVisible) ----
    // The LOGICAL target (what the header button paints lit and what persists); the VISUAL value below is mid-slide.
    bool scalePanelVisible_ = false;
    // 0 = closed, 1 = open; leftGutterWidth() is the one reader. Pinned to its target by finishScalePanelAnimation()
    // when there is no VBlank (a headless test, a PropertiesFile restore, a clip switch mid-slide).
    float scalePanelOpenProgress_ = 0.0f;
    // The tween's start and end, kept as members so a test can read the start without a running VBlank.
    float scalePanelAnimFrom_ = 0.0f;
    float scalePanelAnimTo_ = 0.0f;
    synth::ui::AnimationDriver scalePanelAnim_;
    // Created on the first real (on-screen) toggle: it is `this`, so it cannot exist before the component.
    std::optional<juce::VBlankAnimatorUpdater> scalePanelVblankUpdater_;
    // Eases a mouse-wheel NOTCH (axis 0 = beats, 1 = rows). Stopped before any other view move.
    synth::ui::WheelScrollRouter wheel_;
    void scrollByWheel(int axis, double amount, bool eased);
    void applyWheelScroll(int axis, double amount);
    // Within the house 160-220 ms spec (docs/layout/animation.md), like MainComponent's kPanelSlideMs.
    static constexpr double kScalePanelAnimMs = 200.0;

    // The edge scroll's clock and the drag's edge intent; each tick runs autoScrollTick(), the seam a test overrides.
    std::unique_ptr<EdgeScrollTimer> autoScrollTimer_;
    void refreshLimitHint();
    std::unique_ptr<synth::ui::SectionLimitHint> limitHint_;

    // ---- Edit tool + its cursor cache ----
    EditTool activeTool_ = EditTool::Select;
    // Indexed by (size_t)EditTool. Built once (lazily, and again after a theme switch) because
    // rasterising six icons into six juce::Images on every mouse move would be exactly the kind of
    // per-frame work the repaint invariant exists to prevent.
    std::array<juce::MouseCursor, kAllEditTools.size()> toolCursors_;
    bool toolCursorsBuilt_ = false;
    // Select-tool only: the resize-zone cursor is installed, so a hover inside the zone does no work.
    bool showingResizeCursor_ = false;

    // ---- Split-tool hover preview (the cut line drawn on the hovered note) ----
    synth::NoteId splitPreviewNote_;
    double splitPreviewBeat_ = 0.0; // clip-relative
    bool hasSplitPreview_ = false;

    // Note clipboard: a MEMBER, so a copy survives switching clips (see copySelectedNotes).
    std::vector<ClipboardNote> noteClipboard_;

    juce::Rectangle<int> backButtonBounds_;
    juce::Rectangle<int> viewSwitchSlot_; // empty until the panel hands it over
    juce::Rectangle<int> drumBackChip_;   // the drum view's Clips chip, handed over with the slot
    bool drumKitTrack_ = false;
    juce::Rectangle<int> quantiseButtonBounds_;       // note STARTS to the grid; an action
    juce::Rectangle<int> quantiseLengthButtonBounds_; // note LENGTHS to the grid; Alt+Q's twin
    juce::Rectangle<int> quantisePitchButtonBounds_;  // note PITCHES into the scale
    juce::Rectangle<int> grooveButtonBounds_;         // the Groove menu (PianoRollGroove.cpp)
    juce::Rectangle<int> functionsButtonBounds_;      // the Functions menu (PianoRollMidiFunctions.cpp)
    // "Show only scale notes": the row filter's primary control (funnel glyph), sharing the scale panel's state.
    juce::Rectangle<int> scaleFilterButtonBounds_;
    juce::Rectangle<int> keysColumnBounds_;
    juce::Rectangle<int> noteGridBounds_;

    // ---- Velocity strip ---- a child component; see PianoRollVelocity.cpp.
    std::unique_ptr<PianoRollVelocityLane> velocityLane_;
    bool velocityLaneVisible_ = true;
    // The strip's remembered height (top-edge drag); clamped afresh at layout, never mutated by it.
    int velocityLaneHeight_ = 0; // set to the lane's default in initVelocityControls()
    // The strip gesture's live values, read by effectiveGeometryFor; empty outside a gesture.
    std::map<synth::NoteId, int> velocityPreview_;
    juce::TextEditor velocityBox_;
    std::unique_ptr<ClipLoopPreview> clipLoop_; // Play clip (PianoRollClipPreview.cpp)
    std::unique_ptr<HearNotes> hearNotes_;
    juce::Rectangle<int> velocityChipBounds_;
    juce::Rectangle<int> humanizeChipBounds_;
    juce::Rectangle<int> velocityGroupBounds_, velocityCaptionBounds_;
    synth::ui::VelocityLaneSlide velocityLaneSlide_; // the strip's open fraction + tween
    juce::Random humanizeRandom_;
    std::unique_ptr<synth::ui::GrooveState> groove_; // the Groove panel and its ghosts (PianoRollGroove.cpp)

    // Which header chip (if any) the pointer is currently over — see updateHeaderButtonHover.
    HeaderButtonId hoveredHeaderButton_ = HeaderButtonId::None;
    std::array<std::unique_ptr<PianoRollHeaderChip>, 10> headerChips_; // indexed by HeaderButtonId - 1
    std::unique_ptr<CardSegmentedSwitch> viewSwitch_;
    std::unique_ptr<HeaderMoreButton> moreButton_;
    void layoutHeaderControls(juce::Rectangle<int> header, juce::Rectangle<int>& canvas, bool narrow);
    void fillMoreMenu(juce::PopupMenu& menu);
    juce::Rectangle<int> menuAnchor(juce::Rectangle<int> chip) const; // the More button's for a chip off the header
    juce::String announcedValueText_;
    bool focusRingForced_ = false;
    void addTestModeProbe();
    std::unique_ptr<juce::Component> testModeProbe_;    // reports the roll's zoom to test mode; no size, no input
    std::unique_ptr<synth::ui::EditorTabWalk> tabWalk_; // set up in PianoRollAccessibility.cpp
    std::unique_ptr<PianoRollFixes> fixes_;             // last: it draws on the controls above

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollComponent)
};

} // namespace synth::ui
