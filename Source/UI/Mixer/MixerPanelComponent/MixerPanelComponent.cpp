// Concern: MixerPanelComponent's rebuild-from-snapshot and click-to-select-macro
// routing (shared by every column kind's onColumnClicked/onEditOnCanvas/onMakeChannelRequested).
#include "MixerPanelComponent.h"
#include <unordered_map>
#include <utility>

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MidiRemote/RemoteModel.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/ChannelMacroLookup.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerPanelInternal.h"
#include "Modules/ChannelStripModule.h"
#include "Timeline/TrackFolders.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroFoldAnimator/MacroFoldAnimator.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneToolCursors.h"

namespace synth::ui {

namespace {
// Horizontal step between the four cards a new bus channel places on the canvas.
constexpr int kBusCardGap = 220;

const char* const kEmptyHintText =
    "No channels yet. Add a track from the Timeline's Add Track button, or a bus with Add Bus above.";
} // namespace

MixerPanelComponent::MixerPanelComponent()
    : columnFollower_(makeColumnFollower()) {
    // The mixer's own keyboard-focus region ROOT (docs/control/shortcuts.md's "Mixer column
    // navigation") -- every child control gives up keyboard focus (see MixerColumnComponent's own
    // ctor comment), so this panel must claim it instead, or grabKeyboardFocus() has nothing to
    // land on.
    setWantsKeyboardFocus(true);
    addAndMakeVisible(viewport_);
    viewport_.setViewedComponent(&content_, false);
    columnFollower_->onScrolled = [this] {
        if (columnReorder_.isDragging() && columnReorder_.dragTo(columnFollower_->locate()))
            placeLiftedColumns();
    };
    content_.onPaint = [this](juce::Graphics& g) { paintColumnDragChrome(g); };
    viewport_.setScrollBarsShown(false, true);
    viewport_.setWantsKeyboardFocus(false);
    viewport_.onScrolled = [this] { syncVerticalScroll(viewport_); };
    for (auto* zone : {&leftZone_, &rightZone_}) {
        addChildComponent(zone->viewport);
        addChildComponent(zone->divider);
        zone->viewport.setViewedComponent(&zone->content, false);
        zone->viewport.setWantsKeyboardFocus(false);
        zone->viewport.onScrolled = [this, zone] { syncVerticalScroll(zone->viewport); };
        zone->divider.setInterceptsMouseClicks(false, false);
    }
    // Always shown, even with no columns: "Add Bus" is how an empty mixer gets its first bus.
    addAndMakeVisible(toolbar_);
    addChildComponent(sidePane_);
    toolbar_.bindSidePane(sidePane_);
    sidePane_.setContent(&zonesPane_);
    sidePane_.onOccupiedWidthChanged = [this] { resized(); };
    zonesPane_.onSetZone = [this](const juce::String& id, synth::MixerZone zone) { pinChannel(id, zone); };
    zonesPane_.onDropInZone = [this](const juce::String& id, synth::MixerZone zone, const juce::String& beforeId) {
        dropChannelInZone(id, zone, beforeId);
    };
    zonesPane_.onMoveWithinZone = [this](const juce::String& id, const juce::String& target) {
        moveChannelWithinZone(id, target);
    };
    zonesPane_.onSetHidden = [this](const juce::String& id, bool hidden) { setChannelHidden(id, hidden); };
    zonesPane_.onSoloShow = [this](const juce::String& id) { soloShowChannel(id); };
    zonesPane_.onShowAll = [this] { showAllChannels(); };
    // Escape or Right in the side pane's list (Return or Escape in its filter box) comes back to the panel, whose strip
    // ring returns with the keys.
    zonesPane_.onFocusReleased = [this] {
        grabKeyboardFocus();
        noteKeyboardMoved();
        syncFocusVisuals();
        repaint();
    };
    toolbar_.shortcutTextFor = [this](MixerSection section) { return sectionToggleShortcutText(section); };
    toolbar_.setLayout(sectionLayout_);
    refreshShortcutHints();
    toolbar_.onAddBus = [this] {
        createBus();
        rebuild(); // the new bus's own column, without waiting for the owner's reconcile
    };
    toolbar_.onResetMeters = [this] { resetAllMeterReadouts(); };
    toolbar_.onAllEqs = [this](juce::Component& button) { openAllEqs(&button); };
    onOpenEqWindow = [this](juce::AudioProcessorGraph::NodeID nodeId) { openEqWindowOnCanvas(nodeId); };
    wireSectionLayout();
    wireSectionFades();

    // A direct child of THIS panel, not content_/viewport_ (which scroll and would clip or
    // slide it). This panel is the single focusable leaf, so the hint is purely decorative: no
    // keyboard focus, no mouse hit-testing.
    addChildComponent(emptyHint_);
    emptyHint_.setWantsKeyboardFocus(false);
    emptyHint_.setInterceptsMouseClicks(false, false);
    emptyHint_.setJustificationType(juce::Justification::centred);
    emptyHint_.setText(kEmptyHintText, juce::dontSendNotification);
    emptyHint_.setTitle(kEmptyHintText); // accessibility: name equals the visible text
    setTitle("Mixer");
    setComponentID("mixerPanel");
    topBarRingProbe_ = makeKeyRingProbe(topBarRing_, "mixerTopBarRing");
    // Down from the bar lands on the strip the keys were last on, else the first one: never on an unringed panel.
    topBarRing_.onDown = [this] {
        if (focusedColumnIndex_ < 0 && !columnEntries_.empty())
            setFocusedColumnIndex(0);
        keyboardAway_ = false;
        syncFocusVisuals();
        repaint();
    };
    addChildComponent(*topBarRingProbe_);
    focusedColumnProbe_ =
        makeLaneStateProbe("mixerFocusedColumn", [this](juce::DynamicObject& into) { fillFocusedColumnState(into); });
    addChildComponent(*focusedColumnProbe_);
    addMouseListener(&clickFocus_, true);
}

std::unique_ptr<viewport_drag_scroll::ViewportDragFollower> MixerPanelComponent::makeColumnFollower() {
    return std::make_unique<viewport_drag_scroll::ViewportDragFollower>(*this, 48);
}

void MixerPanelComponent::edgeFollowFrameForTest() { columnFollower_->frameForTest(); }

MixerPanelComponent::~MixerPanelComponent() { removeMouseListener(&clickFocus_); }

// `meterReader` defaults to the pre-existing `MeterReader::Mixer` slot -- the Mixer's
// optional second live view (MixerMirrorController) passes `MeterReader::MixerMirror` instead, so
// its columns' meter polls never race the docked view's for the same consume-on-read latch slot
// (Source/Mixer/PeakMeterLatch.h). Threaded straight through to every strip/Master column configure()
// call below, and into masterColumn_'s post-insert outputPeakProvider.
void MixerPanelComponent::configure(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc, synth::MacroSet& macros,
                                    AppUndoManager& undoManager, GraphEditor& graphEditor, AudioEngine& audioEngine,
                                    synth::MeterReader meterReader) {
    graph_ = &graph;
    doc_ = &doc;
    macros_ = &macros;
    undoManager_ = &undoManager;
    colourWatch_ = RestoreWatch(undoManager.getRestoreSerial());
    graphEditor_ = &graphEditor;
    audioEngine_ = &audioEngine;
    meterReader_ = meterReader;
    directColumn_ = std::make_unique<MixerDirectColumn>();
    directColumn_->configure(graph);
    directColumn_->onMakeChannelRequested = [this](juce::AudioProcessorGraph::NodeID source) {
        if (onMakeChannelForNode)
            onMakeChannelForNode(source);
    };
    masterColumn_ = std::make_unique<MixerMasterColumn>();
    directFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{directColumn_.get()});
    masterFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{masterColumn_.get()});
    masterColumn_->setSectionLayout(sectionLayout_);
    masterColumn_->configure(graph, undoManager, macros, graphEditor, audioEngine, meterReader_);
    // Post-insert level for the Master meter once the chain has inserts (docs/mixer/meters.md).
    masterColumn_->outputPeakProvider = [this](int leg) -> float {
        return audioEngine_ != nullptr ? audioEngine_->takeOutputMeterPeak(meterReader_, leg) : 0.0f;
    };
    masterColumn_->onEditOnCanvas = [this](const juce::String& target) { revealOnCanvas(target); };
    masterColumn_->onFocusModule = [this](const juce::String& uuid) { revealModuleOnCanvas(uuid); };
    masterColumn_->onRowAdded = [this](MixerRowKind kind, int key) {
        noteRowAdded(ColumnEntry::Kind::Master, {}, kind, key);
    };
    masterColumn_->onMutated = [this] {
        if (onGraphMutated)
            onGraphMutated();
    };
    // onLiveMixerStateChanged is deliberately NOT in copyWiringFrom()'s blanket copy below --
    // each instance's own copy must reach its SIBLING's refreshLiveMixerVisuals() (BottomDockComponent/
    // MixerMirrorController do that cross-wire), never its own, or an instance would refresh itself
    // instead of the other live view.
    masterColumn_->onLiveStateChanged = [this] {
        if (onLiveMixerStateChanged)
            onLiveMixerStateChanged();
    };
    masterColumn_->onResetAllMetersRequested = [this] { resetAllMeterReadouts(); };
    masterColumn_->getInsertList().bypassShortcutText = [this] { return bypassShortcutText(); };
    masterColumn_->getInsertList().rowKeysText = [this] { return rowKeysText(); };
    // Master's chain node is only known once its column is set; the settle names it per call.
    wireInsertReorder(masterColumn_->getInsertList(), {});
    wireHeaderMenus();
}

