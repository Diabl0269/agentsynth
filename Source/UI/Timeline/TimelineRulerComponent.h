#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelineViewState.h"
#include "Transport/TransportDoc.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace synth {
class TransportService;
}

class AppUndoManager; // Forward declaration (Source/AppUndoManager.h)

namespace synth::ui {
class EdgeScrollTimer;
struct FineRulerLabel;      // UI/Timeline/TimelineZoomDepth.h
enum class TimeDisplayMode; // UI/Timeline/TransportReadout.h
class ReorderCancelKey;
struct FlagPlace; // UI/Timeline/TimelineRulerFlags.h
} // namespace synth::ui

// The bar/beat ruler strip at the top of the timeline panel's lanes region. Owns nothing: it
// references a shared synth::ui::TimelineViewState (the beat<->pixel mapping — zoom/scroll/snap),
// an optional synth::TransportService (time signature + loop state for painting, and the target of
// drag-to-scrub / drag-to-loop) and an optional synth::TimelineDoc (the MARKERS it draws and
// edits). Every one of those pointers may be null (tests, or a build/flag state with no engine
// wired in yet): paint() then shows an empty ruler and the matching mouse interactions are no-ops.
//
// The strip is split horizontally into two interaction zones — top half = loop, bottom half =
// playhead — so both gestures are reachable without a modifier. See the Zone enum below. MARKER
// and tempo flags share the bottom band, laid out so none covers another (TimelineRulerFlags.h), and are hit-tested
// BEFORE the zone split, so a click on a flag drags/renames the marker instead of scrubbing; anything outside a flag
// rect is unchanged.
//
// No animation of its own; its one timer runs only while a drag is held at an edge (a marker, loop
// or scrub drag follows the view, TimelineRulerEdgeScroll.cpp). repaint() is called after an interaction changes
// something this component paints (view-state zoom/scroll, the hovered zone, the hovered marker, or after posting a
// transport command), by TimelinePanelComponent::updateFromTransport's 10 Hz diff when the time signature / loop range
// changed from somewhere else, and by the panel's TimelineDoc::Listener callback when a marker was added, moved,
// renamed, recoloured or removed. There is deliberately NO polling of the doc: a marker only changes as the result of a
// mutation, and that mutation already notifies. The moving position line is a separate topmost overlay drawn over this
// strip and the lanes below it — see TimelinePlayheadOverlay.
namespace synth::ui {

// ---- Adaptive ruler density (pure; paint() and the tests below share it) ----
//
// Cubase's ruler shows three bands as you zoom in, and the SNAP division has no say in any of them
// — the ruler is a bars/beats reference, not a picture of the current grid (a 1/16 snap on a
// zoomed-out arrangement would otherwise turn the strip into a grey smear). The bands:
//   1. far out  — bar lines + bar numbers only (bar numbers themselves thin out by powers of two,
//                 see paint()'s labelEveryNBars);
//   2. mid      — short beat ticks appear between the bar lines;
//   3. close in — those beats also get a small dim "bar.beat" label ("80.2", "80.3").
//
// The two thresholds below are the band edges, in pixels per BEAT (a beat is always a quarter note
// here). Deterministic and font-independent — the same reason the bar-label stride is computed from
// a constant rather than from measured text: the guard tests must mean the same thing on every
// platform.
constexpr double kMinBeatTickSpacingPx = 8.0;   // under this, beat ticks are noise beside the bar lines
constexpr double kMinBeatLabelSpacingPx = 48.0; // "80.2" needs this much room before it earns its place

// ---- Marker flags (pure geometry; paint() and hit-testing share it) ----
//
// A flag is a small filled tab in the strip's own MARKER BAND — a dedicated sub-band along the
// bottom edge, below the bar/beat numbers row — anchored at the marker's beat and running right,
// with a full-height 1 px stem at the beat itself so the exact position stays readable when the
// label is clipped.
//
// THE BAND IS WHY: flags used to be drawn in the lower half of the strip, which is where the bar
// numbers are vertically centred, so a marker at beat 4 sat on top of the "4". The numbers row and
// the marker band now tile the strip's height instead of overlapping it — `rulerLabelRowHeight()`
// is the height the numbers are centred in, and everything below it belongs to markers. A bar
// number is never covered; the stem is the one thing that crosses the boundary, deliberately,
// because it is what names the exact beat.
//
// The flag's WIDTH is derived from the label's character COUNT, never from measured text: the
// clickable rect and the painted rect are the same rect (see markerFlagWidthFor), and a
// font-measured width would make a hit-test assertion mean something different on every platform —
// the same reason the bar-label stride above is computed from a constant.
constexpr float kMarkerFlagHeight = 13.0f;
// The band the flags live in: the flag plus the 1 px hairline the strip draws along its bottom
// edge, which the band sits clear of.
constexpr float kMarkerBandHeight = kMarkerFlagHeight + 1.0f;

/** The height the bar/beat NUMBERS are centred in: everything above the marker band. Pure, and the
 *  ONE place the split lives — paint() centres its labels in it and buildMarkerFlags() starts the
 *  band where it ends, so a number and a flag can never be handed overlapping rows.
 *
 *  The band is carved only while at least `kMinNumbersRowHeight` is left for the numbers; below that
 *  the whole strip stays the numbers row (there is nothing left worth protecting, and a flag taller
 *  than its own strip would be worse than an overlapping one). */
constexpr float kMinNumbersRowHeight = 8.0f;

inline float rulerLabelRowHeight(int componentHeight) noexcept {
    const float full = (float)juce::jmax(0, componentHeight);
    return full - kMarkerBandHeight >= kMinNumbersRowHeight ? full - kMarkerBandHeight : full;
}
// 2 px, not a hairline: this is the line that actually locates a marker on screen, and at 1 px in
// the marker's own colour it disappeared against the bar lines it crosses.
constexpr float kMarkerStemWidth = 2.0f;
constexpr float kMarkerFlagPadX = 4.0f;
constexpr float kMarkerCharWidthPx = 6.0f; // nominal advance for the 11 pt label font
constexpr float kMarkerMinFlagWidth = 12.0f;
constexpr float kMarkerMaxFlagWidth = 160.0f;
// Matches the bar-number font: a marker label is a name the user typed and has to be as readable as
// the ruler's own numbers, not a footnote.
constexpr float kMarkerFlagFontHeight = 11.0f;

/** The label colour for a flag filled with `flagColour` — black or white, whichever the fill's own
 *  luminance leaves readable. Deliberately MAXIMUM contrast rather than
 *  `PianoRollComponent::labelColourFor`'s `contrasting(0.7f)`: a marker colour is arbitrary user
 *  data and the label sits at 11 pt inside a 13 px tab, so anything less than black-or-white loses
 *  legibility on the mid-tones. Pure and static so a test can assert both branches directly. */
inline juce::Colour markerLabelColourFor(juce::Colour flagColour) noexcept {
    return flagColour.getPerceivedBrightness() > 0.5f ? juce::Colours::black : juce::Colours::white;
}

/** The flag width for a label of `textLength` characters — clamped so an empty label still has a
 *  grabbable tab and a pathological one cannot swallow the strip. Pure and font-independent. */
inline float markerFlagWidthFor(int textLength) noexcept {
    const float wanted = 2.0f * kMarkerFlagPadX + (float)juce::jmax(0, textLength) * kMarkerCharWidthPx;
    return juce::jlimit(kMarkerMinFlagWidth, kMarkerMaxFlagWidth, wanted);
}

struct RulerTickPlan {
    bool drawBeatTicks = false;
    bool drawBeatLabels = false;
};

/** What the ruler draws BETWEEN bar lines at this zoom. `beatsPerBar` matters only for the
 *  degenerate one-beat-or-shorter bar: there are then no non-bar beats to mark at all, and drawing
 *  a "tick" on top of every bar line would just thicken it. Labels imply ticks by construction —
 *  a label with no tick to sit against would float. */
inline RulerTickPlan rulerTickPlanFor(double pixelsPerBeat, double beatsPerBar) noexcept {
    RulerTickPlan plan;
    if (!(pixelsPerBeat > 0.0) || !(beatsPerBar > 1.0))
        return plan;
    plan.drawBeatTicks = pixelsPerBeat >= kMinBeatTickSpacingPx;
    plan.drawBeatLabels = plan.drawBeatTicks && pixelsPerBeat >= kMinBeatLabelSpacingPx;
    return plan;
}

class RestoredColourGlide;
struct TweenColour;
template <typename T>
class KeyedTween;

class TimelineRulerComponent
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    // Which interaction the pointer's height in the strip selects. Top half drives the loop
    // range, bottom half drives the playhead. Decided once from the mouseDown y and held for the
    // whole gesture — a drag is free to leave the band it started in.
    enum class Zone { Loop, Playhead };

