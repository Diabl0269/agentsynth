// Concern: TimelineAutomationLanes' wiring, fold state and the doc-driven pools of lane headers and
// lane editors. Geometry, placement and the value readouts live in TimelineAutomationLanesLayout.cpp.
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"

#include "AppUndoManager.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchHeadingRow.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"

namespace synth::ui {

// Takes clicks only on its editors: a y between them (a section row, a gap) falls through to the
// clip lanes underneath, which decide for themselves whether that y is theirs.
TimelineAutomationLanes::Bodies::Bodies() {
    setComponentID("automationLaneBodies");
    setInterceptsMouseClicks(false, true);
}

void TimelineAutomationLanes::Bodies::setOpen(bool open) {
    open_ = open;
    childrenChanged();
}

void TimelineAutomationLanes::Bodies::childrenChanged() { setVisible(open_ && getNumChildComponents() > 0); }

TimelineAutomationLanes::TimelineAutomationLanes(TimelineViewState& viewState, juce::Component& headerParent)
    : viewState_(viewState)
    , headerParent_(headerParent)
    , bodies_(std::make_unique<Bodies>())
    , foldUpdater_(&headerParent)
    , laneDrag_(headerParent, [this] { onLaneDragFrame(); })
    , modDrag_(headerParent, [this] { onModulatorDragFrame(); }) {
    laneRange_.onChanged = [this] { laneRangeChanged(); };
    dropIndicator_ = std::make_unique<DropIndicator>();
    headerParent_.addChildComponent(*dropIndicator_);
    dropFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{dropIndicator_.get()});
}

// Pooled children are removed from their parents before they die, so neither parent ever holds a
// dangling child pointer during the owner's own teardown.
TimelineAutomationLanes::~TimelineAutomationLanes() {
    restoreHook_.reset();
    glideDriver_.stop(foldUpdater_);
    dropDriver_.stop(foldUpdater_);
    blockDriver_.stop(foldUpdater_);
    leavingLanes_.clear();
    leaving_.clear();
    dropFade_.reset();
    headerParent_.removeChildComponent(dropIndicator_.get());
    modulators_.clear();
    addRows_.clear();
    heightHandles_.clear();
    headers_.clear();
    editors_.clear();
    headingRows_.clear();
}

juce::Component& TimelineAutomationLanes::getBodies() noexcept { return *bodies_; }

void TimelineAutomationLanes::setBodiesOpen(bool open) { bodies_->setOpen(open); }

// A new doc invalidates every lane id and track id the pools and fold sets were keyed by.
void TimelineAutomationLanes::setTimelineDoc(synth::TimelineDoc* doc) {
    discardLaneDrag();
    discardModulatorDrag();
    rowOrigin_.clear();
    rowLeft_.clear();
    modulators_.clear();
    routings_.clear();
    amountLanes_.clear();
    addRows_.clear();
    heightHandles_.clear();
    headers_.clear();
    editors_.clear();
    expanded_.clear();
    collapsedUnassigned_.clear();
    openScales_.clear();
    glideTweens_.clear();
    glideDriver_.stop(foldUpdater_);
    blockDriver_.stop(foldUpdater_);
    blockDriverRunning_ = false;
    arriving_.clear();
    openTweens_.clear();
    heldLanes_.clear();
    leavingLanes_.clear();
    leaving_.clear();
    shownBlocks_.clear();
    placedBlockHeights_.clear();
    laneRange_.clear();
    headingRows_.clear();
    collapsedSections_.clear();
    forgetPlacedBlocks();
    patchSections_.reset();
    doc_ = doc;
    sync();
}

// The lane headers and modulator rows hold the host from construction, so a change rebuilds them.
void TimelineAutomationLanes::setHost(TrackHeaderHost* host) {
    host_ = host;
    modulators_.clear();
    heightHandles_.clear();
    headers_.clear();
    sync();
}

void TimelineAutomationLanes::setUndoManager(AppUndoManager* undo) {
    undo_ = undo;
    heightHandles_.clear();
    restoreHook_ = undo_ != nullptr ? undo_->addRestoreSettledHook([this] { settleRestore(); }) : nullptr;
    headers_.clear();
    for (auto& [id, editor] : editors_)
        editor->setUndoManager(undo);
    for (auto& [id, entry] : modulators_)
        for (size_t i = 0; i < entry.bands.size(); ++i) {
            entry.bands[i]->setUndoManager(undo);
            entry.rows[i]->colourGlide().setUndoManager(undo);
        }
    sync();
}