// Everything MainComponent wires directly onto a panel instance (never touched by
// configure() above, which only wires the panel's OWN internal callbacks) -- the one-shot setup a
// freshly created MixerMirrorController view needs so a right-click MIDI-learn menu, solo-learn
// arming, MIDI Remote doc lookups and the M/S/R keyboard shortcuts all resolve the same way the
// docked panel's already do. Deliberately does NOT copy per-view state (columnEntries_,
// focusedColumnIndex_, scroll position) -- those stay independent by design (each view is its own
// live view of the same model, not a clone of the other's on-screen state).
void MixerPanelComponent::copyWiringFrom(const MixerPanelComponent& other) {
    onMakeChannelForNode = other.onMakeChannelForNode;
    onGraphMutated = other.onGraphMutated;
    onArmTrack = other.onArmTrack;
    buildTrackColourPicker = other.buildTrackColourPicker;
    onMoveTrack = other.onMoveTrack;
    onDuplicateTrack = other.onDuplicateTrack;
    selectionHost_ = other.selectionHost_;
    onPublishMidiRemoteAssignments = other.onPublishMidiRemoteAssignments;
    onSoloMidiLearnRequested = other.onSoloMidiLearnRequested;
    onSoloMidiForgetRequested = other.onSoloMidiForgetRequested;
    onQuerySoloMidiMapping = other.onQuerySoloMidiMapping;
    setMidiRemoteDoc(other.midiRemoteDoc_);
    setShortcutManager(other.shortcuts_);
    setViewDoc(other.viewDoc_);
    onMixerViewChanged = other.onMixerViewChanged;
    setSettingsStore(other.settings_);
}

