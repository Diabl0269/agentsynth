// TimelinePanelComponent.cpp
//
// TimelinePanelComponent's constructor/destructor, shortcut-manager wiring
// (setShortcutManager/refreshShortcutTooltips) and the transport/doc/undo-manager setters
// (setTransport/setMetronome/updateFromTransport/setTimelineDoc/setUndoManager) -- the
// class's core lifecycle and wiring. TimelinePanelComponent is declared in
// TimelinePanelComponent.h; sibling TimelinePanel*.cpp files in this directory hold the
// rest of the class (edit-tool strip, automation lanes, clip clipboard, shortcuts, track
// headers, layout/paint).

#include "TimelinePanelComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/SongKeyNotes.h"
#include "TimelineShapePopups.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReadingFocusOrder.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/EditToolStrip.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelinePanelComponent/MakeSectionKey.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include "UI/Timeline/TimelineViewFit.h"
#include "UI/Timeline/TrackDropPreview.h"
#include "UI/Timeline/TrackFolderFold.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include "UI/Timeline/TrackSelectionModel.h"
#include "UI/Timeline/TransportReadout.h"
#include "UI/Timeline/TransportRowFold.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// "Normalize to...": the level panel in a popover on `surface`. Applying a level closes it and gives the keys back.
void showNormalizeLevelPanel(const std::shared_ptr<PopoverSlot>& slot, double levelDb, juce::Rectangle<int> screenArea,
                             juce::Component& surface, std::function<void(double)> apply) {
    PopoverOptions options;
    options.escapeFocus = &surface;
    slot->open(
        [&]() -> std::unique_ptr<juce::Component> {
            auto panel = std::make_unique<NormalizeLevelPanel>(levelDb);
            const juce::Component::SafePointer<juce::Component> safeSurface(&surface);
            panel->onApply = [slot, safeSurface, apply = std::move(apply)](double level) {
                if (safeSurface != nullptr) // gone, so is what `apply` would act on
                    apply(level);
                slot->closeReturningFocus();
            };
            panel->onDone = [slot] { slot->closeReturningFocus(); };
            return panel;
        },
        screenArea, &surface, options);
}
} // namespace

//==============================================================================
// P in the roll loops the selected notes. The roll only decides the span; the clip lane's callback is
// the one owner of transport.setLoop (and the arm-looping preference).
void TimelinePanelComponent::wirePianoRollLoopRequest() {
    pianoRoll_.onLoopRangeRequested = [this](double startBeat, double endBeat) {
        if (clipLaneArea_.onLoopRangeRequested)
            clipLaneArea_.onLoopRangeRequested(startBeat, endBeat);
    };
    pianoRoll_.onClipHeldBySection = [this](const juce::String& message) {
        if (onShowMessage)
            onShowMessage(message);
    };
}

namespace {
// A transport press must leave Space to the song: a button or text field that has the keys would eat it, so they go to
// the first of `surfaces` on screen (the open clip editor, else the lanes). Anywhere else they stay, because Cmd+C/V/D
// follow real focus (MainComponent::resolveEditSurface()).
void returnKeysOnPress(TimelineTransportBar& bar, std::array<juce::Component*, 4> surfaces) {
    bar.onPressedByMouse = [surfaces] {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::Button*>(focused) == nullptr && dynamic_cast<juce::TextEditor*>(focused) == nullptr)
            return;
        for (auto* surface : surfaces) {
            if (surface->isShowing()) {
                surface->grabKeyboardFocus();
                return;
            }
        }
    };
}
} // namespace