void TimelineAutomationLanes::setTransport(synth::TransportService* transport) {
    transport_ = transport;
    for (auto& [id, editor] : editors_)
        editor->setTransport(transport);
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            band->setTransport(transport);
}

void TimelineAutomationLanes::setEditTool(EditTool tool) {
    editTool_ = tool;
    for (auto& [id, editor] : editors_)
        editor->setEditTool(tool);
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            band->setEditTool(tool);
}

// An ordinary track starts folded; the Automation track (lanes no single track owns) starts open,
// because a lane that lands there has no other place on screen to be seen.
bool TimelineAutomationLanes::isExpanded(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    if (t == nullptr)
        return false;
    if (t->kind == synth::TrackKind::Automation)
        return collapsedUnassigned_.count(track) == 0;
    return expanded_.count(track) > 0;
}

namespace {
// Flips one track's fold state in the two sets; false when it is already as asked or does not exist.
bool applyExpanded(const synth::TimelineDoc* doc, bool alreadyExpanded, synth::TrackId track, bool expanded,
                   std::set<synth::TrackId>& expandedSet, std::set<synth::TrackId>& collapsedUnassigned) {
    const auto* t = doc != nullptr ? doc->getTrack(track) : nullptr;
    if (t == nullptr || alreadyExpanded == expanded)
        return false;
    if (t->kind == synth::TrackKind::Automation) {
        if (expanded)
            collapsedUnassigned.erase(track);
        else
            collapsedUnassigned.insert(track);
    } else if (expanded) {
        expandedSet.insert(track);
    } else {
        expandedSet.erase(track);
    }
    return true;
}
} // namespace

void TimelineAutomationLanes::setExpanded(synth::TrackId track, bool expanded) {
    setExpanded(std::vector<synth::TrackId>{track}, expanded);
}

void TimelineAutomationLanes::setExpanded(const std::vector<synth::TrackId>& tracks, bool expanded) {
    std::vector<synth::TrackId> changed;
    for (const auto track : tracks)
        if (applyExpanded(doc_, isExpanded(track), track, expanded, expanded_, collapsedUnassigned_))
            changed.push_back(track);
    if (changed.empty())
        return;
    animateFold(changed, expanded); // before sync: a folding track stays on screen while it closes
    sync();
    if (onLayoutChanged)
        onLayoutChanged();
}

// An open ordinary track shows its "+ Add automation..." row even with no lanes yet: that is how the
// timeline starts automation. The Unassigned section has no add-only state; it exists for its lanes.
bool TimelineAutomationLanes::isVisibleLane(const synth::Track& track) const {
    if ((track.lanes.empty() && track.kind == synth::TrackKind::Automation) || track.kind == synth::TrackKind::Folder)
        return false;
    if (isFoldedAway && isFoldedAway(track.id))
        return false; // a member inside a collapsed folder has no lanes on screen either
    return isExpanded(track.id) || isClosing(track.id);
}

// Drops fold state for tracks that are gone, then brings both pools in line with the lanes now
// on screen and re-reads everything they show.
void TimelineAutomationLanes::sync() {
    if (doc_ == nullptr) {
        modulators_.clear();
        routings_.clear();
        shownRoutings_.clear();
        rekeyed_.clear();
        amountLanes_.clear();
        arriving_.clear();
        openTweens_.clear();
        heldLanes_.clear();
        leavingLanes_.clear();
        shownBlocks_.clear();
        placedBlockHeights_.clear();
        addRows_.clear();
        heightHandles_.clear();
        headers_.clear();
        editors_.clear();
        headingRows_.clear();
        patchSections_.reset();
        forgetPlacedBlocks();
        return;
    }
    const auto prune = [this](std::set<synth::TrackId>& ids) {
        for (auto it = ids.begin(); it != ids.end();)
            it = doc_->getTrack(*it) == nullptr ? ids.erase(it) : std::next(it);
    };
    prune(expanded_);
    prune(collapsedUnassigned_);
    // Held (one edit or one undo step still on its way through several changes): the rows wait for the end of it.
    const bool held = modulatorsHeld();
    modulatorsPending_ = modulatorsPending_ || held;
    const bool restoring = undo_ != nullptr && undo_->isRestoring();
    restoredWhileHeld_ = restoredWhileHeld_ || (held && restoring);
    if (!held)
        deriveRoutings();
    const auto before = shownBlocks_;
    refreshPatchSections();
    const auto movers = prepareTravel();
    syncPools();
    startTravel(movers);
    if (restoring)
        glideLanesReorderedByRestore(before);
    if (!held)
        syncModulators();
    noteRowHeightChanges();
    refreshPooled();
    notePlacedColours();
}