// `targetId` is either a macro id directly (the editOnCanvasTargetUuid of a branching chain, per MixerModel.h's own
// contract) or a node uuid (a column's own strip uuid) -- try the macro id first, then "which macro (if any) boxes
// this node", else the node itself (docs/mixer/panel.md#what-the-mixer-shows: "clicking a column selects its macro",
// falling back to the node when it isn't boxed).
std::optional<MixerPanelComponent::CanvasTarget>
MixerPanelComponent::resolveCanvasTarget(const juce::String& targetId) const {
    if (graph_ == nullptr || macros_ == nullptr || targetId.isEmpty())
        return std::nullopt;
    if (macros_->find(targetId) != nullptr)
        return CanvasTarget{targetId, {}};
    if (const auto* macro = synth::nearestChannelMacro(*graph_, *macros_, targetId))
        return CanvasTarget{macro->id, {}};
    for (auto* node : graph_->getNodes())
        if (node != nullptr && node->properties["uuid"].toString() == targetId)
            return CanvasTarget{{}, node->nodeID};
    return std::nullopt;
}

void MixerPanelComponent::selectOnCanvas(const juce::String& targetId) {
    if (modifiedHeaderPress_) // a Cmd/Shift press on a header edits the track selection only
        return;
    if (graphEditor_ == nullptr || macros_ == nullptr || targetId.isEmpty())
        return;
    if (onRevealCanvas)
        onRevealCanvas();
    const auto target = resolveCanvasTarget(targetId);
    if (!target)
        return;
    if (target->macroId.isNotEmpty())
        graphEditor_->getMacroController().selectMacro(target->macroId, false);
    else
        graphEditor_->selectModule(target->nodeId, false);
}

// The "Edit on canvas" button: the same selection as a header click, and the canvas is brought to it, so the press
// always shows something even when the cards were off screen.
void MixerPanelComponent::revealOnCanvas(const juce::String& targetId) {
    selectOnCanvas(targetId);
    const auto target = resolveCanvasTarget(targetId);
    if (graphEditor_ == nullptr || !target)
        return;
    if (target->macroId.isNotEmpty()) {
        if (const auto* macro = macros_->find(target->macroId))
            graphEditor_->flyViewTo(macro->bounds.toFloat().getCentre());
        return;
    }
    for (auto* comp : graphEditor_->getModuleComponents())
        if (comp != nullptr && comp->getNodeId() == target->nodeId)
            graphEditor_->flyViewTo(comp->getBounds().toFloat().getCentre());
}

// Unlike revealOnCanvas, the target is the module itself even when a channel macro boxes it. A module inside a
// collapsed macro has no visible card, so each collapsed ancestor (outermost first) unfolds through the undoable
// setMacroCollapsed the card's own expand button uses; the view centres once the unfold has landed (at once when
// nothing animates).
void MixerPanelComponent::revealModuleOnCanvas(const juce::String& moduleUuid) {
    if (graphEditor_ == nullptr || graph_ == nullptr || macros_ == nullptr || moduleUuid.isEmpty())
        return;
    juce::AudioProcessorGraph::NodeID nodeId;
    for (auto* node : graph_->getNodes())
        if (node != nullptr && node->properties["uuid"].toString() == moduleUuid)
            nodeId = node->nodeID;
    if (nodeId == juce::AudioProcessorGraph::NodeID{})
        return;
    if (onRevealCanvas)
        onRevealCanvas();
    std::vector<juce::String> collapsedAncestors;
    for (const auto* macro = macros_->findByMember(moduleUuid); macro != nullptr;
         macro = macro->parentId.isEmpty() ? nullptr : macros_->find(macro->parentId))
        if (macro->collapsed)
            collapsedAncestors.insert(collapsedAncestors.begin(), macro->id);
    for (const auto& id : collapsedAncestors)
        graphEditor_->getMacroController().setMacroCollapsed(id, false);
    graphEditor_->selectModule(nodeId, false);

    // Card bounds are final the moment the unfold starts (only the drawing glides), so the view flies to the module
    // now and the macro opens while it travels. A module whose bounds still move once the unfold settles gets one
    // retarget there.
    auto moduleCentre = [safe = juce::Component::SafePointer<MixerPanelComponent>(this),
                         nodeId]() -> std::optional<juce::Point<float>> {
        if (safe == nullptr || safe->graphEditor_ == nullptr)
            return std::nullopt;
        for (auto* comp : safe->graphEditor_->getModuleComponents())
            if (comp != nullptr && comp->getNodeId() == nodeId)
                return comp->getBounds().toFloat().getCentre();
        return std::nullopt;
    };
    const auto flownTo = moduleCentre();
    if (flownTo)
        graphEditor_->flyViewTo(*flownTo);
    if (graphEditor_->getCardGlide().fold().isLive())
        graphEditor_->getCardGlide().fold().whenSettled(
            [safe = juce::Component::SafePointer<MixerPanelComponent>(this), moduleCentre, flownTo] {
                const auto now = moduleCentre();
                if (safe != nullptr && safe->graphEditor_ != nullptr && now && now != flownTo)
                    safe->graphEditor_->flyViewTo(*now);
            });
}

