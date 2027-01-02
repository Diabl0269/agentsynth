// Concern: MixerPanelComponent's incremental column rebuild -- which strip columns a rebuild keeps, building the
// ones it cannot keep, and unbinding only the columns a restore's freed nodes are bound to.
#include "MixerPanelComponent.h"

#include "Mixer/MixerModel/MixerModel.h"
#include "Timeline/TrackFolders.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include <set>

namespace synth::ui {

MixerPanelComponent::StripColumnsByUuid MixerPanelComponent::releaseStripColumns() {
    StripColumnsByUuid previous;
    for (auto& widget : stripColumns_) {
        if (widget == nullptr)
            continue;
        const auto uuid = widget->getUuid();
        if (previous.count(uuid) == 0) {
            previous.emplace(uuid, std::move(widget));
            continue;
        }
        stripColumnState_.erase(widget.get()); // a second column with the same uuid is never kept
        widget.reset();
    }
    stripColumns_.clear();
    return previous;
}

// The sources line: a bus lists the strips feeding it, a track channel the tracks that play into it.
juce::String MixerPanelComponent::sourcesTextFor(const synth::MixerColumn& column) const {
    juce::StringArray sourceNames;
    if (column.kind == synth::MixerColumn::Kind::Bus) {
        for (const auto& name : column.busSources)
            sourceNames.add(name);
    } else {
        for (auto trackId : column.feedingTracks)
            if (const auto* track = doc_->getTrack(trackId))
                sourceNames.add(track->name);
    }
    return sourceNames.joinIntoString(", ");
}

// The folder that mutes this channel, or empty: every track feeding it is silenced only by its folder, so the strip
// shows its M the way the track rows do (FolderMuteLook.h).
juce::String MixerPanelComponent::mutedByFolderFor(const synth::MixerColumn& column) const {
    if (doc_ == nullptr || column.kind == synth::MixerColumn::Kind::Bus || column.feedingTracks.empty())
        return {};
    juce::String folderName;
    for (auto trackId : column.feedingTracks) {
        const auto* track = doc_->getTrack(trackId);
        if (track == nullptr || !synth::isMutedByFolderOnly(*doc_, *track))
            return {};
        folderName = synth::mutingFolderOf(*doc_, *track)->name;
    }
    return folderName;
}

// A column is kept when everything it was built from is equal: its MixerColumn and sources line (setColumn's whole
// input), and what the panel itself decided for it (colour dot editable, zone). Its controls are bound to the same
// processors, which unbindColumnsFor() would have released had the restore freed one, and they follow parameter
// changes through their own listeners. Mute and solo are module state with no listener, so a kept column re-reads
// them; its reveal highlight is cleared as a new column's would be. Meter ballistics and the clip readout carry on.
std::unique_ptr<MixerColumnComponent> MixerPanelComponent::takeOrBuildStripColumn(StripColumnsByUuid& previous,
                                                                                  const synth::MixerColumn& column,
                                                                                  const juce::String& channelId) {
    StripColumnState state;
    state.colourEditable = colourRouteFor(column.feedingTracks, column.uuid) != ColourRoute::None;
    state.zone = viewDoc_->getZone(channelId);
    state.linkedWith = linkedNamesFor(channelId);
    const auto sources = sourcesTextFor(column);
    std::optional<juce::Colour> previousColour;

    if (const auto found = previous.find(column.uuid); found != previous.end()) {
        auto widget = std::move(found->second);
        previous.erase(found);
        const auto known = stripColumnState_.find(widget.get());
        const bool keep = known != stripColumnState_.end() && !known->second.unbound &&
                          known->second.colourEditable == state.colourEditable && known->second.zone == state.zone &&
                          widget->showsColumn(column, sources);
        if (keep) {
            widget->setMutedByFolder(mutedByFolderFor(column));
            widget->refreshMuteSoloVisual();
            // The link chip changes in place (it fades), so linking never rebuilds a strip or its selection wash.
            known->second.linkedWith = state.linkedWith;
            widget->setLinkedWith(state.linkedWith);
            return widget;
        }
        stripColumnState_.erase(widget.get());
        previousColour = widget->getDrawnHeaderColour();
        // The replacement's lists start at the top; they go back to where these were scrolled (rebuildFrom()).
        pendingScrollCarries_.emplace_back(column.uuid, widget->captureScroll());
        // The replacement's rows move from where this column's were (played at the end of rebuildFrom()).
        if (canAnimateColumnMotion())
            pendingRowMotions_.emplace_back(column.uuid, widget->captureRowSnapshot(column));
    }
    auto built = buildStripColumn(column, channelId, sources, state);
    // A track colour undone, redone or picked through a rebuild eases from the colour its predecessor was drawn in.
    if (previousColour && (restoredRebuild_ || pickedRebuild_))
        built->glideHeaderColourFrom(*previousColour);
    return built;
}

std::unique_ptr<MixerColumnComponent> MixerPanelComponent::buildStripColumn(const synth::MixerColumn& column,
                                                                            const juce::String& channelId,
                                                                            const juce::String& sources,
                                                                            const StripColumnState& state) {
    ++stripColumnsBuilt_;
    auto widget = std::make_unique<MixerColumnComponent>();
    widget->setSectionLayout(sectionLayout_);
    widget->configure(*graph_, *undoManager_, *macros_, *graphEditor_, *audioEngine_, meterReader_);
    widget->setColumn(column, sources);
    widget->setMutedByFolder(mutedByFolderFor(column));
    widget->setCreateBusProvider([this] { return createBus(); });
    widget->aroundSwitch = [this, column = widget.get()](TrackSwitch which, const std::function<void()>& actHere) {
        switchOnSelection(column, which, actHere);
    };
    widget->setMoveSendRowProvider([this](juce::AudioProcessorGraph::NodeID stripNodeId, int fromRow, int toRow) {
        // The move's undo step wakes the structure-changed catch-up, which would rebuild the mixer and free the
        // send list that is still committing this drag; the list's onMutated() does the one rebuild afterwards.
        ++rebuildHoldDepth_;
        const bool moved = moveSendRow(stripNodeId, fromRow, toRow);
        --rebuildHoldDepth_;
        return moved;
    });

    widget->setSendSettlePendingHandler([this, stripId = column.nodeId](int finalRow, float fromY) {
        pendingSendSettle_ = {stripId, finalRow, fromY};
    });

    widget->onColumnClicked = [this, uuid = column.uuid] { selectOnCanvas(uuid); };
    widget->onEditOnCanvas = [this](const juce::String& target) { revealOnCanvas(target); };
    widget->onFocusModule = [this](const juce::String& uuid) { revealModuleOnCanvas(uuid); };
    widget->onRowAdded = [this, uuid = column.uuid](MixerRowKind kind, int key) {
        noteRowAdded(ColumnEntry::Kind::Strip, uuid, kind, key);
    };
    widget->onMutated = [this] {
        if (onGraphMutated)
            onGraphMutated();
    };
    widget->onLiveStateChanged = [this] {
        refreshLiveMixerVisuals(); // a linked strip's M and S follow this one's press
        if (onLiveMixerStateChanged)
            onLiveMixerStateChanged();
    };
    widget->onResetAllMetersRequested = [this] { resetAllMeterReadouts(); };
    // Forwards this panel's single set of Solo-learn callbacks down to the column,
    // filling in the nodeId each column already knows about itself -- see this class's own
    // onSoloMidiLearnRequested/onSoloMidiForgetRequested/onQuerySoloMidiMapping doc comments.
    widget->onSoloMidiLearnRequested = [this, nodeId = column.nodeId] {
        if (onSoloMidiLearnRequested)
            onSoloMidiLearnRequested(nodeId);
    };
    widget->onSoloMidiForgetRequested = [this, nodeId = column.nodeId] {
        if (onSoloMidiForgetRequested)
            onSoloMidiForgetRequested(nodeId);
    };
    widget->onQuerySoloMidiMapping = [this, nodeId = column.nodeId]() -> juce::String {
        return onQuerySoloMidiMapping ? onQuerySoloMidiMapping(nodeId) : juce::String();
    };
    widget->linkGroupProvider = [this, channelId] { return viewDoc_->getLinkGroup(channelId); };
    widget->setLinkedWith(state.linkedWith);
    widget->setLinkShortcutText(linkShortcutText());
    widget->onLinkChipClicked = [this, channelId] { unlinkChannel(channelId); };
    widget->setHeaderContextMenu([this, channelId](const juce::MouseEvent&) { showChannelMenu(channelId); });
    widget->setColourEditable(state.colourEditable, colourShortcutText());
    widget->setPanShortcutText(panShortcutText());
    widget->setFaderShortcutText(faderShortcutText());
    widget->onColourPickRequested = [this, uuid = column.uuid](juce::Rectangle<int> dotScreenBounds) {
        openColourPicker(uuid, dotScreenBounds);
    };
    widget->getInsertList().bypassShortcutText = [this] { return bypassShortcutText(); };
    widget->eqBypassShortcutText = [this] { return eqBypassShortcutText(); };
    widget->getInsertList().rowKeysText = [this] { return rowKeysText(); };
    wireInsertReorder(widget->getInsertList(), column.nodeId);
    widget->getSendList().bypassShortcutText = [this] { return bypassShortcutText(); };
    widget->getSendList().rowKeysText = [this] { return rowKeysText(); };
    widget->getSendList().onStepMove = [this](bool moving) { rowsMoved_ = moving; };
    widget->getSendList().onRowPressed = [this, list = &widget->getSendList()](int row, bool keepSelection) {
        pressRow(*list, MixerRowKind::Send, row, keepSelection);
    };
    content_.addAndMakeVisible(*widget);
    // Only the scrolling group reorders: a pinned column stays where the zone puts it.
    if (state.zone == synth::MixerZone::Scrolling)
        wireColumnReorder(*widget, column.uuid);
    stripColumnState_[widget.get()] = state;
    return widget;
}

// A move's undo step would wake the structure-changed catch-up, which would rebuild the mixer and free the insert
// list that is still committing it; the list's onMutated() does the one rebuild afterwards. A refused move names
// row -1, which clears a settle that nothing will play. A null `columnNode` is Master's list, whose node is read when
// the settle is queued.
void MixerPanelComponent::wireInsertReorder(MixerInsertList& list, juce::AudioProcessorGraph::NodeID columnNode) {
    list.onRowPressed = [this, &list](int row, bool keepSelection) {
        pressRow(list, MixerRowKind::Insert, row, keepSelection);
    };
    list.onStepMove = [this](bool moving) { rowsMoved_ = moving; };
    list.holdRebuild = [this](int delta) { rebuildHoldDepth_ += delta; };
    list.onSettlePending = [this, columnNode](int finalRow, float fromY) {
        const auto node = columnNode != juce::AudioProcessorGraph::NodeID{} || masterColumn_ == nullptr
                              ? columnNode
                              : masterColumn_->getNodeId();
        pendingInsertSettle_ = finalRow < 0 ? PendingSendSettle{} : PendingSendSettle{node, finalRow, fromY};
    };
}

// A moved insert row glides into its slot on the rebuilt column (or Master) it belongs to.
void MixerPanelComponent::playInsertSettle() {
    const auto settle = std::exchange(pendingInsertSettle_, PendingSendSettle{});
    if (settle.row < 0)
        return;
    for (auto& column : stripColumns_)
        if (column != nullptr && column->getNodeId() == settle.strip)
            column->getInsertList().startSettleFrom(settle.row, settle.fromY);
    if (masterColumn_ != nullptr && masterColumn_->getNodeId() == settle.strip)
        masterColumn_->getInsertList().startSettleFrom(settle.row, settle.fromY);
}

bool MixerPanelComponent::anyStripColumnUnbound() const {
    if (masterColumnUnbound_)
        return true;
    for (const auto& [column, state] : stripColumnState_)
        if (state.unbound)
            return true;
    return false;
}

// Called before a restore frees `doomed` (GraphEditor::onBeforeDetachModuleComponentsFor). Only a column bound to one
// of those nodes holds a pointer the restore invalidates; every other column stays bound and the rebuild after the
// restore keeps it. Master is unbound whenever anything goes (one column; every rebuild() re-binds it anyway).
void MixerPanelComponent::unbindColumnsFor(const std::vector<juce::AudioProcessorGraph::NodeID>& doomed) {
    if (doomed.empty())
        return;
    std::set<juce::uint32> gone;
    for (auto id : doomed)
        gone.insert(id.uid);
    for (auto& column : stripColumns_) {
        if (column == nullptr)
            continue;
        auto& state = stripColumnState_[column.get()];
        if (state.unbound)
            continue;
        if (column->bindsAnyOf(gone)) {
            column->unbindFromGraph();
            state.unbound = true;
        }
    }
    if (masterColumn_ != nullptr) {
        masterColumn_->unbindFromGraph();
        masterColumnUnbound_ = true;
    }
}

} // namespace synth::ui
