#pragma once

#include "Transport/TransportService.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Graph/PickTargetOverlay/PickCandidate.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/NonModalLabel.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Timeline/SongKeyField.h"
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace synth {
class Metronome; // Forward declaration (Source/Transport/Metronome.h)
class TapTempo;  // Transport/TapTempo.h
} // namespace synth

// TimelineTransportBar — play/stop/record/loop + BPM/time-signature editors + the bar:beat
// readout, hosted at the LEFT of the timeline panel's transport-bar strip (the snap combo stays
// at the right — see TimelinePanelComponent::resized()).
//
// Owns no transport state of its own: a non-owning synth::TransportService* is the only thing it
// talks to for play/stop/loop/bpm/time-sig commands, read fresh at the moment of each click or
// edit rather than cached. The panel's EXISTING 10 Hz poll
// (TimelinePanelComponent::updateFromTransport) is the only thing that ever calls this bar's own
// updateFromTransport(): no timer here, no per-frame repaint. It resyncs button visuals and
// BPM/time-sig label text from the snapshot, and refreshes the position readout (bars, clock time or both),
// string-diffed so an unchanged tick repaints nothing.
//
// Recording is the one control this bar is NOT authoritative over: starting a take requires an
// armed MIDI track, which only MainComponent can see. onRecordToggled reports the user's INTENT;
// the owner decides whether it actually happens and calls setRecordingState() with the real
// outcome — see docs/architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step
// (MidiRecorder wiring entry).
//
// No SVG assets: the transport glyphs (return to start, play/stop, record, loop, punch, metronome) are drawn as plain
// juce::Path/juce::Rectangle shapes in GlyphButton::paintButton, each inside a centred square with
// generous inset (see GlyphButton). Record engaged is the one theme-independent colour on the bar —
// see kRecordRedArgb.
//
// Metronome + count-in: `metronomeButton_` is a direct on/off toggle (no owner-side veto, unlike
// record) with a side menu: its corner notch, a corner press or a held press opens the options popover, which also
// holds the count-in ("Off"/"1 bar"/"2 bars", read by MainComponent's record flow at the moment Record is clicked).
// Both persist themselves via setApplicationProperties.
namespace synth {
struct MetronomeOptions; // Transport/MetronomeOptions.h, included by the .cpps: this header is wide
}

namespace synth::ui {

class FineDrag;                   // UI/Controls/FineDrag/FineDrag.h, included by the .cpp: this header is wide
class PopoverSlot;                // UI/Layout/PopupHost.h
class TransportReadout;           // UI/Timeline/TransportReadout.h
enum class TimeDisplayMode : int; // the same header
class SideMenuGesture;            // UI/Chrome/ToolbarButton/SideMenuMark.h

// "Record also starts playback" (default ON): the Settings key, read at use time by the record flow and the tooltip.
inline constexpr const char* kRecordStartsPlaybackKey = "recordStartsPlayback";
/** Whether picking a timeline tool shows its name in the status bar (default ON); same string as the Preferences
 * switch. */
inline constexpr const char* kTimelineToolHintKey = "timelineToolHint";
/** The position readout's display mode ("bars", "time" or "both"; default bars). */
inline constexpr const char* kTimeDisplayModeKey = "transportTimeDisplay";

class TimelineTransportBar : public juce::Component {
public:
    TimelineTransportBar();
    ~TimelineTransportBar() override;

    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

    // Non-owning; may be null (tests, or before the panel finishes wiring) — every command below
    // is then a no-op, matching TimelineRulerComponent/TimelinePlayheadOverlay's own null contract.
    void setTransport(synth::TransportService* transport) noexcept {
        transport_ = transport;
        songKeyField_.setTransport(transport);
    }
    synth::TransportService* getTransport() const noexcept { return transport_; }

    // THE drive seam, called from TimelinePanelComponent::updateFromTransport (which is itself
    // driven by MainComponent's existing 10 Hz timer) — never any faster. See the class comment.
    void updateFromTransport(const synth::TransportService::PositionSnapshot& snapshot);

    // The record button's click reports intent only — see the class comment. `true` means "please
    // start a take", which the owner may immediately refuse (no armed track); `false` always means
    // "stop and commit".
    std::function<void(bool)> onRecordToggled;