// Keyed by LaneId so an edit that keeps a lane (a point drag, a record-mode change, a rename) keeps
// its editor and header: an in-flight gesture or keyboard focus survives the doc notification.
// Only a lane that leaves the screen (folded, moved under a folded track, deleted, or turned into a
// modulator's amount lane) loses them.
void TimelineAutomationLanes::syncPools() {
    std::set<synth::LaneId> wanted;
    std::map<synth::TrackId, std::vector<synth::LaneId>> shown;
    if (doc_->getReplaceCount() != replaceCountSeen_ && (undo_ == nullptr || !undo_->isRestoring())) {
        openTweens_.clear(); // a loaded project is shown as it is
        heldLanes_.clear();
    }
    for (const auto& track : doc_->getTracks())
        if (isVisibleLane(track)) {
            auto& blocks = shown[track.id];
            for (const auto* lane : displayLanes(track))
                if (!isAmountLane(lane->id)) {
                    wanted.insert(lane->id);
                    blocks.push_back(lane->id);
                }
        }
    noteLaneBlockChanges(shown); // before the headers of lanes that went are dropped: their pictures are taken here

    // A lane that leaves the screen mid-drag takes its header (and the gesture) with it.
    // An undo's glide lifts no lane, so a later sync leaves it running.
    if (laneDrag_.isReordering() && liftedLane_.isValid() && wanted.count(liftedLane_) == 0 &&
        doc_->getLane(liftedLane_) == nullptr)
        discardLaneDrag();
    for (auto it = editors_.begin(); it != editors_.end();)
        it = wanted.count(it->first) == 0 ? editors_.erase(it) : std::next(it);
    for (auto it = headers_.begin(); it != headers_.end();)
        it = wanted.count(it->first) == 0 ? headers_.erase(it) : std::next(it);

    for (auto it = heightHandles_.begin(); it != heightHandles_.end();)
        it = wanted.count(it->first.first) == 0 ? heightHandles_.erase(it) : std::next(it);
    for (auto it = placedBlockHeights_.begin(); it != placedBlockHeights_.end();)
        it = wanted.count(it->first) == 0 ? placedBlockHeights_.erase(it) : std::next(it);
    syncAddRows();
    syncHeadingRows();
    for (const auto id : wanted) {
        if (editors_.count(id) == 0) {
            auto editor = std::make_unique<AutomationLaneEditor>(viewState_);
            editor->setTimelineDoc(doc_);
            editor->setUndoManager(undo_);
            editor->setTransport(transport_);
            editor->setEditTool(editTool_);
            editor->setDrawShape(drawShape_);
            editor->setNoiseSmooth(noiseSmooth_);
            editor->setFormulaWave(formulaWave_);
            editor->setLaneRange(&laneRange_);
            editor->setClipboard(&pointClipboard_);
            editor->setActiveLane(id);
            // host_ is read at call time: the host can be set after the editor exists.
            editor->valueToText = [this, id](double value) {
                const auto* lane = doc_ != nullptr ? doc_->getLane(id) : nullptr;
                return lane != nullptr ? laneValueText(*lane, value, host_) : juce::String();
            };
            editor->textToValue = [this, id](const juce::String& text) -> std::optional<double> {
                const auto* lane = doc_ != nullptr ? doc_->getLane(id) : nullptr;
                return lane != nullptr ? laneTextToValue(*lane, text, host_) : std::nullopt;
            };
            editor->laneLabel = [this, id] {
                const auto* lane = doc_ != nullptr ? doc_->getLane(id) : nullptr;
                return lane != nullptr ? laneParameterName(*lane, host_) : juce::String();
            };
            editor->onLaneMenuRequested = [this, id](const juce::PopupMenu::Options& options) {
                if (auto* header = headerFor(id))
                    header->showMenuAt(options);
            };
            editor->addRangeMenuItems = [this, id](juce::PopupMenu& menu) {
                if (auto* header = headerFor(id))
                    header->addCreateCustomLfoItem(menu, /*direct=*/true);
            };
            editor->onLaneKey = [this, id](const juce::KeyPress& key) { return handleLaneKey(id, key); };
            editor->onViewScrolledByDrag = [this] {
                if (onViewScrolledByDrag)
                    onViewScrolledByDrag();
            };
            editor->onSelectionChanged = [this, id] { updateSelectedReadout(id); };
            editor->onFocused = [this, id] {
                if (onLaneFocused)
                    onLaneFocused(id);
            };
            bodies_->addAndMakeVisible(*editor);
            editors_[id] = std::move(editor);
        }
        if (headers_.count(id) == 0) {
            auto header = std::make_unique<AutomationLaneHeaderComponent>(*doc_, id, host_, undo_, &laneControls_);
            wireHeader(*header, id);
            headerParent_.addAndMakeVisible(*header);
            headers_[id] = std::move(header);
        }
    }
}