TimelinePanelComponent::TimelinePanelComponent()
    : trackSelection_(std::make_unique<TrackSelectionModel>())
    , toolStrip_(std::make_unique<EditToolStrip>())
    , clipSizingButton_(std::make_unique<ClipSizingButton>())
    , topBarKeys_(std::make_unique<KeyRing>(*this, [this] { return topBarStops(); })) {
    clipLaneArea_.clipProcess().showNormalizePanel = [slot = std::make_shared<PopoverSlot>()](auto&&... args) {
        showNormalizeLevelPanel(slot, std::forward<decltype(args)>(args)...);
    };
    // Makes grabKeyboardFocus() on THIS component (the "timeline" focus region's root)
    // succeed deterministically, rather than depending on JUCE's position-ordered descent into
    // children finding a focus-wanting one. This is deliberately separate from the clip-lane-area
    // and piano-roll's OWN grabKeyboardFocus() calls on mouseDown (docs/control/shortcuts.md's edit-surface
    // routing) — those still work exactly as before; Cmd+Shift+T / Tab just land on the panel root
    // itself rather than wherever positional descent happened to end up.
    setWantsKeyboardFocus(true);

    trackFollower_ = std::make_unique<viewport_drag_scroll::ViewportDragFollower>(*this);
    // The edge follow of every reorder in the track list: the clip lanes scroll in step with the header viewport.
    trackFollower_->scrollBy = [this](int step) {
        if (!trackReorder_.isDragging() && !automationLanes_.isReorderDragging() && !takeLanes().isReorderDragging()) {
            trackFollower_->stop(); // the gesture is over (Esc, a rebuild): a frame already in flight scrolls nothing
            return;
        }
        scrollTrackRows(static_cast<double>(step));
    };
    trackFollower_->onScrolled = [this] {
        if (trackReorder_.isDragging()) {
            if (trackReorder_.dragTo(trackFollower_->locate()))
                replaceDraggedTrackRows();
        } else if (automationLanes_.isReorderDragging()) {
            automationLanes_.reaimReorderDrag(trackFollowScreenY_);
        } else if (takeLanes().isReorderDragging()) {
            takeLanes().reaimReorderDrag(trackFollowScreenY_);
        } else {
            trackFollower_->stop(); // the gesture ended without a release reaching us (a rebuild, Esc)
        }
    };

    sectionStrip_ = std::make_unique<TimelineSectionStrip>(viewState_);
    tempoLane_ = std::make_unique<TempoLane>(viewState_);
    // Each frame of the fold lays the panel out again, so the tracks below slide with the lane's bottom edge.
    tempoLane_->onHeightChanged = [this] {
        resized();
        repaint();
    };
    tempoLane_->onViewScrolled = [this] {
        if (follow_.enabled)
            setFollowPlayheadEnabled(false);
        ruler_.viewChanged();
        repaint();
    };
    tempoLane_->onMessage = [this](const juce::String& message) {
        if (onShowMessage)
            onShowMessage(message);
    };
    ruler_.setComponentID("timelineRuler");
    addAndMakeVisible(ruler_);
    ruler_.onMarkerColourGlideFrame = [this] {
        if (!gridLanesBounds_.isEmpty())
            repaint(gridLanesBounds_); // the marker stems through the lanes ease with their flags
    };
    addAndMakeVisible(*sectionStrip_);
    // "Select its clips": the panel owns the selection, and a selection never coexists with a Range-tool range.
    sectionStrip_->onSelectClips = [this](const std::vector<synth::ClipId>& ids) {
        clipLaneArea_.clearRange();
        clipSelection_.setSelection(ids);
        clipLaneArea_.repaint();
    };
    // A section drag held at the strip's edge scrolled the shared view by hand, as a sideways wheel does:
    // follow-playhead stops, and the ruler and the lanes learn their beats moved.
    sectionStrip_->onViewScrolledByDrag = [this] {
        if (follow_.enabled)
            setFollowPlayheadEnabled(false);
        ruler_.viewChanged();
        repaint();
    };
    // The same for a marker, loop or scrub drag held at the ruler's edge.
    ruler_.onViewScrolledByDrag = [this] {
        if (follow_.enabled)
            setFollowPlayheadEnabled(false);
        sectionStrip_->repaint();
        tempoLane_->viewChanged();
        repaint();
    };
    // The empty strip's tooltip names Shift+Cmd+J only when the key would make something (keyPressed acts on the same).
    sectionStrip_->makeSectionKeySource = [this] {
        const auto span = makeSectionKeySpan(clipLaneArea_, transport_, doc_);
        return span && !span->blocked ? span->source() : juce::String();
    };
    // "New variation of this part": the placement flashes its outline and the toast names the new letter.
    clipLaneArea_.onVariationAdded = [this](synth::PlacementId placement, const juce::String& message) {
        sectionStrip_->refresh();
        sectionStrip_->outlinePlacements({placement});
        if (onShowMessage)
            onShowMessage(message);
    };
    clipLaneArea_.onClipCappedBySection = [this](const juce::String& message) {
        if (onShowMessage)
            onShowMessage(message);
    };
    // "Make section" from a range: the new block opens its name for typing.
    clipLaneArea_.onSectionMade = [this](double startBeat) {
        sectionStrip_->refresh();
        if (const auto* placement = doc_ != nullptr ? doc_->placementAt(startBeat) : nullptr) {
            sectionStrip_->selectPlacement(placement->id);
            if (!keyedWhileClosed_)
                sectionStrip_->beginRenameSection(placement->id);
        }
    };

    addAndMakeVisible(addTrackButton_);
    setComponentID("timelinePanel");
    topBarRingProbe_ = makeKeyRingProbe(*topBarKeys_, "timelineTopBarRing");
    // Down from the bar and Down on the panel root are one key path: both land on Add Track, the column's first stop.
    topBarKeys_->onDown = [this] {
        addTrackFromTop_ = true;
        focusAddTrackButton();
    };
    addChildComponent(*topBarRingProbe_);
    addTrackButton_.setComponentID("timelineAddTrackButton");
    addTrackButton_.setIcon(synth::theme::Icon::ToolbarAddTrack, ToolbarGroup::Edit);
    // Tooltip text (it names the shortcut) is set by refreshShortcutTooltips() below.
    addTrackButton_.onClick = [this] { openAddTrackMenu(); };

    addAndMakeVisible(trackHeaderViewport_);
    trackHeaderViewport_.setComponentID("timelineTrackHeaderViewport");
    trackHeaderViewport_.setScrollBarsShown(true, false);
    trackHeaderViewport_.setViewedComponent(&trackHeaderList_, false);
    // A scrollbar drag on the header column moves the SHARED vertical scroll, so the lanes follow
    // it exactly like they follow the wheel. syncTrackScroll()'s own setViewPosition re-enters
    // here with an unchanged value and stops — no feedback loop.
    trackHeaderViewport_.onScrolledY = [this](int y) {
        if ((int)std::llround(viewState_.trackScrollY) == y)
            return;
        viewState_.trackScrollY = (double)y;
        clipLaneArea_.repaint();
        placeLaneBodies();
        repaint(gridLanesBounds_);
    };

    // Added before the snap combo so it sits left of it in z-order too (they never overlap,
    // but this keeps tab-order/z-order matching visual left-to-right order).
    addAndMakeVisible(transportBar_);
    transportBar_.setComponentID("timelineTransportBar");
    // The clock readout's song length is where the last clip ends. Its mode is also what the ruler and the grid finer
    // than a beat count in; a pick in the ruler's menu goes through it, so there is one choice.
    transportBar_.songEndBeat = [this] { return doc_ != nullptr ? doc_->getArrangementEndBeat() : 0.0; };
    transportBar_.onTimeDisplayModeChanged = [this](TimeDisplayMode mode) { ruler_.setTimeDisplayMode(mode); };
    ruler_.onTimeDisplayModeChosen = [this](TimeDisplayMode mode) { transportBar_.setTimeDisplayMode(mode); };
    ruler_.onFineTicksChanged = [this] {
        if (viewState_.pixelsPerBeat > TimelineViewState::kMaxPixelsPerBeat)
            repaint(gridLanesBounds_);
    };

    initSnapCombo();
    initSidePane();

    // The edit-tool strip, left of the snap controls in the transport bar (see layoutTransportRow). Joined radio cells
    // rather than a combo: which tool is active has to be readable at a glance mid-edit, and the seven glyphs are the
    // row every DAW user already knows.
    addAndMakeVisible(*toolStrip_);
    toolStrip_->onToolPicked = [this](EditTool tool) { setActiveTool(tool); };
    initDrawShapes();

    // The Sizing field sits right of the tools: it says what the Select tool's edge drags do to the notes.
    addAndMakeVisible(*clipSizingButton_);
    clipSizingButton_->onModeChanged = [this](synth::ClipSizingMode mode) { clipLaneArea_.setClipSizingMode(mode); };

    // The snap toggle lives in the transport bar so grid magnetism is discoverable without opening
    // a clip — the same switch the piano roll's header "Q" and the panel-wide Q key flip.
    addAndMakeVisible(snapToggleButton_);
    snapToggleButton_.setComponentID("timelineSnapToggle");
    setToolbarLabelsShown(true);
    snapToggleButton_.onWidthChanged = [this] { layoutTransportRow(); };
    clipSizingButton_->onWidthChanged = [this] { layoutTransportRow(); };
    // Tooltip text is set by refreshShortcutTooltips() below.
    snapToggleButton_.setClickingTogglesState(false); // the shared view state is the truth
    snapToggleButton_.setToggleState(viewState_.snapEnabled, juce::dontSendNotification);
    snapToggleButton_.onClick = [this] { setSnapEnabled(!viewState_.snapEnabled); };

    // Follow-playhead sits with the playback buttons, right after the metronome, and only mirrors follow_.enabled;
    // its tooltip is set by refreshShortcutTooltips() below.
    transportBar_.setFollowButton(followPlayheadButton_);
    followPlayheadButton_.setComponentID("timelineFollowPlayheadToggle");
    followPlayheadButton_.setClickingTogglesState(false);
    followPlayheadButton_.setToggleState(follow_.enabled, juce::dontSendNotification);
    followPlayheadButton_.onClick = [this] { setFollowPlayheadEnabled(!follow_.enabled); };
    wireFollowPlayheadModes();

    // Added after everything else but BEFORE the playhead below, so clips draw above the
    // grid (painted by this component's own paint(), which — as a parent — always paints before
    // its children) and below the playhead.
    addAndMakeVisible(clipLaneArea_);
    wireClipLaneCallbacks();
    // Edge-scroll during a clip drag moves the SHARED view state; the ruler has no other way to
    // learn its beats moved (it isn't a drag participant), so this is the one pair-of-repaints
    // seam every other viewState_ scroll/zoom writer in this class already uses.
    clipLaneArea_.onViewScrolledByDrag = [this] {
        ruler_.viewChanged();
        sectionStrip_->repaint();
        tempoLane_->viewChanged();
        repaint();
    };

    // Same slot as clipLaneArea_ (added right after it, before the playhead), but starts
    // invisible — addChildComponent (not addAndMakeVisible) keeps it hidden until openPianoRoll()
    // shows it.
    addChildComponent(pianoRoll_);
    wireDrumMachine();
    addChildComponent(rollLeaving_); // above the roll, below the playhead overlay added last
    pianoRoll_.setComponentID("timelinePianoRoll");
    pianoRoll_.onAboutToClose = [this] { rollLeaving_.capture(pianoRoll_); };
    pianoRoll_.onCloseRequested = [this] { closePianoRoll(); };
    // While the roll is open the ruler mirrors the roll's own mapping (installed in
    // openPianoRoll()), so every roll zoom/scroll must repaint it. The scale-assist panel opening/
    // closing is ALSO a mapping change (it moves leftGutterWidth()), so the override's x-offset has
    // to be re-issued too, not just repainted — otherwise the ruler keeps the offset it had when
    // the roll first opened and drifts from the grid the moment the panel toggles. Guarded on
    // isOpen(): closePianoRoll() clears the override itself and this must never re-install it
    // behind that call.
    pianoRoll_.onHorizontalViewChanged = [this] {
        if (pianoRoll_.isOpen())
            ruler_.setMappingOverride(&pianoRoll_.getRollViewState(), pianoRoll_.leftGutterWidth());
        ruler_.viewChanged();
    };
    wirePianoRollLoopRequest();
    // The roll's J key also says what it did, like the panel's own J.
    pianoRoll_.onSnapKeyToggled = [this](bool on) {
        if (onShowMessage)
            onShowMessage(on ? "Snap on" : "Snap off");
    };
    // The roll's Q button / Q key flipped the shared snapEnabled: persist it, sync the transport
    // bar's own Q toggle, and repaint the lanes+ruler that also paint the (now present/absent)
    // snap grid.
    pianoRoll_.onSnapToggled = [this] {
        persistSnapChoice();
        snapToggleButton_.setToggleState(viewState_.snapEnabled, juce::dontSendNotification);
        ruler_.viewChanged();
        sectionStrip_->repaint();
        tempoLane_->viewChanged();
        repaint();
    };
    // NOTE AUDITION. The roll emits a pitch + on/off edge and knows nothing about the graph; the
    // only thing this panel adds is WHICH TRACK — resolved from the edited clip, since the roll's
    // own callback deliberately carries no clip/track (see PianoRollComponent::onAuditionNote) — and
    // then it is the host's job (MainComponent) to reach the track's bound Track In node.
    //
    // ASYMMETRIC BY DESIGN, and this is the whole correctness argument. A note-ON is disposable: no
    // host, no doc, roll closed or an unresolvable track all mean silence, which is fine. A note-OFF
    // is NOT — an audition note is deliberately exempt from every positional flush in
    // TimelineMidiSourceModule, so a dropped off hangs the note until the node is bypassed. So the
    // track resolved for the ON is LATCHED, and the matching OFF is routed to that latched track
    // unconditionally (host/doc null aside). It must not re-resolve, because by the time the off
    // fires the clip may be deleted, the roll closed, or a DIFFERENT clip open — all three of which
    // would either drop the off or, worse, send it to the wrong track.
    //
    // The latch holds at most one note (the roll sounds one note at a time and always emits its own
    // off before a retrigger's on — see startAudition), so a plain member is enough; it is cleared on
    // the off.
    pianoRoll_.onAuditionNote = [this](int pitch, float velocity01, bool on) {
        auditionClipNote(pianoRoll_.isOpen() ? pianoRoll_.getClipId() : synth::ClipId{}, pitch, velocity01, on);
    };

    initSongKeyField();

    // The automation lane editors, over the clip lanes and under the playhead.
    initAutomationLanes();

    initTransportFold(); // after every control it folds exists

    // No transport-bar chrome may steal keyboard focus on click:
    // MainComponent::resolveEditSurface() reads REAL focus, so clicking the snap toggle (or any
    // other chrome control) would otherwise silently reroute the very next Cmd+X/C/V/D from the
    // clips to the graph — the same failure the edit-tool strip above opts out of. juce::Button
    // and a non-editable juce::ComboBox both enable click-grabs-focus in their constructors, so
    // this is an explicit opt-out. Focusability itself is left alone: a combo tabbed to on
    // purpose still takes focus; only the incidental mouse-click grab is disabled.
    for (juce::Component* chrome :
         {static_cast<juce::Component*>(&addTrackButton_), static_cast<juce::Component*>(&snapToggleButton_),
          static_cast<juce::Component*>(&followPlayheadButton_), static_cast<juce::Component*>(&snapCombo_),
          static_cast<juce::Component*>(clipSizingButton_.get())})
        chrome->setMouseClickGrabsKeyboardFocus(false);

    addAndMakeVisible(*tempoLane_); // under the playhead, which runs through it
    addAndMakeVisible(tempoLane_->toggleButton());
    tempoLane_->toggleButton().setMouseClickGrabsKeyboardFocus(false);

    // Added LAST so it is topmost — it draws over the ruler, the lanes grid AND the clips.
    addAndMakeVisible(playhead_);
    playhead_.setComponentID("timelinePlayheadOverlay");
    // The piano roll maps beats to x through its OWN zoom/scroll, so while it is open the overlay
    // hands it the drawn beat and leaves its rows alone entirely — one timer, two mappings. The
    // region itself is set in resized(), which is the only place the offset is known.
    playhead_.setLocalPlayheadClient(&pianoRoll_);

    initTrackHeaderWidthHandle(); // after the playhead: the seam handle must win the hit test

    // Every tool button, snapToggleButton_ and followPlayheadButton_ now exist — set their initial
    // (no-manager-installed, hardcoded-default) tooltip text. setShortcutManager re-runs this once
    // a real manager is wired, and again on every bindings-changed notification.
    refreshShortcutTooltips();

    // Tab reads the panel top to bottom, left to right. JUCE sorts siblings by top edge, and the Add Track button is
    // inset from its strip, so with an editor open it would be visited after the editor beside it; every focusable
    // sibling is named here (one that is missing sorts after all of these).
    synth::ui::setReadingFocusOrder({&sidePaneButton_, &transportBar_, clipSizingButton_.get(), &snapToggleButton_,
                                     &snapCombo_, &fold_->getMoreButton(), &sidePane_, sectionStrip_.get(),
                                     &addTrackButton_, &tempoLane_->toggleButton(), tempoLane_.get(),
                                     &trackHeaderWidthHandle_, &trackHeaderViewport_, &clipLaneArea_, &pianoRoll_,
                                     &drum_->grid, &audioEditor_->editor});

    returnKeysOnPress(transportBar_, {&drum_->grid, &audioEditor_->editor, &pianoRoll_, &clipLaneArea_});
}