namespace {
// Every colour a strip's dot can take: the tracks' and, for a bus or a shared channel, the macros'.
std::vector<juce::uint32> currentTrackColours(const synth::TimelineDoc& doc, const synth::MacroSet& macros) {
    std::vector<juce::uint32> colours;
    for (const auto& macro : macros.getAll())
        colours.push_back(macro.colour.getARGB());
    for (const auto& track : doc.getTracks()) {
        colours.push_back(track.colourArgb);
        // A folder's M rings and dims the strips of every track inside it, and moving a track in or out changes that.
        colours.push_back(synth::mutingFolderOf(doc, track) != nullptr ? 1u : 0u);
    }
    return colours;
}
} // namespace

// Re-tints each channel column and its side pane row from the current track and macro colours without rebuilding it. A
// no-op unless one actually changed since the last rebuild/refresh, so it is safe to call on every TimelineDoc
// notification.
void MixerPanelComponent::refreshTrackColours() {
    if (graph_ == nullptr || doc_ == nullptr || macros_ == nullptr || columnsUnbound_)
        return;
    const bool restored =
        undoManager_ != nullptr && colourWatch_.take(undoManager_->isRestoring(), undoManager_->getRestoreSerial());
    auto colours = currentTrackColours(*doc_, *macros_);
    if (colours == trackColoursSeen_)
        return;
    trackColoursSeen_ = std::move(colours);

    // Each column's widget is found through one map, not a scan of every column per column.
    std::unordered_map<juce::uint32, MixerColumnComponent*> widgetOf;
    for (const auto& entry : columnEntries_)
        if (entry.kind == ColumnEntry::Kind::Strip)
            widgetOf.emplace(entry.nodeId.uid, static_cast<MixerColumnComponent*>(entry.component));
    const auto snapshot = synth::buildMixerSnapshot(*graph_, *doc_, *macros_);
    for (const auto& column : snapshot.columns) {
        if (column.kind == synth::MixerColumn::Kind::Strip || column.kind == synth::MixerColumn::Kind::Bus)
            zonesPane_.setChannelColour(column.uuid, column.colour, restored); // a hidden channel has a row too
        if (const auto it = widgetOf.find(column.nodeId.uid); it != widgetOf.end()) {
            it->second->setHeaderColour(column.colour, restored);
            it->second->setMutedByFolder(mutedByFolderFor(column)); // eases the ring and the dot (DrawnMuted.h)
            it->second->refreshMuteSoloVisual();
        }
    }
}

// The snapshot is the one source both the columns and the side pane read, so ordering it here keeps them
// in agreement. Track-less columns keep the positions they occupy; only which of them sits where changes.
// Hidden buses stay in the saved order (busUuidsInOrder_) so a drag merges into the full list.
void MixerPanelComponent::applySavedBusOrder(synth::MixerSnapshot& snapshot) {
    std::vector<size_t> slots;
    std::vector<juce::String> uuids;
    for (size_t i = 0; i < snapshot.columns.size(); ++i) {
        const auto& column = snapshot.columns[i];
        const bool channel =
            column.kind == synth::MixerColumn::Kind::Strip || column.kind == synth::MixerColumn::Kind::Bus;
        if (channel && column.feedingTracks.empty()) {
            slots.push_back(i);
            uuids.push_back(column.uuid);
        }
    }
    busUuidsInOrder_ = viewDoc_->orderBuses(uuids);

    std::vector<synth::MixerColumn> original;
    for (auto slot : slots)
        original.push_back(snapshot.columns[slot]);
    for (size_t n = 0; n < slots.size(); ++n) {
        const auto source = std::find_if(original.begin(), original.end(),
                                         [&](const synth::MixerColumn& c) { return c.uuid == busUuidsInOrder_[n]; });
        if (source != original.end())
            snapshot.columns[slots[n]] = *source;
    }
}

void MixerPanelComponent::rebuild() {
    if (graph_ == nullptr || doc_ == nullptr || macros_ == nullptr)
        return;
    auto snapshot = synth::buildMixerSnapshot(*graph_, *doc_, *macros_);
    applySavedBusOrder(snapshot);
    rebuildFrom(std::move(snapshot));
}