// One "+ Add automation..." row per open track, closing its lane rows (the only row of a track with no lanes).
void TimelineAutomationLanes::syncAddRows() {
    for (auto it = addRows_.begin(); it != addRows_.end();) {
        const auto* track = doc_->getTrack(it->first);
        it = (track == nullptr || !isVisibleLane(*track)) ? addRows_.erase(it) : std::next(it);
    }
    for (const auto& track : doc_->getTracks()) {
        if (!isVisibleLane(track) || addRows_.count(track.id) > 0)
            continue;
        auto row = std::make_unique<AddAutomationRow>(track.id);
        AddAutomationRow* raw = row.get();
        row->onAddRequested = [this, raw](synth::TrackId id) {
            if (onAddAutomationRequested)
                onAddAutomationRequested(id, *raw);
        };
        headerParent_.addAndMakeVisible(*row);
        addRows_[track.id] = std::move(row);
    }
}

void TimelineAutomationLanes::refreshPooled() {
    for (auto& [id, row] : addRows_)
        if (const auto* track = doc_->getTrack(id))
            row->setTrackName(track->name);
    const auto unassigned = unassignedColour();
    syncHeadingRows(); // the lane counts follow amount lanes, which the routings decide
    for (auto& [id, header] : headers_) {
        header->refreshFromDoc();
        header->setReadoutBeat(std::max(0.0, lastReadoutBeat_));
    }
    refreshSharedMarks(); // after refreshFromDoc, which rewrites the description
    for (auto& [id, editor] : editors_) {
        editor->setCurveColour(laneColourFor(*doc_, id, unassigned, host_));
        editor->laneDocChanged();
    }
    for (const auto& [id, header] : headers_)
        updateSelectedReadout(id);
}

// Who else uses a lane's module can change with no lane or heading moving (a cable, or its undo).
void TimelineAutomationLanes::refreshSharedMarks() {
    if (!sharedUsersSource || headers_.empty())
        return;
    auto users = sharedUsersSource();
    for (auto& [id, header] : headers_)
        header->setSharedWith(users[id]);
}

juce::Colour TimelineAutomationLanes::unassignedColour() const {
    return synth::theme::themeOf(headerParent_).colors.textMuted;
}

AutomationLaneEditor* TimelineAutomationLanes::editorFor(synth::LaneId lane) const {
    const auto it = editors_.find(lane);
    return it != editors_.end() ? it->second.get() : nullptr;
}

juce::String TimelineAutomationLanes::laneName(synth::LaneId id) const {
    const auto* lane = doc_ != nullptr ? doc_->getLane(id) : nullptr;
    if (lane == nullptr)
        return {};
    const auto labels = laneLabelsFor(*lane, host_);
    return labels.module.isEmpty() ? labels.parameter : labels.parameter + " on " + labels.module;
}