    // How the loop brace paints. A RANGE exists whenever loopEnd > loopStart, independently of
    // whether looping is armed: disarming dims the brace instead of hiding it, so the locators stay
    // visible (and clickable — see mouseUp) once set.
    enum class BraceState { None, Inactive, Active };

    explicit TimelineRulerComponent(TimelineViewState& viewState);
    ~TimelineRulerComponent() override;

    /** A drag held at an edge scrolled the shared view: the owner repaints what shows it. */
    std::function<void()> onViewScrolledByDrag;
    bool isEdgeScrollRunningForTest() const noexcept;
    void tickEdgeScrollForTest();
    /** The Esc a real drag receives from the window (cancels a marker or loop drag); false when idle. */
    bool sendEscapeForTest();

    void setTransport(synth::TransportService* transport) noexcept {
        transport_ = transport;
        syncTempoChips();
        adoptPunchState();
    }
    synth::TransportService* getTransport() const noexcept { return transport_; }

    /** The unit the strip reads in at every zoom, the same choice as the transport readout's; a change cross-fades. */
    void setTimeDisplayMode(TimeDisplayMode mode);
    TimeDisplayMode getTimeDisplayMode() const noexcept { return displayMode_; }
    /** A pick from the strip's menu; the owner sets it on the transport readout, which hands it back here. */
    std::function<void(TimeDisplayMode)> onTimeDisplayModeChosen;
    /** How much of each unit shows, for whatever draws lines from the same ticks as this strip. */
    struct UnitMix {
        float musical = 1.0f; // bar numbers and musical ticks; clock ticks and times alone take the rest
        float beside = 0.0f;  // clock times beside the bar numbers
        float time() const noexcept { return 1.0f - musical; }
    };
    UnitMix getUnitMix() const noexcept { return unitMix_; }
    /** The ticks finer than a beat moved or faded without the view moving: the owner repaints its grid. */
    std::function<void()> onFineTicksChanged;
    /** The owner's transport poll: repaints when the tempo map the clock times are read from has changed. */
    void refreshClockLabels();
    bool isUnitFadingForTest() const noexcept { return unitAnim_.isRunning(); }
    void stepUnitFadeForTest(double ms) { unitAnim_.stepForTest(ms); }
    void completeUnitFadeForTest() { unitAnim_.completeForTest(); }
    /** The right-click menu for `position`: its tempo change, and the unit the strip reads in. */
    juce::PopupMenu buildRulerMenu(synth::TempoPosition position);