    // THE authoritative setter for the record button's visual state — the ONLY thing that ever
    // calls setToggleState on it. Idempotent: juce::Button's own setToggleState is already a no-op
    // (repaint-wise) when the state isn't actually changing.
    void setRecordingState(bool recording) noexcept;
    /** Record is engaged but nothing is recorded yet (a take that waits for Play or for the punch-in): the button stays
     *  toggled on, so a press cancels, and shows an outline instead of the solid red. setRecordingState() ends it. */
    void setRecordingWaiting();
    bool isRecordingWaiting() const noexcept { return recordButton_.isWaiting(); }
    bool isRecordingForTest() const noexcept { return recordButton_.getToggleState(); }

    // Record red, and DELIBERATELY theme-independent — a hardware record LED is red on every desk,
    // and an engaged record button drawn in a theme's accent (cyan, green, magenta…) stops reading
    // as "armed" at all. Themes may not override it: this is the one colour on the bar that is not
    // a theme token. Every other lit glyph still uses theme.colors.accent.
    static constexpr juce::uint32 kRecordRedArgb = synth::theme::kRecordRedArgb;

    // Metronome + count-in. Non-owning; may be null (tests, or before MainComponent finishes
    // wiring) — the button click is then inert, matching setTransport's null contract. Whichever of
    // setMetronome()/setApplicationProperties() runs SECOND is what makes the persisted enabled
    // state real: each applies the currently-known enabled value to `metronome` if the other has
    // already run, so callers may wire them in either order.
    void setMetronome(synth::Metronome* metronome) noexcept;
    synth::Metronome* getMetronome() const noexcept { return metronome_; }

    // Restores ("timelineMetronomeEnabled" bool, default off; "timelineCountInBars" int 0-2, default
    // 0) and re-persists on every change — the same restore-then-persist-on-change idiom
    // TimelinePanelComponent::setApplicationProperties uses for its snap combo.
    void setApplicationProperties(juce::ApplicationProperties* props);

    // The metronome's options (click volume, sound, accent, only while recording, half beats): settings like
    // "timelineMetronomeEnabled", persisted on every change and applied to the engine's Metronome the same
    // either-order way. openMetronomeOptions() grows the options popover out of the metronome button (a second call
    // closes it); the metronome button's corner press and hold, the right-click menu and the Metronome Options action
    // all call it.
    void openMetronomeOptions(juce::Component* otherAnchor = nullptr);
    void setMetronomeOptions(const MetronomeOptions& options);
    const MetronomeOptions& getMetronomeOptions() const noexcept;
    /** The open popover's content (a MetronomeOptionsPanel), or null. */
    juce::Component* getOpenMetronomeOptions() const;

    // 0 = off, 1 = one bar, 2 = two bars. Read by MainComponent's record flow at the moment Record
    // is clicked — never cached by the caller.
    int getCountInBars() const noexcept { return countInBars_; }
    /** Clamped to 0-2; persisted, shown in the metronome button's tooltip and in the open options popover. */
    void setCountInBars(int bars);

    // ---- Position readout (docs/timeline/transport.md#position-readout) ----

    /** What the readout (and the ruler's bar labels) show; persisted. Switching cross-fades the readout. */
    TimeDisplayMode getTimeDisplayMode() const noexcept { return timeDisplayMode_; }
    void setTimeDisplayMode(TimeDisplayMode mode);
    /** Bars, then clock time, then both: the readout's click and Return, and the rebindable cycle action. */
    void cycleTimeDisplayMode();
    /** Fired after the mode changed (and once at startup restore); the panel passes it on to the ruler. */
    std::function<void(TimeDisplayMode)> onTimeDisplayModeChanged;
    /** The beat where the song ends (its last clip's end), for the clock readout's song length; unset = 0. */
    std::function<double()> songEndBeat;
    /** The display text of the cycle action's key (empty: unbound), named in the readout's tooltip. */
    void setReadoutShortcut(const juce::String& key);
    TransportReadout& getReadout() noexcept { return *readout_; }

    // ---- Tap tempo (docs/timeline/transport.md#tap-tempo) ----