void MixerPanelComponent::rebuildFrom(synth::MixerSnapshot snapshot) {
    staleCheckPending_ = false;
    rebuildPending_ = false;
    ++rebuildCount_;
    const bool rowsMoved = std::exchange(rowsMoved_, false);
    // Whether this rebuild is an undo's or redo's: one inside the restore, or the first after it (a bypass or a rename
    // restores no structure, so the panel's refresh runs once the restore has finished). Same rule as RestoreWatch.
    if (undoManager_ != nullptr) {
        const bool inRestore = undoManager_->isRestoring();
        const int serial = undoManager_->getRestoreSerial();
        restoredRebuild_ = inRestore || serial != restoreSerialSeen_;
        restoreSerialSeen_ = inRestore ? serial + 1 : serial;
    }
    pickedRebuild_ = ColourPick::takeSince(colourPickSeen_);

    // Every column below is either still bound or built and bound fresh (an unbound one is never kept), so whatever
    // unbindAllColumns() or unbindColumnsFor() detached is live again once this returns.
    columnsUnbound_ = false;
    masterColumnUnbound_ = false;
    noteColumnSetComing(snapshot);
    const auto standing =
        !committingColumnDrag_ && canAnimateColumnMotion() ? stripPlaces() : std::vector<StripPlace>{};
    // A drag still held would be left waiting on a header that is about to be destroyed; a drop
    // settling in (or being committed by endColumnDrag) survives, its columns are re-found by uuid.
    if (!committingColumnDrag_ && (columnReorder_.isDragging() || columnReorder_.isPressed()))
        discardColumnDrag();

    // Capture the currently focused column's IDENTITY before the columns it points at are
    // destroyed below -- resolveFocusAfterRebuild() re-finds it afterwards by identity (uuid, or
    // kind alone for Direct), never by the raw index, which an unrelated strip insert/removal
    // elsewhere in the column order would otherwise silently reattach to the wrong column.
    const bool hadFocus = focusedColumnIndex_ >= 0 && focusedColumnIndex_ < (int)columnEntries_.size();
    const auto previousKind = hadFocus ? columnEntries_[(size_t)focusedColumnIndex_].kind : ColumnEntry::Kind::Strip;
    const auto previousUuid = hadFocus ? columnEntries_[(size_t)focusedColumnIndex_].uuid : juce::String();
    columnEntries_.clear();
    focusedColumnIndex_ = -1;

    snapshotShown_ = snapshot;
    const bool restoreStep = undoManager_ != nullptr && undoManager_->isLatestStepRestore();
    for (const auto& column : snapshot.columns)
        rowArrivals_[column.uuid].observe(column, restoreStep);
    trackColoursSeen_ = currentTrackColours(*doc_, *macros_);

    // A strip column whose column did not change is kept as it is (MixerPanelColumnReuse.cpp): re-creating every
    // column made each edit and undo grow with the number of channels.
    auto previous = releaseStripColumns();
    std::vector<juce::String> shown, gone;
    for (const auto& column : snapshot.columns) {
        // Strips AND buses: a bus is an ordinary strip column with a BUS badge and a feeding-strips
        // source line (docs/mixer/sends-and-buses.md), not a column kind of its own with its own widget.
        if (column.kind != synth::MixerColumn::Kind::Strip && column.kind != synth::MixerColumn::Kind::Bus)
            continue;
        // A hidden channel gets no column at all; its zone is kept, so showing it again puts it back.
        const auto channelId = channelIdFor(column);
        if (viewDoc_->isHidden(channelId))
            continue;
        if (previous.count(column.uuid) == 0)
            shown.push_back(column.uuid);
        auto widget = takeOrBuildStripColumn(previous, column, channelId);

        ColumnEntry entry;
        entry.kind = ColumnEntry::Kind::Strip;
        entry.component = widget.get();
        entry.nodeId = column.nodeId;
        entry.uuid = column.uuid;
        entry.channelId = channelId;
        entry.zone = viewDoc_->getZone(channelId);
        entry.linkedToTrack = column.linkedToTrack;
        entry.feedingTracks = column.feedingTracks;
        columnEntries_.push_back(std::move(entry));

        stripColumns_.push_back(std::move(widget));
    }
    for (const auto& [uuid, widget] : previous) { // the columns no longer shown
        stripColumnState_.erase(widget.get());
        gone.push_back(uuid);
    }
    previous.clear();
    noteColumnSetChange(shown, gone);

    if (directColumn_ != nullptr) {
        const bool showDirect = snapshot.hasDirect && !viewDoc_->isHidden(synth::MixerViewDoc::kDirectId);
        // Faded in or out; a fade target is never made visible by hand (it would skip the fade).
        directFade_->setShown(showDirect);
        if (showDirect) {
            directColumn_->refreshEnablement();
            content_.addChildComponent(*directColumn_);

            ColumnEntry entry;
            entry.kind = ColumnEntry::Kind::Direct;
            entry.component = directColumn_.get();
            entry.channelId = synth::MixerViewDoc::kDirectId;
            entry.zone = viewDoc_->getZone(entry.channelId);
            columnEntries_.push_back(std::move(entry));
        }
    }
    if (masterColumn_ != nullptr) {
        masterFade_->setShown(snapshot.hasMaster);
        if (snapshot.hasMaster) {
            for (const auto& column : snapshot.columns)
                if (column.kind == synth::MixerColumn::Kind::Master) {
                    masterColumn_->setRestoreRebuild(restoredRebuild_ || rowsMoved);
                    masterColumn_->setAddedInsertRows(rowArrivals_[column.uuid].inserts.newKeys());
                    masterColumn_->setColumn(column);

                    ColumnEntry entry;
                    entry.kind = ColumnEntry::Kind::Master;
                    entry.component = masterColumn_.get();
                    entry.nodeId = column.nodeId;
                    entry.uuid = column.uuid;
                    entry.channelId = synth::MixerViewDoc::kMasterId;
                    entry.zone = viewDoc_->getZone(entry.channelId);
                    columnEntries_.push_back(std::move(entry));
                }
            content_.addChildComponent(*masterColumn_);
        }
    }

    assignZones();
    publishChannelsToPane(snapshot);

    // An empty graph (no strips, no Direct, no Master -- a brand-new project) otherwise
    // rendered a blank panel with nothing telling the user how to get started.
    emptyHintFade_.setShown(columnEntries_.empty());

    resolveFocusAfterRebuild(hadFocus, previousKind, previousUuid);
    reconcileRowFocus();
    applyPendingAddedRow();
    syncFocusVisuals();
    syncTrackSelectionVisuals();

    resized();
    // A replaced column's lists go back to where they were scrolled before the focused row is revealed.
    for (const auto& [uuid, carry] : std::exchange(pendingScrollCarries_, {}))
        for (auto& column : stripColumns_)
            if (column != nullptr && column->getUuid() == uuid)
                column->restoreScroll(carry);
    syncRowVisuals(); // again, now the columns have a height to scroll the focused row into
    if (std::exchange(autoColumnFinish_, false))
        finishColumnChange();
    glideReorderedStrips(standing);

    // An insert or send row that came or went in a rebuilt column opens or closes where it was.
    const auto rowMotions = std::exchange(pendingRowMotions_, {});
    for (const auto& [uuid, snapshot] : rowMotions)
        for (auto& column : stripColumns_)
            if (column != nullptr && column->getUuid() == uuid)
                column->playRowMotion(snapshot, restoredRebuild_, rowArrivals_[uuid], rowsMoved);

    // A dropped send row glides into its slot on the new column of the same strip; the pending
    // settle is cleared whether or not that column exists.
    const auto settle = std::exchange(pendingSendSettle_, PendingSendSettle{});
    if (settle.row >= 0)
        for (auto& column : stripColumns_)
            if (column != nullptr && column->getNodeId() == settle.strip)
                column->startSendSettle(settle.row, settle.fromY);
    playInsertSettle();
}