// LIFETIME CONTRACT: the installed ShortcutManager is expected to outlive this component --
// MainComponent.cpp's explicit `timelinePanel.setShortcutManager(nullptr);` ahead of its own
// member cascade is what makes that true for the real app (`shortcutManager` is declared AFTER
// `timelinePanel`, so it would otherwise destruct first). Every read of `shortcuts_` during normal
// operation (tooltips, keyPressed) still trusts that contract.
//
// This DESTRUCTOR is different: it runs unconditionally, including in tests that forgot the
// explicit detach (a locally-scoped ShortcutManager
// declared AFTER a locally-scoped component, so the manager destructs FIRST at scope exit).
// `shortcuts_` alone can't tell a live manager from a dangling one, so the destructor resolves
// through `shortcutsWeak_` instead — a genuine guard against exactly that bug class,
// rather than one more call site relying on every future test remembering the idiom.
// `shortcutsWeak_` goes null automatically the moment the referenced manager destructs, making
// removeChangeListener safe to skip instead of a use-after-free.
// Shared by the piano roll and the drum machine, each passing the clip it is open on: only the note-ON resolves a
// track (an invalid `clip` silences it), and the OFF follows the latched track as described above.
void TimelinePanelComponent::auditionClipNote(synth::ClipId clip, int pitch, float velocity01, bool on) {
    const auto* track = on && doc_ != nullptr && clip.isValid() ? doc_->getTrackForClip(clip) : nullptr;
    auditionNoteOnTrack(track != nullptr ? track->id : synth::TrackId{}, pitch, velocity01, on);
}