    /** One tap: from the second of a series on the tempo at the playhead follows the mean of the last eight gaps
     *  (rounded to a tenth, clamped to the transport's range) and its digits ease to it; the button flashes once.
     *  Returns the tempo it set, or nothing for a first, ignored or transport-less tap. The button, its key and the
     *  tap action all come here. */
    std::optional<double> tapTempo();
    /** tapTempo() for a key: while `keyCode` stays down its auto-repeat taps nothing. */
    std::optional<double> tapTempoFromKey(int keyCode);
    /** Replaces the "is this key still down" read. */
    void setKeyDownProbeForTest(std::function<bool(int)> probe) { keyDownProbe_ = std::move(probe); }
    /** True from a tap until the pause that ends its series. */
    bool isTapSeriesActive() const;
    /** The id of the tap series that changed the tempo since the last call, 0 when none did: the owner folds one
     *  series into one undo step. */
    int takeTapSeriesId() noexcept { return std::exchange(unclaimedTapSeries_, 0); }
    /** The display text of the tap action's key (empty: unbound), named in the button's tooltip. */
    void setTapShortcut(const juce::String& key);
    juce::Button& getTapButton() noexcept { return tapButton_; }
    /** True from a tap until its flash ends. */
    bool isTapFlashingForTest() const noexcept { return tapButton_.getToggleState(); }
    /** Replaces the millisecond clock the taps are timed by. */
    void setTapClockForTest(std::function<double()> clock) { tapClock_ = std::move(clock); }
    /** True while the tempo digits are still easing to a tapped value. */
    bool isBpmEasingForTest() const noexcept { return bpmAnim_.isRunning(); }
    void completeBpmEaseForTest() { bpmAnim_.completeForTest(); }

    /** The display text of the metronome toggle's and the options' keys (empty: unbound); the metronome button's
     *  tooltip names both, with the current count-in. */
    void setMetronomeShortcuts(const juce::String& toggleKey, const juce::String& optionsKey);

    /** A left press on one of the bar's buttons (the status bar's transport buttons call it too): the owner takes the
     *  keys off whatever would eat Space. Never fired by a key, a shortcut or triggerClick(). */
    std::function<void()> onPressedByMouse;

    // Return to Start: a click asks the owner to run the app's own `transportReturnToStart` command, so the
    // button and the command (shortcut, MIDI) can never drift apart. Unset (tests, headless), it just locates
    // the transport to beat 0. Not a MIDI Learn target: the other glyph buttons are.
    std::function<void()> onReturnToStart;

    /** A click on the Punch button: the owner runs the app's `transportTogglePunch` command, which also picks a range
     *  when there is none. Unset, a click does nothing. */
    std::function<void()> onPunchToggled;

    // Fired after the Play / Stop button (or Space, which clicks it) starts the transport; not on stop.
    std::function<void()> onPlayStarted;

    /** The Follow playhead button, borrowed from the panel (which owns its state and wiring) and shown right after the
     *  metronome, with the playback buttons. It is a child of the bar from here on. */
    void setFollowButton(juce::Component& button);
    /** The width of what never leaves the bar: its padding, Play, the tempo and the time signature. */
    int getFixedWidth() const;
    /** What `control` (one of getFoldableControls) adds to the bar's width, its gap included. */
    int getFoldWidth(const juce::Component& control) const;
    /** The bar's own controls that may fold into the panel's More button (TransportRowFold). */
    std::vector<juce::Component*> getFoldableControls() const;
    /** Which of them are folded now: they are left out of the layout. */
    std::function<bool(const juce::Component&)> isFolded;
    /** How much of its room a control that may fold takes now (TransportRowFold::getPresence). */
    std::function<float(const juce::Component&)> foldPresence;
    /** Where the key picker and the metronome options grow from while their own control is folded away. */
    std::function<juce::Component*()> foldedAnchor;

    // ---- test accessors ----
    juce::Button& getReturnToStartButton() noexcept { return returnToStartButton_; }
    juce::Button& getMetronomeButton() noexcept { return metronomeButton_; }
    /** The metronome button's side-menu gesture; tests stand in for its hold timer. */
    SideMenuGesture& getMetronomeMenuGesture() noexcept { return metronomeButton_.getMenuGesture(); }

    // "BAR.BEAT.TICKS" — 1-based bar (zero-padded to 3 digits), 1-based beat (unpadded), and ticks
    // = 1/960 of a beat (zero-padded to 3 digits). Pure — no JUCE GUI dependency, so it is testable
    // headlessly with no component at all, same contract as StatusBarComponent's static helpers.
    // See Tests/UI/Timeline/TimelineTransportBarTests.cpp's FormatBarBeatTable for the pinned strings.
    // `barStartPpq`/`barIndex` name the bar the count starts from (a position snapshot's own bar under a meter
    // change).
    static juce::String formatBarBeat(double ppq, int tsNumerator, int tsDenominator, double barStartPpq = 0.0,
                                      juce::int64 barIndex = 0);