    // ---- Markers ----
    //
    // Non-owning, may be null (no doc wired yet — the strip then draws no flags and every marker
    // gesture is inert). Set/cleared by TimelinePanelComponent::setTimelineDoc, which also repaints
    // this strip from its TimelineDoc::Listener callback: this component never listens to the doc
    // itself and never polls it.
    void setTimelineDoc(synth::TimelineDoc* doc) {
        doc_ = doc;
        cancelMarkerRename(); // an in-flight rename names a marker in the OLD doc
        draggingMarker_ = {};
        hoveredMarker_ = {};
        flagResting_.clear(); // another song lands without motion
        adoptMarkers();
        repaint();
    }
    synth::TimelineDoc* getTimelineDoc() const noexcept { return doc_; }

    /** Non-owning, may stay null: every marker mutation then applies directly, off the undo stack. */
    void setUndoManager(AppUndoManager* undoManager) noexcept;
    /** Reads every marker colour from the doc, once per doc notification. */
    void syncMarkerColours();
    /** The colour marker `id` is drawn in; trails `resting` while an undo glides. */
    juce::Colour getDrawnMarkerColour(synth::MarkerId id, juce::Colour resting) const;
    /** Called on every frame of a marker colour glide or fade (the panel repaints the stems). */
    std::function<void()> onMarkerColourGlideFrame;
    /** Tests: the glide (keyed by marker id) and its clock. */
    synth::ui::RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }

    /** Where the marker colour picker's favourites shelf persists to; null keeps it in memory for the popup. */
    void setPropertiesFile(juce::PropertiesFile* props) noexcept { propertiesFile_ = props; }

    /** One marker's flag, in this component's coordinates. THE single enumeration paint() and
     *  markerAt() both walk — computing them separately is how a drawn flag drifts from the
     *  clickable one (the same rule GraphEditor::buildVisibleCables exists to enforce for wires). */
    struct MarkerFlag {
        synth::MarkerId id;
        double beat = 0.0;
        juce::Rectangle<float> bounds; // the painted AND clickable tab
        juce::Colour colour;
        juce::String text;
        juce::String shown;   // the label as it fits the tab now
        float anchorX = 0.0f; // the beat: the stem stands here, the tab may start right of it
        float alpha = 1.0f;   // how far the flag is shown, 0 to 1 (drawnMarkerFlags)
        bool leaving = false; // its marker is gone and the flag is fading out: never clickable
    };

    /** Every marker whose flag intersects the visible strip, in doc (beat, id) order. Empty with no
     *  doc, no markers, or a zero-width component. The marker being dragged reports its PREVIEW
     *  beat, so the flag under the cursor is the one the drop will commit. */
    std::vector<MarkerFlag> buildMarkerFlags() const;
    /** The flags as they are painted now: buildMarkerFlags() with each one's fade, and the removed ones still fading.
     */
    std::vector<MarkerFlag> drawnMarkerFlags() const;
    /** Re-reads the markers after an edit, fading flags in and out. Call before viewChanged(). */
    void syncMarkerFades();
    /** A marker's stem through the lanes: where it stands and its colour, faded like its flag. */
    struct MarkerStem {
        double beat = 0.0;
        juce::Colour colour;
    };
    std::vector<MarkerStem> drawnMarkerStems() const;
    void stepMarkerFadesForTest(double ms);

    /** The marker whose flag contains `pos`, or an invalid id. Topmost wins: flags are walked back
     *  to front so an overlapping pair resolves to the one actually drawn on top. */
    synth::MarkerId markerAt(juce::Point<float> pos) const;

    /** What a marker's right-click menu can ask for. Rename and ChangeColour are deliberately INERT
     *  here (they open an editor / a picker rather than mutating, and neither has a headless
     *  meaning) — the enum exists so the menu's whole vocabulary is enumerable and a test can
     *  assert those two choices mutate nothing. The commit paths are renameMarker() and the
     *  picker's own onCommit; see TimelineClipLaneArea::ClipContextChoice for the same split. */
    enum class MarkerContextChoice { Rename, ChangeColour, Delete };

    /** Headless seam for the right-click menu (juce::PopupMenu::showMenuAsync does not run in a
     *  test process). Mirrors TimelineClipLaneArea::applyClipContextChoice. */
    void applyMarkerContextChoice(synth::MarkerId id, MarkerContextChoice choice);

    /** Commits a rename as ONE undo step. A `newText` over TimelineDoc::kMaxMarkerTextLength is
     *  refused by the doc, which leaves the old label in place. */
    void renameMarker(synth::MarkerId id, const juce::String& newText);

    /** Opens the inline rename editor over the marker's flag. A no-op when the id doesn't resolve
     *  or the flag isn't on screen. */
    void beginRenameMarker(synth::MarkerId id);

    /** The live rename editor, or nullptr. Test seam: a headless test types into it directly. */
    juce::TextEditor* getMarkerRenameEditorForTest() const noexcept { return renameEditor_.get(); }

    /** Builds the colour picker with the EXACT onPreview/onCommit callbacks the real right-click
     *  path uses, without launching a juce::CallOutBox — mirrors
     *  TimelineTrackHeaderComponent::createColourPickerForTest(). Null when `id` doesn't resolve. */
    std::unique_ptr<synth::ui::ColourPickerPopup> createMarkerColourPickerForTest(synth::MarkerId id);

    /** The marker a drag is in flight on (invalid when none), and the snapped beat it would commit
     *  to. Test seams — no OS mouse source exists headlessly. */
    synth::MarkerId getDraggingMarkerForTest() const noexcept { return draggingMarker_; }
    double getMarkerDragBeatForTest() const noexcept { return markerDragBeat_; }
    synth::MarkerId getHoveredMarkerForTest() const noexcept { return hoveredMarker_; }

    // While the piano roll is open it maps beats to x through its OWN zoom/scroll, so this strip
    // would otherwise label bars that have nothing to do with what is on screen below it.
    // TimelinePanelComponent hands the roll's view state here (plus the roll's keys-gutter width
    // as a pixel offset, since the roll's grid starts that far right of this strip's x == 0) on
    // openPianoRoll(), and clears it (nullptr) on close. Everything — labels, ticks, the loop
    // brace, drag-to-loop and drag-to-scrub — follows the override, so the ruler stays a truthful,
    // interactive ruler over the roll. The SNAP division still comes from the shared view state
    // (there is only one snap setting).
    void setMappingOverride(const TimelineViewState* view, int xOffsetPx) noexcept {
        overrideView_ = view;
        overrideOffsetPx_ = xOffsetPx;
        viewChanged();
    }
    bool hasMappingOverrideForTest() const noexcept { return overrideView_ != nullptr; }
    // The offset an installed override is currently using — what a test asserts against directly
    // rather than inferring it from painted tick positions (0 with no override installed, though
    // hasMappingOverrideForTest() is what actually gates whether that 0 means anything).
    int getMappingOverrideOffsetForTest() const noexcept { return overrideOffsetPx_; }

    // ---- Tempo and time signature changes (TimelineRulerTempo.cpp) ----
    /** One change's flag, painted and clickable, in this component's coordinates. */
    struct TempoChip {
        synth::TempoPosition position;
        juce::Rectangle<float> bounds; // the stem at its left edge and the pennant after it
        juce::String text;             // the tempo and time signature in full
        int slope = 0;                 // +1 speeding up into the change, -1 slowing down, 0 a jump
        bool glyph = false;            // the tempo glyph has room
        float dash = 0.0f;             // how far the stem is dashed, 0 to 1 (a ramp arriving)
        float alpha = 1.0f;            // how far the flag itself is shown (drawnTempoChips)
        float anchorX = 0.0f;          // the beat
        juce::String shown;            // the text as it fits the pennant now; empty when only the stem has room
    };
    /** Every change whose flag is in view, along the song, as it rests. */
    std::vector<TempoChip> buildTempoChips() const;
    /** The flags as they are painted now, those fading out included. An edit the fades have not taken in yet
     *  (syncTempoChips) does not show, so a repaint in between never flashes the finished state. */
    std::vector<TempoChip> drawnTempoChips() const;
    /** The change whose flag is at `pos`, if any. */
    std::optional<synth::TempoPosition> tempoChipAt(juce::Point<float> pos) const;
    /** Re-reads the song's changes after an edit, fading flags in and out. */
    void syncTempoChips();
    /** Takes the song's flags and ramp slopes as they are, with no fade (the first look at a loaded song). */
    void adoptTempoChips();
    void stepTempoChipFadesForTest(double ms);
    /** The view scrolled or zoomed, or a flag moved: flags ease to the room they now have, and the strip repaints. */
    void viewChanged();
    void stepFlagMotionForTest(double ms);
    juce::String getTooltip() override;
    void resized() override;
    /** Opens the editor for the change at `position`, or for a new one there; nothing without a transport. */
    void openTempoEditor(synth::TempoPosition position);
    void openTempoEditorAtPlayhead();
    void removeTempoChange(synth::TempoPosition position);

    // ---- Punch range (TimelineRulerPunch.cpp; docs/timeline/punch.md) ----
    //
    // Two flags in the marker band, "In" (its tab to the right of its line) and "Out" (to the left), over a faint wash
    // of the range. They are the transport document's punch range, drawn red like the Record button; with punch off
    // they stay, greyed like a disarmed loop brace. A drag moves one, snapped through the shared view state, and the
    // transport poll records the move as one undo step. A click on a greyed flag switches punch on, Cmd+click on one
    // switches it off, Esc mid-drag puts the flag back. A change that did not come from the flag's own drag (a key,
    // undo, a project load) glides the flags there.
    enum class PunchEdge { In, Out };
    struct PunchFlag {
        PunchEdge edge = PunchEdge::In;
        double beat = 0.0;
        juce::Rectangle<float> bounds; // the painted AND clickable tab
        juce::String text;
        float level = 0.0f; // 1 = greyed (punch off), 2 = lit; the drawn one rides the tween between them
    };
    /** The flags at their RESTING beats (the drawn ones trail them while a glide runs); empty with no range. */
    std::vector<PunchFlag> buildPunchFlags() const;
    std::optional<PunchEdge> punchFlagAt(juce::Point<float> pos) const;
    /** Re-reads the transport's punch range and glides the flags to it; the panel's poll calls it, and a gesture of
     *  this strip never needs to (a drag moves the flags itself). */
    void syncPunchFlags();
    /** The key that toggles punch, shown in the flags' tooltip ("Ctrl+P"); empty when unbound. */
    void setPunchShortcut(const juce::String& toggleKey);
    std::optional<PunchEdge> getDraggingPunchForTest() const noexcept { return draggingPunch_; }
    std::optional<PunchEdge> getHoveredPunchForTest() const noexcept { return hoveredPunch_; }
    /** Tests: the glide (keys 0 = In, 1 = Out; a point's x is the beat, its y the level) and its clock. */
    KeyedTween<juce::Point<float>>& punchGlide() noexcept { return *punchTween_; }

    void paint(juce::Graphics& g) override;

    // Loop zone (top half): press-drag-release sets the loop to the snapped
    // [min(anchor, current), max(anchor, current)] range; a click with no drag does NOTHING unless
    // it lands on a DIMMED brace, which re-arms that range (the inverse of the Cmd+click that
    // disarmed it) — a stray click anywhere else in this half still can't destroy an existing loop.
    // Playhead zone (bottom half): mouseDown seeks immediately and every mouseDrag keeps seeking, so
    // the cursor follows the mouse. Cmd+click toggles looping off from either zone. See
    // TimelineRulerComponent.cpp for the throttle that keeps both drag paths from flooding
    // TransportService's command FIFO.
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    /** Double-click ON A MARKER FLAG opens the inline rename editor — the discoverable path to a
     *  rename, next to the right-click menu's "Rename…" rather than replacing it. Scoped to flag
     *  hits: the ruler had NO double-click handler before this, so off a flag the gesture stays
     *  exactly what it was (two ordinary clicks, i.e. a seek or the start of a loop drag). */
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    // Hover affordance only: sets the per-zone mouse cursor and paints a faint band over the
    // hovered half. Repaints only when the hovered zone actually changes.
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

    // Pure: what paint() draws for this loop trio. The ONE place the rule lives — paint() and the
    // test seam below both call it, so a drawn brace and an asserted state can't diverge.
    static BraceState braceStateFor(bool looping, double loopStartBeat, double loopEndBeat) noexcept;
    // The colour each state paints in. Inactive is deliberately the muted TEXT colour rather than a
    // faded accent: the hover band is already accent at 10%, so a dimmed accent would still read as
    // lit over it.
    static juce::Colour braceColourFor(BraceState state, juce::Colour accent, juce::Colour textMuted) noexcept;
    // The brace state for the CURRENT transport (None with no transport at all).
    BraceState getBraceStateForTest() const noexcept;

    // Which zone the pointer is over; nullopt when the pointer is not over the strip.
    std::optional<Zone> getHoveredZoneForTest() const noexcept { return hoveredZone_; }
    // The zone the in-flight (or most recent) gesture is locked to.
    Zone getGestureZoneForTest() const noexcept { return gestureZone_; }
    // How many locateBeat() calls the scrub path has actually posted — proves the dedupe throttle.
    int getSeekPostCountForTest() const noexcept { return seekPostCount_; }