void TimelinePanelComponent::auditionNoteOnTrack(synth::TrackId track, int pitch, float velocity01, bool on) {
    if (trackHeaderHost_ == nullptr || doc_ == nullptr)
        return;
    const int velocity = juce::jlimit(1, 127, (int)std::lround(velocity01 * 127.0f));
    if (!on) {
        const auto latched = auditionTrackLatch_;
        auditionTrackLatch_ = {};
        if (latched.isValid())
            trackHeaderHost_->auditionTrackNote(latched, pitch, velocity, false);
        return;
    }
    if (!track.isValid())
        return;
    auditionTrackLatch_ = track;
    trackHeaderHost_->auditionTrackNote(track, pitch, velocity, true);
}

TimelineSectionStrip& TimelinePanelComponent::getSectionStrip() noexcept { return *sectionStrip_; }

viewport_drag_scroll::ViewportDragFollower& TimelinePanelComponent::trackFollowerForTest() noexcept {
    return *trackFollower_;
}

TimelinePanelComponent::~TimelinePanelComponent() {
    takeLanes_.reset(); // its cells sit in the header list, which is still alive here
    if (doc_ != nullptr)
        doc_->removeListener(this);
    if (shortcutsWeak_ != nullptr)
        shortcutsWeak_->removeChangeListener(this);
    sidePane_.removeChangeListener(this);
}