    // ---- test accessors ----
    juce::Button& getPlayStopButton() noexcept { return playStopButton_; }
    juce::Button& getRecordButton() noexcept { return recordButton_; }
    juce::Button& getLoopButton() noexcept { return loopButton_; }
    juce::Button& getPunchButton() noexcept { return punchButton_; }
    juce::Label& getBpmLabel() noexcept { return bpmLabel_; }
    juce::Label& getTimeSigLabel() noexcept { return timeSigLabel_; }
    SongKeyField& getSongKeyField() noexcept { return songKeyField_; }
    juce::String getReadoutTextForTest() const;
    /** How many times the readout's cached string actually changed (and so requested a repaint) —
     *  the test hook that proves the string-diff gate, the same counting idiom
     *  TimelinePanelComponent::getTransportUpdateCountForTest() uses. */
    int getReadoutRepaintCountForTest() const noexcept { return readoutRepaintCount_; }

    // ---- MIDI Learn (TimelineTransportBarMidiLearn.cpp — see its file comment for the
    // design; reuses the mixer-column pattern via Source/UI/MidiRemote/MidiLearnMenu.h)
    // ----

    /** "MIDI Learn 'Play/Stop'..." etc — fires with the doc's action id
     *  ("transportTogglePlayStop" / "transportRecord" / "transportToggleLoop" /
     *  "transportTogglePunch" / "transportToggleMetronome", docs/control/midi-remote.md#action-targets). A null
     * callback is the "headless build / host never wired" no-op every other MIDI Learn menu already has. Wired to
     * MidiLearnController::armAction(actionId). */
    std::function<void(const juce::String& actionId)> onMidiLearnRequested;
    /** "Forget MIDI". Wired to MidiLearnController::forgetAction(actionId). */
    std::function<void(const juce::String& actionId)> onMidiForgetRequested;
    /** Every transport action id currently mapped, to its display label — queried ONCE per menu-
     *  build/badge-refresh rather than per-button, since MidiLearnController::queryActionMappings()
     *  already scans every profile in one pass. Wired to MidiLearnController::queryActionMappings(). */
    std::function<std::map<juce::String, juce::String>()> onQueryMidiMappingsForActions;
    /** "Edit MIDI assignment..." — unset until the MIDI Remote panel exists, same as
     *  GraphEditor::onEditMidiAssignmentRequested. */
    std::function<void(const juce::String& actionId)> onEditMidiAssignmentRequested;

    /** Arms/clears (empty id) the breathing outline for the glyph button bound to `actionId`.
     *  Message thread only — called by MidiLearnController via
     *  MidiLearnController::setTransportBar(). */
    void setMidiLearnArmedAction(const juce::String& actionId);
    void clearMidiLearnArmedAction() { setMidiLearnArmedAction({}); }

    /** Test/inspection: the action id a right-click on `component` would open MIDI Learn for, or
     *  empty — mirrors ModuleComponent::findMidiLearnableParamForTest. */
    juce::String findMidiLearnableActionForTest(const juce::Component* component) const;
    /** The learnable glyph buttons, each with its action id, for the pick-target overlay. */
    void collectPickCandidates(std::vector<PickCandidate>& out) const;
    /** Sets a glyph button's own tooltip text. A MIDI-mapped button keeps its "MIDI: <label>" line under it, so the
     *  owner that rewrites these (a shortcut change) never drops the line. */
    void setGlyphTooltip(juce::Button& button, const juce::String& baseTooltip);
    /** Test/inspection: `component`'s MIDI-mapped badge cache, as of the last refreshMidiLearnBadges(). */
    bool isMidiLearnBadgeMappedForTest(const juce::Component* component) const;
    /** Mirrors MixerColumnComponent::getMidiLearnArmedRepaintCountForTest -- see that
     *  method's own comment on why this exists. */
    int getMidiLearnArmedRepaintCountForTest() const noexcept { return midiLearnArmedRepaintCount_; }