juce::AudioProcessorGraph::NodeID MixerPanelComponent::createBus() {
    if (graph_ == nullptr || macros_ == nullptr || undoManager_ == nullptr || graphEditor_ == nullptr)
        return {};

    // Core cannot size canvas cards (ChannelFlows.h's DefaultChannelLayout contract), so the
    // positions are worked out here: one card row to the right of everything already placed.
    int rightmost = 0;
    for (auto* node : graph_->getNodes())
        if (node != nullptr)
            rightmost = juce::jmax(rightmost, (int)node->properties["x"]);
    const int x = rightmost + kBusCardGap;
    const synth::DefaultChannelLayout layout{{x, 0},
                                             {x + kBusCardGap, 0},
                                             {x + 2 * kBusCardGap, 0},
                                             {x + 3 * kBusCardGap, 0},
                                             {x + 4 * kBusCardGap, 0},
                                             [this](juce::AudioProcessor& processor, const juce::String& moduleType) {
                                                 graphEditor_->applyDualIODefaultTo(processor, moduleType);
                                             }};

    juce::AudioProcessorGraph::NodeID created;
    undoManager_->recordGraphAndMacroChange(*graph_, *macros_, [&] {
        const auto channel = synth::buildBusChannel(*graph_, layout);
        if (channel.strip == nullptr)
            return;
        created = channel.strip->nodeID;

        synth::Macro macro;
        macro.name = synth::busFallbackName(*graph_, created);
        macro.members = {channel.gateUuid, channel.eqUuid, channel.compressorUuid, channel.stripUuid};
        macros_->add(macro);
        // Core built Strip -> Master as plain edges; the bus leaves its macro by an output port like a track does.
        graphEditor_->routeChannelOutputThroughMacroPort(channel.stripUuid);
        graphEditor_->updateComponents();
    });

    if (created != juce::AudioProcessorGraph::NodeID{} && onGraphMutated)
        onGraphMutated();
    return created;
}

// This is the one place graph, TimelineDoc AND macros are all reachable at once, so the physical
// slot swap (synth::moveSendRow) and every automation lane it carries along
// (TimelineDoc::swapLaneParams) land in a SINGLE
// AppUndoManager::recordGraphTimelineAndMacroChange step
// (see docs/mixer/sends-and-buses.md#reordering-sends).
bool MixerPanelComponent::moveSendRow(juce::AudioProcessorGraph::NodeID stripNodeId, int fromRow, int toRow) {
    if (graph_ == nullptr || doc_ == nullptr || macros_ == nullptr || undoManager_ == nullptr ||
        graphEditor_ == nullptr || fromRow == toRow)
        return false;

    bool changed = false;
    auto mutation = [&] {
        std::vector<std::pair<int, int>> swaps;
        if (!synth::moveSendRow(*graph_, stripNodeId, fromRow, toRow, &swaps))
            return;
        changed = true;

        // Replay the exact same slot-swap sequence against every automation lane AND every
        // MIDI Learn assignment bound to either swapped slot's sendNLevel/sendNPan, inside the SAME
        // transaction -- a send's lane and its hardware mapping both follow it, same as its cables
        // and parameter values (docs/mixer/sends-and-buses.md#reordering-sends).
        if (auto* node = graph_->getNodeForId(stripNodeId)) {
            const juce::String uuid = node->properties["uuid"].toString();
            if (uuid.isNotEmpty())
                for (const auto& swap : swaps) {
                    const auto levelA = ChannelStripModule::getSendLevelParameterId(swap.first);
                    const auto levelB = ChannelStripModule::getSendLevelParameterId(swap.second);
                    const auto panA = ChannelStripModule::getSendPanParameterId(swap.first);
                    const auto panB = ChannelStripModule::getSendPanParameterId(swap.second);
                    doc_->swapLaneParams(uuid, levelA, levelB);
                    doc_->swapLaneParams(uuid, panA, panB);
                    if (midiRemoteDoc_ != nullptr) {
                        midiRemoteDoc_->swapParameterAssignments(uuid, levelA, levelB);
                        midiRemoteDoc_->swapParameterAssignments(uuid, panA, panB);
                    }
                }
        }
        graphEditor_->updateComponents();
    };

    undoManager_->recordGraphTimelineAndMacroChange(*graph_, *doc_, *macros_, mutation, midiRemoteDoc_, [this] {
        if (onPublishMidiRemoteAssignments)
            onPublishMidiRemoteAssignments();
    });

    // Republish right away too, not just on a later undo/redo restore -- recordGraphTimelineAndMacroChange's
    // postRestore only fires from perform()/undo() on the UNDO STACK, never for the initial edit itself.
    if (changed && midiRemoteDoc_ != nullptr && onPublishMidiRemoteAssignments)
        onPublishMidiRemoteAssignments();
    if (!changed)
        pendingSendSettle_ = {}; // a refused move rebuilds nothing, so nothing is left to settle
    return changed;
}