// Resolution is strict once a manager IS installed, exactly as on PianoRollComponent: an action
// whose binding is unset or invalid (including an id this ShortcutManager has never heard of) has
// NO key rather than falling back to its default. Mixing the two would mean a binding the user
// deliberately cleared still fired on its factory key.
//
// Non-const (unlike PianoRollComponent's own copy of this pointer): the tool-strip/snap/follow
// buttons' tooltips are real juce::Button tooltips, which CACHE their text (unlike the roll's
// hand-drawn header, whose tooltip is resolved live on every hover query) -- so this panel
// subscribes as a juce::ChangeListener on the installed manager to rebuild them whenever a binding
// changes, and that requires a non-const ShortcutManager* to add/removeChangeListener on.
// Unsubscribes from whichever manager was previously installed first, so re-installing (or
// clearing, with nullptr) never leaves a stale listener registered.
void TimelinePanelComponent::setShortcutManager(ShortcutManager* manager) {
    if (shortcuts_ != nullptr)
        shortcuts_->removeChangeListener(this);
    shortcuts_ = manager;
    shortcutsWeak_ = manager;
    automationLanes_.setShortcuts(manager);     // Move Lane Up/Down read their bindings through it
    sectionStrip_->setShortcutManager(manager); // the Make Section tooltip names the live key
    tempoLane_->setShortcutManager(manager);    // its height keys
    if (shortcuts_ != nullptr)
        shortcuts_->addChangeListener(this);
    refreshShortcutTooltips();
    // Every existing track header row resolves its own bare m/s/r through this SAME manager —
    // a freshly built header (syncTrackHeaders()'s rebuild branch) gets it there instead, since it
    // isn't a constructor parameter.
    for (auto* header : trackHeaderList_.headers)
        header->setShortcutManager(shortcuts_);
}