    /** Same seam as ModuleComponent::setShowContextMenuHookForTest -- see
     *  MixerColumnComponent::setShowContextMenuHookForTest's comment. */
    void setShowContextMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) {
        showContextMenuHook_ = hook ? std::move(hook) : [](juce::PopupMenu& m) {
            m.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
        };
    }

    void mouseDown(const juce::MouseEvent& event) override;

    /** The right-click menu of the button bound to `actionId`, for that button or for `anchor`, another surface's
     *  button for the same action (the metronome options then grow from it). Nothing for an unknown id. */
    void showActionMenu(const juce::String& actionId, juce::Component& anchor);

    /** What another surface draws over its own button for `actionId`. refreshMidiLearnBadges() is what
     *  updateFromTransport() runs; a surface that shows while the timeline is closed calls it itself. */
    struct MidiLearnState {
        juce::String label; // empty when unmapped
        bool armed = false;
        double armedSinceMs = 0.0;
    };
    MidiLearnState getMidiLearnState(const juce::String& actionId) const;
    void refreshMidiLearnBadges();

private:
    // One of the transport buttons: a neutral ToolbarButton that draws its own Path glyph, picked by the action it
    // triggers and by getToggleState() (play or stop, an outlined or a filled record dot). Lit it is the accent, the
    // record button always kRecordRedArgb.
    class GlyphButton : public SpaceClaimingButton<ToolbarButton> {
    public:
        enum class Glyph { PlayStop, Record, Loop, Punch, Metronome, ReturnToStart, Tap };
        GlyphButton(const juce::String& name, Glyph glyph);
        Glyph getGlyph() const noexcept { return glyph_; }
        bool paintsOwnGlyph() const override { return true; }
        void paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink, bool lit) const override;