protected:
    /** Opens the marker's right-click menu (Rename… / Change colour… / Delete). The default
     *  implementation builds a `juce::PopupMenu` and shows it with `showMenuAsync`.
     *
     *  A protected virtual for the same reason `PianoRollComponent::promptExtendClipToFitNotes` and
     *  `requestRepaintStrip` are: this creates a REAL top-level window, and a display-less CI runner
     *  has no display for JUCE to position it on — `MenuWindow::calculateWindowPos` calls
     *  `getParentArea`, `getDisplayForPoint` returns null there, and the positioning maths
     *  dereferences it (SIGSEGV on the Linux Debug coverage job, green on macOS/Windows where a
     *  display exists). A headless test therefore overrides this, records the request and the marker
     *  id it was asked for, and asserts through `applyMarkerContextChoice` — never through a real
     *  window. Production behaviour is unchanged.
     *
     *  `id` is CAPTURED here and carried into every menu item, so each acts on the marker that was
     *  right-clicked rather than on whatever is under the pointer when the item is finally chosen. */
    virtual void openMarkerContextMenu(synth::MarkerId id);

private:
    // ---- Markers ----
    // The ONE undo seam every marker mutation goes through: with a manager installed the mutation
    // is one recordTimelineChange step, without one it applies directly. Same shape as
    // TimelineTrackHeaderComponent::performEdit.
    void performMarkerEdit(const std::function<void()>& mutation);
    std::unique_ptr<synth::ui::ColourPickerPopup> buildMarkerColourPicker(synth::MarkerId id);
    void finishMarkerRename(bool commit);
    void cancelMarkerRename() { finishMarkerRename(false); }
    void setHoveredMarker(synth::MarkerId id);
    // The ONE place the mouse cursor is decided, called by both hover setters: a marker flag is the
    // smaller, more specific target sitting inside a zone, so it wins. Split out because each
    // setter only fires on ITS own change, and a zone change while the pointer sits inside a flag
    // would otherwise leave the zone's cursor showing over a draggable marker.
    void applyHoverCursor();
    // True when the press was consumed by a marker (a drag started, or a context menu opened), in
    // which case the loop/playhead gesture below it must not also run.
    bool handleMarkerMouseDown(const juce::MouseEvent& e);
    void paintMarkers(juce::Graphics& g) const;
    // What the strip reads in (TimelineRulerClock.cpp).
    std::vector<FineRulerLabel> musicalFineLabels(double beatsPerBar) const;
    void paintFineTicks(juce::Graphics& g, double beatsPerBar) const;
    void paintFineLabels(juce::Graphics& g, const std::vector<FineRulerLabel>& labels, float amount, int labelRowHeight,
                         const juce::Font& font, juce::Colour labelColour) const;
    void paintClockLabels(juce::Graphics& g, double beatsPerBar, int labelRowHeight, const juce::Font& barFont,
                          const juce::Font& beatFont, juce::Colour labelColour) const;

    void paintTempoChips(juce::Graphics& g) const;
    void paintChipStem(juce::Graphics& g, const TempoChip& chip, juce::Colour colour) const;

    // The flag row (TimelineRulerFlagLayout.cpp).
    struct FlagItem;
    struct FlagRow {
        std::vector<MarkerFlag> markers;
        std::vector<TempoChip> tempo;
    };
    std::vector<FlagItem> flagItems(bool drawn) const;
    std::vector<juce::Range<float>> flagObstacles() const;
    static std::vector<FlagPlace> placeItems(const std::vector<FlagItem>& items,
                                             const std::vector<juce::Range<float>>& obstacles);
    FlagRow layoutFlagRow(bool drawn) const;
    void addLeavingFlags(std::vector<FlagItem>& items, std::vector<FlagPlace>& places) const;
    void addLeavingMarkers(std::vector<FlagItem>& items, std::vector<FlagPlace>& places) const;
    void fillFlagRow(FlagRow& row, const std::vector<FlagItem>& items, const std::vector<FlagPlace>& places) const;
    void settleFlags();
    static juce::String tempoText(double bpm);
    static juce::String tempoFlagText(const synth::TempoChange& change);
    /** Every how many bars a number is drawn, without and with the clock times beside them (TimelineRulerClock.cpp). */
    struct LabelStride {
        juce::int64 plain = 1, withClock = 1;
    };
    LabelStride labelStrideFor(double beatsPerBar) const;
    /** One bar's number (and, in Both, its clock time) at `x`, faded as the stride and the units come and go. */
    void paintBarLabel(juce::Graphics& g, juce::int64 bar, double barBeat, int x, int labelRowHeight,
                       LabelStride stride, juce::Colour numberColour,
                       const std::function<bool(int x, int width)>& covered) const;
    void syncRampGlyphs();
    std::map<synth::TempoPosition, juce::String> currentChipTexts() const;
    std::map<synth::TempoPosition, int> currentRampSlopes() const;
    void setHoveredTempoChip(std::optional<synth::TempoPosition> position);
    bool handleTempoMouseDown(const juce::MouseEvent& e);
    void openTempoMenu(synth::TempoPosition position);
    Zone zoneAtY(float y) const noexcept;
    // The beat<->x mapping every paint/gesture site goes through: the shared view state normally,
    // the override (offset by overrideOffsetPx_) while one is installed.
    double mapBeatToX(double beat) const noexcept;
    double mapXToBeat(double x) const noexcept;
    double mapPixelsPerBeat() const noexcept;
    double mapFirstVisibleBeat() const noexcept;
    double snappedBeatAtX(double x) const noexcept;
    double snappedBeatInView(double x, double grab = 0.0, double reservePx = 0.0) const noexcept;
    double currentBeatsPerBar() const noexcept;
    void postLoopIfChanged(double x);
    void postSeekIfChanged(double x);
    void previewMarkerAt(double x);

    // Punch flags (TimelineRulerPunch.cpp).
    bool handlePunchMouseDown(const juce::MouseEvent& e);
    void previewPunchAt(double x);
    void finishPunchDrag(bool moved);
    void cancelPunchDrag();
    void paintPunch(juce::Graphics& g) const;
    void paintPunchWash(juce::Graphics& g) const;
    void setHoveredPunch(std::optional<PunchEdge> edge);
    void adoptPunchState();
    juce::Rectangle<float> punchTabBounds(PunchEdge edge, double beat) const;

    // Edge scroll and Esc (TimelineRulerEdgeScroll.cpp).
    bool dragFollowsView() const noexcept;
    void trackDrag(juce::Point<int> pointer);
    void edgeScrollTick();
    void endDrag();
    void cancelDrag();
    // Re-arms an existing-but-disabled loop when a no-drag loop-zone click lands inside its span.
    // Inert in every other case (looping already on, no range, click outside the brace).
    void reArmLoopIfClickOnInactiveBrace(const juce::MouseEvent& e);
    void setHoveredZone(std::optional<Zone> zone);

    TimelineViewState& viewState_;
    synth::TransportService* transport_ = nullptr;

    // Non-owning; set/cleared by the panel around the piano roll's open/close (see
    // setMappingOverride). The pointee outlives the override window — both live on the panel.
    const TimelineViewState* overrideView_ = nullptr;
    int overrideOffsetPx_ = 0;

    // Gesture state (message thread only; mouseDown/mouseDrag/mouseUp are always dispatched from
    // there). gestureZone_ is latched in mouseDown.
    Zone gestureZone_ = Zone::Playhead;
    double dragAnchorBeat_ = 0.0;
    // Sentinel (never a valid posted beat, since every posted beat is clamped to >= 0) meaning
    // "nothing posted yet this gesture".
    double lastPostedLoopStart_ = -1.0;
    double lastPostedLoopEnd_ = -1.0;
    double lastPostedSeekBeat_ = -1.0;
    int seekPostCount_ = 0;
    TimeDisplayMode displayMode_{}; // Bars
    UnitMix unitMix_;
    std::optional<synth::TransportDoc> clockDoc_; // the tempo map the painted times came from
    juce::VBlankAnimatorUpdater unitUpdater_{this};
    AnimationDriver unitAnim_;
    bool zoneDragging_ = false; // a loop or scrub gesture is live (press to release)
    struct LoopBefore {
        double start = 0.0, end = 0.0;
        bool looping = false;
    };
    LoopBefore loopBefore_; // what Esc puts back on a loop drag
    std::unique_ptr<EdgeScrollTimer> edgeScroll_;
    std::unique_ptr<ReorderCancelKey> cancelKey_;

    std::optional<Zone> hoveredZone_;

    // ---- Markers (message thread only, like every other gesture member here) ----
    synth::TimelineDoc* doc_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    std::unique_ptr<synth::ui::RestoredColourGlide> colourGlide_;
    std::map<std::int64_t, juce::Colour> knownMarkerColours_; // at the last sync
    // What a marker's flag looked like at the last sync, so a removed one can fade out where it stood.
    struct ShownMarker {
        double beat = 0.0;
        juce::String text;
        juce::Colour colour;
        juce::Point<float> place; // offset and width beside its beat
    };
    std::map<std::int64_t, ShownMarker> knownMarkers_, leavingMarkers_;
    std::unique_ptr<KeyedTween<TweenColour>> markerFade_;
    void adoptMarkers();
    ShownMarker shownMarker(const synth::Marker& marker) const;
    juce::PropertiesFile* propertiesFile_ = nullptr;

    // The marker a drag is in flight on, its snapped preview beat, and the beat offset between the
    // pointer and the marker at grab time (so the flag doesn't jump to sit under the cursor).
    synth::MarkerId draggingMarker_;
    double markerDragBeat_ = 0.0;
    double markerDragGrabOffsetBeats_ = 0.0;
    // A press that never moved commits nothing — the same rule PanelResizeHandle follows,
    // so a stray click on a flag can't quietly re-snap the marker it landed on.
    bool markerDragMoved_ = false;

    synth::MarkerId hoveredMarker_;

    // The punch range's flags: one in flight under the pointer, what the transport held before the drag (Esc puts it
    // back), what is drawn from (`punchResting_`, one point per edge: x the beat, y the level) and the glide between.
    struct PunchState {
        double start = 0.0, end = 0.0;
        bool on = false;
        bool operator==(const PunchState&) const = default;
    };
    std::optional<PunchEdge> draggingPunch_;
    std::optional<PunchEdge> hoveredPunch_;
    PunchState punchBefore_;
    double punchGrabOffsetBeats_ = 0.0;
    bool punchDragMoved_ = false;
    PunchState punchKnown_;
    juce::Point<float> punchResting_[2];
    std::unique_ptr<KeyedTween<juce::Point<float>>> punchTween_;
    juce::String punchShortcut_;

    // Tempo flags, each known by its change's position: the hovered and pressed one, and what was last shown, for the
    // fades.
    std::optional<synth::TempoPosition> hoveredTempo_, pressedTempo_;
    std::unique_ptr<KeyedTween<TweenColour>> chipFade_;
    std::map<synth::TempoPosition, juce::String> knownChips_, leavingChips_;
    bool chipsKnown_ = false; // before the first look at the song its flags are drawn as they are
    std::map<synth::TempoPosition, int> rampSlopes_, fadingSlopes_; // the ramps' slopes, now and fading out
    // Every flag's easing size and place beside its beat (a point: offset, width), and where each last rested.
    std::unique_ptr<KeyedTween<juce::Point<float>>> flagTween_;
    std::map<std::int64_t, juce::Point<float>> flagResting_;

    // The inline rename editor (see beginRenameMarker) — null when no rename is open.
    std::unique_ptr<juce::TextEditor> renameEditor_;
    synth::MarkerId renamingMarker_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineRulerComponent)
};

} // namespace synth::ui