// Two broadcasters: the side pane (opened or closed -- a pane that was shut has not been following the selection) and
// the shortcut manager (a binding changed).
void TimelinePanelComponent::changeListenerCallback(juce::ChangeBroadcaster* source) {
    if (source == &sidePane_)
        refreshRoutingPane();
    else
        refreshShortcutTooltips();
}

// Rebuilds every dynamic shortcut-hint tooltip this panel owns (see synth::shortcutHintFor): the
// seven tool-strip buttons, the snap toggle, the follow-playhead toggle and the transport bar's play/stop,
// record, loop and metronome buttons. Called from the
// constructor (after those buttons exist), setShortcutManager (both install and clear), and
// changeListenerCallback.
void TimelinePanelComponent::refreshShortcutTooltips() {
    // The tool-strip action ids, index-aligned with EditTool — see ShortcutManager::resetToDefaults.
    auto actionIdForTool = [](EditTool tool) -> juce::String {
        switch (tool) {
        case EditTool::Select:
            return "timelineToolSelect";
        case EditTool::Range:
            return "timelineToolRange";
        case EditTool::Split:
            return "timelineToolSplit";
        case EditTool::Glue:
            return "timelineToolGlue";
        case EditTool::Erase:
            return "timelineToolErase";
        case EditTool::Mute:
            return "timelineToolMute";
        case EditTool::Draw:
            return "timelineToolDraw";
        }
        return "timelineToolSelect";
    };
    for (auto tool : kAllEditTools) {
        if (auto* button = getToolButton(tool)) {
            const auto fallback = juce::KeyPress('0' + editToolKeyDigit(tool), juce::ModifierKeys::noModifiers, 0);
            button->setTooltip(synth::ui::formatShortcutHint(
                editToolHint(tool), shortcutHintFor(shortcuts_, actionIdForTool(tool), fallback)));
        }
    }

    addTrackButton_.setTooltip(synth::ui::formatShortcutHint("Add a track, module, preset or marker",
                                                             shortcutHintFor(shortcuts_, "openAddTrackMenu", {})));
    tempoLane_->toggleButton().setTooltip(
        synth::ui::formatShortcutHint("Tempo", shortcutHintFor(shortcuts_, "transportToggleTempoLane", {})));

    const auto selectKey =
        shortcutHintFor(shortcuts_, "timelineToolSelect", juce::KeyPress('1', juce::ModifierKeys::noModifiers, 0));
    clipSizingButton_->setStepKeyHint(selectKey);

    snapToggleButton_.setTooltip(synth::ui::formatShortcutHint(
        "Snap on/off",
        shortcutHintFor(shortcuts_, "timelineSnapToggle", juce::KeyPress('j', juce::ModifierKeys::noModifiers, 0))));

    // "Follow playhead" used to carry no key hint at all — the ONE sibling in this strip that
    // didn't say its own shortcut.
    const auto cycleKey = shortcutHintFor(shortcuts_, "timelineFollowModeCycle", {});
    auto followTip =
        synth::ui::formatShortcutHint(juce::String("Follow playhead, ") + followModeName(follow_.mode) + " mode",
                                      shortcutHintFor(shortcuts_, "timelineFollowPlayheadToggle",
                                                      juce::KeyPress('f', juce::ModifierKeys::noModifiers, 0)));
    if (cycleKey.isNotEmpty())
        followTip += juce::String::fromUTF8(" \xc2\xb7 switch mode: ") + cycleKey;
    followPlayheadButton_.setTooltip(followTip + juce::String::fromUTF8(" \xc2\xb7 right-click for the mode menu"));

    // The transport bar's own buttons name their keys too. Record and Metronome have no hardcoded default
    // (no manager: no hint); Loop answers to the global transport command, bare L by default.
    const auto loopKey =
        shortcutHintFor(shortcuts_, "transportToggleLoop", juce::KeyPress('l', juce::ModifierKeys(), 0));
    transportBar_.setGlyphTooltip(transportBar_.getLoopButton(), synth::ui::formatShortcutHint("Loop", loopKey));
    transportBar_.setGlyphTooltip(
        transportBar_.getPlayStopButton(),
        synth::ui::formatShortcutHint(
            "Play / Stop", shortcutHintFor(shortcuts_, "togglePlayback", juce::KeyPress(juce::KeyPress::spaceKey))));
    const bool recordRollsTransport = appProperties_ == nullptr || appProperties_->getUserSettings() == nullptr ||
                                      appProperties_->getUserSettings()->getBoolValue(kRecordStartsPlaybackKey, true);
    transportBar_.setGlyphTooltip(
        transportBar_.getRecordButton(),
        synth::ui::formatShortcutHint(
            recordRollsTransport ? "Record (records onto the armed tracks; implies Play)"
                                 : "Record (records onto the armed tracks; the take starts when you press Play)",
            shortcutHintFor(shortcuts_, "transportRecord", {})));
    // The metronome button's tooltip names both its toggle key and its options key, with the current count-in.
    transportBar_.setMetronomeShortcuts(shortcutHintFor(shortcuts_, "transportToggleMetronome", {}),
                                        shortcutHintFor(shortcuts_, "transportMetronomeOptions", {}));
    const auto punchKey = shortcutHintFor(shortcuts_, "transportTogglePunch", {});
    ruler_.setPunchShortcut(punchKey);
    transportBar_.setGlyphTooltip(
        transportBar_.getPunchButton(),
        synth::ui::formatShortcutHint("Punch In/Out (playing through the range records the armed tracks)", punchKey));
    transportBar_.setTapShortcut(shortcutHintFor(shortcuts_, "transportTapTempo", {}));
    transportBar_.setReadoutShortcut(shortcutHintFor(shortcuts_, "transportCycleTimeDisplay", {}));

    refreshShapeTooltips();
}