void MixerPanelComponent::unbindAllColumns() {
    for (auto& column : stripColumns_)
        if (column != nullptr) {
            column->unbindFromGraph();
            stripColumnState_[column.get()].unbound = true;
        }
    if (masterColumn_ != nullptr)
        masterColumn_->unbindFromGraph();
    // directColumn_ binds no parameters (no fader/pan/M-S -- MixerDirectColumn.h's own comment),
    // just a graph_ pointer to the (never freed here) AudioProcessorGraph object itself, so it has
    // nothing to unbind.
    columnsUnbound_ = true;
}

void MixerPanelComponent::visibilityChanged() {
    noteKeyboardMoved(); // hidden: no ring; shown again: the ring only if the keys are back on the panel
    if (!isVisible())
        return;
    const juce::ScopedValueSetter<bool> catchingUp(catchingUp_, true);
    if (rebuildPending_)
        rebuild();
    else if (staleCheckPending_) {
        staleCheckPending_ = false;
        rebuildIfStale();
    }
}

void MixerPanelComponent::rebuildWhenShown() {
    if (rebuildHoldDepth_ > 0)
        return;
    if (isVisible())
        rebuild();
    else
        rebuildPending_ = true;
}

void MixerPanelComponent::rebuildIfStale() {
    if (rebuildHoldDepth_ > 0)
        return;
    // A hidden panel does no work (docs/layout/rendering.md): the check waits for visibilityChanged(). Not isShowing():
    // headless tests have no peer, so it is always false there.
    if (!isVisible()) {
        staleCheckPending_ = true;
        return;
    }
    if (columnsUnbound_ || anyStripColumnUnbound()) {
        rebuild();
        return;
    }
    if (graph_ == nullptr || doc_ == nullptr || macros_ == nullptr)
        return;
    auto snapshot = synth::buildMixerSnapshot(*graph_, *doc_, *macros_);
    applySavedBusOrder(snapshot);
    if (snapshot.columns != snapshotShown_.columns || snapshot.hasDirect != snapshotShown_.hasDirect ||
        snapshot.hasMaster != snapshotShown_.hasMaster)
        rebuildFrom(std::move(snapshot));
}

// The reveal has no mark of its own: a strip shows only its selection wash and the key ring. The channel chip's reveal
// moves the keys onto the strip, so the ring is its "found it"; a controller's select only scrolls (the keys stay where
// the user is typing, and VoiceOver's cursor is not pulled away on every hardware select).
bool MixerPanelComponent::revealColumn(juce::AudioProcessorGraph::NodeID stripId, bool takeKeys) {
    for (size_t i = 0; i < columnEntries_.size(); ++i) {
        const auto& entry = columnEntries_[i];
        if (entry.kind != ColumnEntry::Kind::Strip ||
            static_cast<MixerColumnComponent*>(entry.component)->getNodeId() != stripId)
            continue;
        if (takeKeys) {
            exitRows();
            setFocusedColumnIndex((int)i);
            if (isShowing())
                grabKeyboardFocus();
        }
        scrollToColumn(entry);
        return true;
    }
    return false;
}

void MixerPanelComponent::setMidiLearnArmed(juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId) {
    midiLearnArmedNodeId_ = nodeId;
    for (auto& column : stripColumns_)
        if (column != nullptr)
            column->setMidiLearnArmedParam(column->getNodeId() == nodeId ? paramId : juce::String());
    if (masterColumn_ != nullptr)
        masterColumn_->setMidiLearnArmedParam(masterColumn_->getNodeId() == nodeId ? paramId : juce::String());
}

void MixerPanelComponent::clearMidiLearnArmed() {
    for (auto& column : stripColumns_)
        if (column != nullptr && column->getNodeId() == midiLearnArmedNodeId_)
            column->setMidiLearnArmedParam({});
    if (masterColumn_ != nullptr && masterColumn_->getNodeId() == midiLearnArmedNodeId_)
        masterColumn_->setMidiLearnArmedParam({});
    midiLearnArmedNodeId_ = {};
}

// Mirrors setMidiLearnArmed()/clearMidiLearnArmed() above -- kept as a separate
// nodeId-keyed pair rather than overloading paramId with a sentinel, since Solo has no
// juce::RangedAudioParameter identity to key on. Master has no Solo button (MixerMasterColumn.h),
// so only strip columns are ever touched.
void MixerPanelComponent::setMidiLearnArmedSolo(juce::AudioProcessorGraph::NodeID nodeId) {
    midiLearnArmedSoloNodeId_ = nodeId;
    for (auto& column : stripColumns_)
        if (column != nullptr)
            column->setMidiLearnArmedSolo(column->getNodeId() == nodeId);
}