    private:
        Glyph glyph_;
    };

    // The metronome: a GlyphButton with the shared side-menu notch in its lower-right corner. A left press in the
    // corner, or one held for SideMenuGesture::kHoldMs, opens the options; a plain click toggles the click. A
    // right-click is never the gesture's: it is left to the bar's one context menu (TimelineTransportBarMidiLearn.cpp).
    class MetronomeButton : public GlyphButton {
    public:
        MetronomeButton();
        ~MetronomeButton() override;
        /** The owner opens the options popover here. */
        std::function<void()> onOpenOptions;
        SideMenuGesture& getMenuGesture() noexcept { return *gesture_; }
        /** True from a hold that opened the options until that press is released. */
        bool isHoldGestureDown() const noexcept;
        void paintMarkUnderBorder(juce::Graphics& g) const override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent& e) override;

    private:
        std::unique_ptr<SideMenuGesture> gesture_;
    };

    // ---- MIDI Learn private helpers -- see the public section above for the wiring -------------
    /** Mirrors MixerColumnComponent::repaintArmedMidiLearnOutline -- called from
     *  updateFromTransport()'s existing 10 Hz poll so the breathing outline actually animates. */
    void repaintArmedMidiLearnOutline();
    void paintMidiLearnOverlays(juce::Graphics& g);
    /** The glyph buttons' fixed action ids — a plain switch rather than a per-button stored
     *  field, since the mapping never changes after construction. */
    static juce::String actionIdForGlyph(GlyphButton::Glyph glyph);
    /** "Play/Stop" / "Record" / "Loop" / "Punch" / "Metronome" — the menu's "MIDI Learn '<name>'..." text. */
    static juce::String displayNameForGlyph(GlyphButton::Glyph glyph);
    /** The glyph button for `actionId`, or null — the inverse of actionIdForGlyph(). */
    GlyphButton* glyphButtonForAction(const juce::String& actionId);

    /** Per glyph: whether it is mapped, the assignment label (kept for the tooltip) and the button's own tooltip. */
    struct MidiBadgeState {
        bool mapped = false;
        juce::String label;
        juce::String baseTooltip;
    };
    std::map<GlyphButton::Glyph, MidiBadgeState> midiLearnMappedBadges_;
    juce::String midiLearnArmedActionId_;
    double midiLearnArmedSinceMs_ = 0.0;
    // Backs getMidiLearnArmedRepaintCountForTest() -- test-only, never read in production.
    int midiLearnArmedRepaintCount_ = 0;
    std::function<void(juce::PopupMenu&)> showContextMenuHook_ = [](juce::PopupMenu& m) {
        m.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
    };

    // A juce::Label that turns a vertical drag into a live BPM change: ±1.0 BPM per 4 px, or
    // a tenth of that with Shift held (FineDrag; Cmd does nothing extra). Double-click-to-edit (inherited, unmodified)
    // and drag-to-scrub are independent gestures — JUCE dispatches mouseDoubleClick separately from
    // mouseDown/mouseDrag/mouseUp, so overriding the latter three here does not disturb Label's
    // own editDoubleClick handling.
    class BpmDragLabel : public synth::ui::NonModalLabel {
    public:
        explicit BpmDragLabel(TimelineTransportBar& owner);
        ~BpmDragLabel() override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;

    private:
        TimelineTransportBar& owner_;
        float dragAnchorY_ = 0.0f;
        std::unique_ptr<FineDrag> fine_; // Shift slows the tempo drag
        double dragAnchorBpm_ = 120.0;
    };

    void restoreMetronomeOptions(juce::PropertiesFile& settings);
    void refreshMetronomeTooltip();
    double currentBpmForDrag() const noexcept;
    void applyDraggedBpm(double anchorBpm, float deltaY);
    void refreshReadout(const synth::TransportService::PositionSnapshot& snapshot);
    juce::StringArray linesFor(TimeDisplayMode mode, const synth::TransportService::PositionSnapshot& snapshot) const;
    void refreshReadoutTooltip();
    void refreshTapTooltip();
    void easeBpmTo(double bpm);
    void flashTapButton();
    void pollHeldTapKey();
    void applyReadingOrder();
    static juce::String formatBpm(double bpm);
    static juce::String formatTimeSig(int numerator, int denominator);

    synth::TransportService* transport_ = nullptr;

    GlyphButton returnToStartButton_{"timelineTransportReturnToStart", GlyphButton::Glyph::ReturnToStart};
    GlyphButton playStopButton_{"timelineTransportPlayStop", GlyphButton::Glyph::PlayStop};
    GlyphButton recordButton_{"timelineTransportRecord", GlyphButton::Glyph::Record};
    GlyphButton loopButton_{"timelineTransportLoop", GlyphButton::Glyph::Loop};
    GlyphButton punchButton_{"timelineTransportPunch", GlyphButton::Glyph::Punch};
    MetronomeButton metronomeButton_;
    juce::Component::SafePointer<juce::Component> followButton_; // see setFollowButton
    BpmDragLabel bpmLabel_{*this};
    synth::ui::NonModalLabel timeSigLabel_;
    GlyphButton tapButton_{"timelineTransportTap", GlyphButton::Glyph::Tap};
    SongKeyField songKeyField_;

    std::unique_ptr<TransportReadout> readout_;
    std::unique_ptr<juce::Component> stateProbe_; // what the record and punch buttons show, for test mode
    int readoutRepaintCount_ = 0;
    TimeDisplayMode timeDisplayMode_{}; // Bars
    juce::String readoutKey_;

    std::unique_ptr<synth::TapTempo> tapEstimator_;
    std::function<double()> tapClock_;
    juce::String tapKey_;
    int unclaimedTapSeries_ = 0;
    int tapFlashGeneration_ = 0;
    int heldTapKey_ = 0;
    std::function<bool(int)> keyDownProbe_;
    juce::TimedCallback tapKeyRelease_{[this] { pollHeldTapKey(); }};
    juce::VBlankAnimatorUpdater bpmUpdater_{this};
    AnimationDriver bpmAnim_;

    // See setMetronome()/setApplicationProperties(): `pendingMetronomeEnabled_` is the
    // last-known-enabled value regardless of which of the two setters supplied it, applied to
    // `metronome_` whichever runs second.
    synth::Metronome* metronome_ = nullptr;
    bool pendingMetronomeEnabled_ = false;
    std::unique_ptr<MetronomeOptions> metronomeOptions_; // made in the constructor, so this header holds only the name
    std::unique_ptr<PopoverSlot> optionsSlot_;           // made on first use (TimelineTransportBarMetronomeOptions.cpp)
    int countInBars_ = 0;
    juce::String metronomeToggleKey_; // setMetronomeShortcuts: the tooltip is rebuilt when the count-in changes
    juce::String metronomeOptionsKey_;
    juce::ApplicationProperties* appProperties_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineTransportBar)
};

} // namespace synth::ui