//==============================================================================
// Forwarded to the ruler and the playhead overlay -- the two sub-components that talk to the
// transport directly -- and to the clip-lane area (it only reads the time signature, for
// Snap::Bar).
void TimelinePanelComponent::setTransport(synth::TransportService* transport) {
    transport_ = transport; // this panel's own copy — see the member's comment
    viewState_.meter = transport != nullptr ? &transport->getTempoMap() : nullptr;
    ruler_.setTransport(transport);
    sectionStrip_->setTransport(transport);
    tempoLane_->setTransport(transport);
    playhead_.setTransport(transport);
    transportBar_.setTransport(transport);
    clipLaneArea_.setTransport(transport);
    pianoRoll_.setTransport(transport);
    drum_->grid.setTransport(transport);
    audioEditor_->editor.setTransport(transport);
    automationLanes_.setTransport(transport);
}

// Forwarded straight to the transport bar's own metronome toggle -- see
// TimelineTransportBar::setMetronome.
void TimelinePanelComponent::setMetronome(synth::Metronome* metronome) { transportBar_.setMetronome(metronome); }

// Two jobs: hand the snapshot to the playhead overlay, which owns its display-rate frames
// (playing, a clip preview or a locate glide only) from the play/stop transitions it sees here (see
// TimelinePlayheadOverlay.h); and diff the small slice of transport state the RULER paints (time signature + loop
// trio), repainting it only on a change. The position is deliberately NOT part of that diff: the playhead is the only
// thing that moves with it, and it repaints its own strip. Same gated idiom as the status bar's 5 Hz poll.
void TimelinePanelComponent::updateFromTransport(const synth::TransportService::PositionSnapshot& snapshot,
                                                 double outputLatencySeconds) {
    ++transportUpdateCount_;
    lastOutputLatencySeconds_ = outputLatencySeconds;
    playhead_.updateFromTransport(snapshot, outputLatencySeconds);
    transportBar_.updateFromTransport(snapshot);
    ruler_.refreshClockLabels();
    pianoRoll_.refreshSongKey(); // a following clip's key moves with the song key (one comparison when steady)
    // The lane headers' value readouts ride this same poll (nothing runs while the beat stands still).
    const int visibleTop = (int)std::llround(viewState_.trackScrollY);
    automationLanes_.tickReadouts(snapshot.ppq, visibleTop,
                                  visibleTop + trackHeaderViewport_.getMaximumVisibleHeight());
    // The modulator rows' live values (an edit on the canvas card shows there) ride it too.
    automationLanes_.tickModulatorValues(visibleTop, visibleTop + trackHeaderViewport_.getMaximumVisibleHeight());

    // Follow playhead: keep the (latency-compensated) playhead on screen, per mode. Gated on
    // playing/enabled/roll-closed/ no-drag-in-flight, so a stopped transport, the feature off, the piano roll open (it
    // follows on its own) or a clip drag in progress cost nothing here. No new timer: Page rides this 10 Hz poll,
    // Smooth the playhead's display-rate frames.
    drum_->grid.setTransportPlaying(snapshot.playing);
    pianoRoll_.getClipLoop().transportChanged(snapshot.playing); // the song takes over, or hands over to the clip
    if (follow_.enabled && snapshot.playing && !clipEditorOpen() && !clipLaneArea_.isDragInProgress() &&
        viewState_.pixelsPerBeat > 0.0) {
        followViewToBeat(follow_.mode == FollowMode::Page ? playhead_.getTargetBeat() : playhead_.getDrawnBeat());
    }

    // The punch flags glide to a range changed by a key, an undo or a project load (a diff inside: idle costs nothing).
    ruler_.syncPunchFlags();

    // Nothing else repaints the ruler when the time signature or the loop range changes from
    // OUTSIDE its own mouse gestures (a preset/bundle load, a host tempo map, the transport
    // controls), so this poll is where that is noticed. Diffed, not unconditional: an idle poll
    // repaints nothing.
    const RulerTransportState state{
        snapshot.timeSigNumerator, snapshot.timeSigDenominator,
        snapshot.looping,          snapshot.loopStartPpq,
        snapshot.loopEndPpq,       transport_ != nullptr ? transport_->getTempoMapRevision() : 0u};
    if (!hasRulerState_) {
        hasRulerState_ = true;
        rulerState_ = state;
        // The panel polls only while the timeline shows, so this can be the first look after a load: draw what the
        // song holds, at once.
        ruler_.adoptTempoChips();
        tempoLane_->sync();
        repaint();
        return;
    }
    if (state == rulerState_)
        return;

    const bool timeSigChanged = state.timeSigNumerator != rulerState_.timeSigNumerator ||
                                state.timeSigDenominator != rulerState_.timeSigDenominator ||
                                state.tempoRevision != rulerState_.tempoRevision; // bar lines or clip lengths moved
    rulerState_ = state;
    ruler_.syncTempoChips();
    tempoLane_->sync(); // an undo, the popover or a load changed the tempo
    // The lanes grid's bar spacing comes from the time signature too — but only that, so a mere
    // loop change costs the ruler strip alone.
    if (timeSigChanged) {
        repaint();
        timeSignatureChanged();
    }
}