void MixerPanelComponent::clearMidiLearnArmedSolo() {
    for (auto& column : stripColumns_)
        if (column != nullptr && column->getNodeId() == midiLearnArmedSoloNodeId_)
            column->setMidiLearnArmedSolo(false);
    midiLearnArmedSoloNodeId_ = {};
}

// The pick-target overlay's view of the mixer -- every strip column, plus Master's fader.
// The Direct column has nothing learnable. Columns that are not showing are skipped by the overlay.
void MixerPanelComponent::collectPickCandidates(std::vector<PickCandidate>& out) const {
    for (const auto& column : stripColumns_)
        if (column != nullptr)
            column->collectPickCandidates(out);
    if (masterColumn_ != nullptr)
        masterColumn_->collectPickCandidates(out);
}

// Called after something OTHER than a click on THIS instance changed mute/solo/
// pan-law -- a hardware nodeCommand press (MainComponentRemoteActionInvoker::invokeNodeCommand,
// via BottomDockComponent::refreshLiveMixerVisualsEverywhere()) or a sibling live view's own
// interactive change (onLiveMixerStateChanged, cross-wired in BottomDockComponent/
// MixerMirrorController -- see docs/mixer/panel.md#detach-mode-move-or-both-places).
// MixerColumnComponent::toggleMuted()/toggleSoloed()'s own refresh only runs on ITS OWN click, so
// nothing else re-syncs a column's or Master's visuals otherwise. Cheap enough to refresh every
// column unconditionally (a handful of strips, never per-frame) rather than resolving which one
// node id maps to.
void MixerPanelComponent::refreshLiveMixerVisuals() {
    for (auto& column : stripColumns_)
        if (column != nullptr)
            column->refreshMuteSoloVisual();
    if (masterColumn_ != nullptr)
        masterColumn_->refreshLiveVisuals();
}

namespace {
// A tick after a gap this large (the mixer tab was hidden, or this is the very first tick) is
// clamped to this instead -- otherwise the ballistics would see, say, a 30-second "elapsed time"
// and every bar/peak-hold would decay straight to silence in one jump the instant the tab is shown
// again, rather than resuming wherever they last stood.
constexpr double kMaxPlausibleMeterGapSeconds = 0.5;
} // namespace

void MixerPanelComponent::refreshMeters() {
    ++refreshMetersCallCount_;
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    double elapsedSeconds = lastMeterRefreshMs_ > 0.0 ? (nowMs - lastMeterRefreshMs_) / 1000.0 : 0.0;
    elapsedSeconds = juce::jlimit(0.0, kMaxPlausibleMeterGapSeconds, elapsedSeconds);
    lastMeterRefreshMs_ = nowMs;

    for (auto& column : stripColumns_)
        column->refreshMeter((float)elapsedSeconds);
    if (masterColumn_ != nullptr && masterColumn_->isVisible())
        masterColumn_->refreshMeter((float)elapsedSeconds);
}

void MixerPanelComponent::resetAllMeterReadouts() {
    for (auto& column : stripColumns_)
        column->resetMeterReadout();
    if (masterColumn_ != nullptr)
        masterColumn_->resetMeterReadout();
    resetWholeSongLoudness();
}

void MixerPanelComponent::resized() {
    // The column motion's picture is of the viewport as it was: a layout that leaves the viewport where it was (the
    // rebuild that follows an add, for one) lets it play on; one that moves or resizes it ends the motion.
    const auto motionArea =
        columnMotion_.isRunning() ? columnMotion_.overlayComponent()->getBounds() : juce::Rectangle<int>();
    // Same "muted" colour source as MixerInsertList::paint()'s empty-state text -- resolved
    // here (rather than once in the ctor) so a theme switch's re-skin pass is picked up the next
    // time this panel lays out, the same staleness window MixerColumnHeader accepts for its own
    // theme-derived text colours.
    const auto muted = synth::theme::themeOf(*this).colors.textMuted;
    emptyHint_.setColour(juce::Label::textColourId, muted);
    emptyHint_.setFont(juce::Font(juce::FontOptions(13.0f)));
    // The toolbar sits outside the scrolling viewport, so it stays put while columns scroll; the side pane
    // takes the left of the body, and the zones and the scrolling middle share what is left.
    auto area = getLocalBounds();
    toolbar_.setBounds(area.removeFromTop(MixerPanelToolbar::kHeight));
    sidePane_.setBounds(area.removeFromLeft(sidePane_.getOccupiedWidth()));
    emptyHint_.setBounds(area.reduced(24));

    // A host that cannot grow (a detached window) keeps every section at its full height and lets
    // the whole column scroll vertically instead of squeezing the sections.
    const int columnHeight = layoutZones(area, contentScrollsVertically());
    placeColumns(columnHeight, /*relayout=*/true);
    if (columnMotion_.isRunning() && viewport_.getBounds() != motionArea)
        columnMotion_.finishNow();
    // A panel that got too short for the loudness readouts takes the keys off them.
    if (rowFocus_.has_value() && rowFocus_->kind == MixerRowKind::Loudness)
        reconcileRowFocus();

    toolbar_.refresh();
}

} // namespace synth::ui