AutomationLaneEditor* TimelineAutomationLanes::focusedEditor() const {
    for (const auto& [id, editor] : editors_)
        if (editor->hasKeyboardFocus(true))
            return editor.get();
    return nullptr;
}

synth::LaneId TimelineAutomationLanes::focusedLane() const {
    return laneOwning(juce::Component::getCurrentlyFocusedComponent());
}

static bool isOrContains(const juce::Component& owner, const juce::Component* c) {
    return c != nullptr && (&owner == c || owner.isParentOf(c));
}

synth::LaneId TimelineAutomationLanes::laneOwning(const juce::Component* focused) const {
    for (const auto& [id, editor] : editors_)
        if (isOrContains(*editor, focused))
            return editor->getActiveLane();
    for (const auto& [id, header] : headers_)
        if (isOrContains(*header, focused))
            return id;
    return {};
}

juce::String TimelineAutomationLanes::modulatorSourceOwning(const juce::Component* focused) const {
    for (const auto& [id, entry] : modulators_)
        for (const auto& row : entry.rows)
            if (row != nullptr && isOrContains(*row, focused))
                return row->getInfo().sourceUuid;
    return {};
}

ModulatorRow* TimelineAutomationLanes::modulatorRowOwning(const juce::Component* focused) const {
    for (const auto& [id, entry] : modulators_)
        for (const auto& row : entry.rows)
            if (row != nullptr && isOrContains(*row, focused))
                return row.get();
    return nullptr;
}

bool TimelineAutomationLanes::canOpenReplacePicker(const juce::Component* focused) const {
    if (const auto* row = modulatorRowOwning(focused))
        return row->canOpenChangeSourcePicker();
    const auto* header = headerFor(laneOwning(focused));
    return header != nullptr && header->canPickParameter();
}

bool TimelineAutomationLanes::openReplacePicker(const juce::Component* focused) {
    if (!canOpenReplacePicker(focused))
        return false;
    if (auto* row = modulatorRowOwning(focused))
        row->openChangeSourcePicker();
    else
        headerFor(laneOwning(focused))->openChangeParameterPicker();
    return true;
}

bool TimelineAutomationLanes::requestDuplicateLane(synth::LaneId lane) {
    auto* header = headerFor(lane);
    if (header == nullptr)
        return false;
    header->openDuplicatePicker();
    return true;
}

AutomationLaneHeaderComponent* TimelineAutomationLanes::headerFor(synth::LaneId lane) const {
    const auto it = headers_.find(lane);
    return it != headers_.end() ? it->second.get() : nullptr;
}

AddAutomationRow* TimelineAutomationLanes::addRowFor(synth::TrackId track) const {
    const auto it = addRows_.find(track);
    return it != addRows_.end() ? it->second.get() : nullptr;
}

void TimelineAutomationLanes::repaintEditors() {
    for (auto& [id, editor] : editors_)
        editor->repaint();
    for (auto& [id, entry] : modulators_)
        for (auto& band : entry.bands)
            if (auto* editor = band->getEditor())
                editor->repaint();
}

void TimelineAutomationLanes::followLaneColour(synth::LaneId lane, std::optional<juce::Colour> from, float progress) {
    const auto apply = [&](RestoredColourGlide& glide) {
        if (from.has_value())
            glide.follow(0, *from, progress);
        else
            glide.endFollow(0);
    };
    if (const auto header = headers_.find(lane); header != headers_.end())
        apply(header->second->colourGlide());
    if (auto* curve = editorFor(lane))
        apply(curve->curveColourGlide());
    if (const auto entry = modulators_.find(lane); entry != modulators_.end()) {
        for (auto& row : entry->second.rows)
            apply(row->colourGlide());
        for (auto& band : entry->second.bands)
            if (auto* curve = band->getEditor())
                apply(curve->curveColourGlide());
    }
}

void TimelineAutomationLanes::tintTravellingLanes() {
    for (const auto& [id, header] : headers_)
        if (const auto found = travel_.find(laneMotionKey(id)); found != travel_.end())
            followLaneColour(id, found->second.fromColour, found->second.tween.now);
}

} // namespace synth::ui