// The panel listens to the doc and rebuilds/refreshes the track headers on every notification --
// that is the ONLY thing that updates them: no timer, no polling. Also forwarded to the clip-lane
// area, which runs the same "set doc, refresh once" seam (TimelineClipLaneArea::setTimelineDoc).
void TimelinePanelComponent::setTimelineDoc(synth::TimelineDoc* doc) {
    if (doc_ == doc)
        return;
    if (drum_ != nullptr)
        drum_->grid.stopClipPreview(); // a loop belongs to the project it was started in
    pianoRoll_.getClipLoop().stop();
    if (doc_ != nullptr)
        doc_->removeListener(this);
    doc_ = doc;
    if (doc_ != nullptr)
        doc_->addListener(this);
    // Before the header rebuild, so the first layout already carries the lanes' rows. Lane and
    // track ids from the old doc mean nothing against a new one: fold state and selection reset.
    selectedAutomationLane_ = {};
    automationLanes_.setTimelineDoc(doc_);
    if (doc_ != nullptr)
        freezeUi().sync(*doc_, undoManager_); // a new document's frozen tracks are at rest, before their rows exist
    takeLanes().setTimelineDoc(doc_);
    routingPane_.setDoc(doc_);
    // A row reads the doc it was built against, and syncTrackHeaders() keeps rows by track id, which a new doc can
    // reuse: every row is built afresh against the new one.
    trackHeaderList_.headers.clear();
    syncTrackHeaders();
    refreshRoutingPane();
    if (audioEditor_->editor.isOpen())
        closeAudioClipEditor(); // its clip belongs to the old document
    clipLaneArea_.setTimelineDoc(doc_);
    pianoRoll_.setTimelineDoc(doc_);
    drum_->grid.setTimelineDoc(doc_);
    // The ruler draws (and edits) the doc's MARKERS — see TimelineRulerComponent's class comment
    // for why it never listens to the doc itself: this panel's timelineChanged() repaints it.
    ruler_.setTimelineDoc(doc_);
    sectionStrip_->setTimelineDoc(doc_);
    retargetFolders(false); // a project's folders are at rest, never animated into place
    applyFolderFold();
    syncAutomationLanes();
}

// It is MainComponent's existing AppUndoManager that gets forwarded here -- see the header for the
// undo-granularity contract this produces. Same degrade-gracefully contract every other
// non-owning setter here has.
void TimelinePanelComponent::setUndoManager(AppUndoManager* undoManager) {
    undoManager_ = undoManager;
    clipLaneArea_.setUndoManager(undoManager);
    routingPane_.setUndoManager(undoManager);
    for (auto* header : trackHeaderList_.headers)
        header->colourGlide().setUndoManager(undoManager);
    pianoRoll_.setUndoManager(undoManager);
    drum_->grid.setUndoManager(undoManager);
    automationLanes_.setUndoManager(undoManager);
    // Marker drag/rename/recolour/delete are real edits and belong on the same one undo stack.
    ruler_.setUndoManager(undoManager);
    sectionStrip_->setUndoManager(undoManager); // making, moving and deleting sections are edits on the same stack
    tempoLane_->setRestoreSource(undoManager);
}

} // namespace synth::ui
