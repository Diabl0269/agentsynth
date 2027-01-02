// DrumMachineComponent: construction, opening and closing a clip, and the rows (lanes) it shows. Geometry, editing,
// motion, painting, mouse, keys and accessibility each live in a sibling DrumMachine<Concern>.cpp unit.
//
// Coordinates. The component's x origin is the clip-lane rect's left edge, so the panel's ruler can label the grid's
// beats through setMappingOverride(&getViewState(), leftGutterWidth()). Horizontally a beat maps to
// kLabelColumnWidth + view_.beatToX(beat); vertically rows stack from canvasTop() minus the scroll. Notes are
// clip-relative in the document, so every cell maps through clip->startBeat.

#include "DrumMachineComponent.h"
#include "DrumClipExtras.h"
#include "DrumMachineDraft.h"
#include "DrumPatternHost.h"
#include "DrumSelectionState.h"
#include "UI/Layout/HeaderMoreButton.h"

#include "AppUndoManager.h"
#include "DrumIdeasPanel.h"
#include "DrumLaneScroller.h"
#include "Modules/Envelope/NoteLength.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/HearNotes.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/EdgeScrollTimer.h"

#include "Transport/TransportService.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace synth::ui {

namespace {
synth::TempoMapData meterOf(const synth::TransportService* transport) {
    return transport != nullptr ? transport->getTempoMap() : synth::TempoMapData();
}
} // namespace

namespace {

// The drum grid's cells, longest note first in each kind.
juce::StringArray drumStepNames() {
    juce::StringArray names;
    for (const auto kind : {synth::NoteKind::straight, synth::NoteKind::triplet, synth::NoteKind::dotted})
        for (const int denominator : {8, 16, 32, 64})
            names.add(synth::DrumStep{kind, denominator}.name());
    return names;
}

// The row order: the default table, then the extras, then any other pitch by number.
int rankOfPitch(int pitch) {
    int rank = 0;
    for (const auto* table : {&defaultDrumLanes(), &extraDrumLanes()})
        for (const auto& lane : *table) {
            if (lane.pitch == pitch)
                return rank;
            ++rank;
        }
    return 1000 + pitch;
}

} // namespace

DrumMachineComponent::DrumMachineComponent()
    : viewSwitch_("View", juce::StringArray{"Drum machine", "Piano roll"})
    , swingOwner_(std::make_unique<CardStepper>("Swing"))
    , humaniseOwner_(std::make_unique<CardStepper>("Humanise"))
    , swingField_(*swingOwner_)
    , humaniseField_(*humaniseOwner_) {
    tabWalk_ = std::make_unique<EditorTabWalk>(*this); // first: setupTabWalk and focusLost use it
    setComponentID("drumMachineComponent");
    setTitle("Drum machine grid");
    attachStateProbe();
    edgeScroll_ = std::make_unique<EdgeScrollTimer>(*this);
    selection_ = std::make_unique<DrumSelection>();
    look_ = std::make_unique<DrumDraftLook>(*this);
    edgeScroll_->onTick = [this] { edgeScrollTick(); };
    setTooltip("Click a step to add or remove a hit, drag to draw. Shift-click: accent. Cmd-drag: select");
    setDescription("Press and drag across steps to add several hits, or from a hit sideways to remove several. Drag a "
                   "hit up or down to change how loud it is. Cmd-click hits to select them; Option-drag copies them");
    setWantsKeyboardFocus(true);
    colourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    colourGlide_->setOnDirty([this](juce::Rectangle<int>) { recolourRows(); });
    setOpaque(true);

    addAndMakeVisible(labels_);
    labels_.setComponentID("drumRowLabels");
    labels_.onMuteToggled = [this](int pitch, bool on) { setMuted(pitch, on); };
    labels_.onSoloToggled = [this](int pitch, bool on) { setSoloed(pitch, on); };
    labels_.onRowContextMenu = [this](int pitch, juce::Point<int> p) {
        showRowMenu(pitch, juce::Rectangle<int>(p.x, p.y, 1, 1));
    };

    addAndMakeVisible(backButton_);
    backButton_.setComponentID("drumBackChip");
    backButton_.setExplicitFocusOrder(1); // it starts a pixel lower than its neighbours, yet reads first
    backButton_.onClick = [this] { requestClose(); };

    addAndMakeVisible(viewSwitch_);
    viewSwitch_.setComponentID("drumViewSwitch");
    viewSwitch_.setTooltip("Show this clip as a drum grid or as a piano roll (Return switches)");
    viewSwitch_.setArrowsSelect(false); // Left/Right walk the header; the arrows must not open the piano roll
    viewSwitch_.setGlidesSelection(true);
    viewSwitch_.setSegmentGlyph(0, synth::theme::Glyph::ViewDrumGrid);
    viewSwitch_.setSegmentGlyph(1, synth::theme::Glyph::ViewNotes);
    moreButton_ = std::make_unique<HeaderMoreButton>();
    addChildComponent(*moreButton_);
    moreButton_->setComponentID("drumHeaderMore");
    moreButton_->fill = [this](juce::PopupMenu& menu) { fillMoreMenu(menu); };
    viewSwitch_.setSelectedIndex(0, juce::dontSendNotification);
    viewSwitch_.onChange = [this](int index) {
        if (index == 1 && clipId_.isValid() && onPianoRollRequested)
            onPianoRollRequested(clipId_);
    };

    addAndMakeVisible(stepsCombo_);
    stepsCombo_.setComponentID("drumGridStep");
    stepsCombo_.setTitle("Grid");
    stepsCombo_.setTooltip("Grid: the length of one cell, straight, triplet or dotted. Existing hits keep their place "
                           "in time.");
    stepsCombo_.setChoices(drumStepNames());
    showGridChoice();
    stepsCombo_.onChange = [this] { setDrumStep(stepsCombo_.getCurrentName()); };

    clipLoop_ = std::make_unique<ClipLoopPreview>(*this, *this, "drumPlayClip");
    hearNotes_ = std::make_unique<HearNotes>("drumHearNotes");
    addAndMakeVisible(hearNotes_->button());
    clipLoop_->lineStrip = [this](double beat) {
        return juce::Rectangle<int>(juce::roundToInt(beatToX(beat)) - TimelinePlayheadOverlay::kStripHalfWidth,
                                    canvasTop(), 2 * TimelinePlayheadOverlay::kStripHalfWidth + 1,
                                    gridRegion().getHeight());
    };
    clipLoop_->clipRange = [this](double& start, double& end) {
        const auto* c = clip();
        if (c == nullptr || isDraft())
            return false;
        start = c->startBeat;
        end = c->startBeat + c->lengthBeats;
        return true;
    };

    addAndMakeVisible(showAllButton_);
    showAllButton_.setComponentID("drumShowAll");
    showAllButton_.setClickingTogglesState(false); // lit follows the rows (or the kit), so an undo relights it
    setTogglePillStyle(showAllButton_, true);
    showAllButton_.setTitle("Show all drums");
    showAllButton_.setTooltip("Show every General MIDI drum as a row, not only the common ones");
    showAllButton_.onClick = [this] {
        if (hasKit_) { // the kit's Show all toggle: every pad on, or the ones it brought back hidden again
            if (onToggleShowAllKitPads)
                onToggleShowAllKitPads();
            refreshKitRows(); // the rows change now, not at the next timer tick
            return;
        }
        setShowAllDrums(!showAll_);
    };
    setupClipExtras();
    setupGroove();
    setupIdeas();
    setupTabWalk();
    setupDraftLook();
    syncClipExtras();
}

void DrumMachineComponent::setUndoManager(AppUndoManager* undoManager) {
    undoManager_ = undoManager;
    colourGlide_->setUndoManager(undoManager);
}

void DrumMachineComponent::noteRowColours(const KitRows& fresh) {
    const bool restored = colourGlide_->takeRestore();
    for (const auto& lane : fresh.lanes)
        for (const auto& old : kitRows_.lanes)
            if (old.pitch == lane.pitch)
                colourGlide_->note(lane.pitch, old.colour, lane.colour, restored);
}

juce::Colour DrumMachineComponent::drawnRowColour(int pitch) const {
    return colourGlide_->drawn(pitch, drumLaneFor(kitRows(), pitch).colour);
}

DrumMachineComponent::~DrumMachineComponent() {
    wheel_.stop();
    motionAnim_.stop(vblank_);
    rowAnim_.stop(vblank_);
    laneAnim_.stop(vblank_);
    edgeAnim_.stop(vblank_);
    changeAnim_.stop(vblank_);
}

//==============================================================================
const synth::Clip* DrumMachineComponent::clip() const {
    if (isDraft())
        return &draft_->clip();
    return doc_ != nullptr && clipId_.isValid() ? doc_->getClip(clipId_) : nullptr;
}

double DrumMachineComponent::beatsPerBar() const { return beatsPerBarFor(transport_); }

double DrumMachineComponent::getStepBeats() const {
    const auto* c = clip();
    return c != nullptr ? c->stepBeats(beatsPerBar()) : synth::Clip{}.stepBeats(beatsPerBar());
}

const synth::DrumCellGrid& DrumMachineComponent::cellGrid() const { return cellsOf(getStepBeats()); }

// Asked for every cell of a paint, so each grid is built once for as long as what it is made of stays the same.
const synth::DrumCellGrid& DrumMachineComponent::cellsOf(double stepBeats) const {
    const auto* c = clip();
    const double start = c != nullptr ? c->startBeat : 0.0;
    const double length = c != nullptr ? c->lengthBeats : 0.0;
    const auto revision = transport_ != nullptr ? transport_->getTempoMapRevision() : 0;
    auto& cache = gridCache_;
    if (cache.clipStart != start || cache.clipLength != length || cache.transport != transport_ ||
        cache.tempoMapRevision != revision)
        cache = {start, length, transport_, revision, {}, {}, 0.0};
    const auto found = cache.byStep.find(stepBeats);
    if (found != cache.byStep.end())
        return found->second;
    const auto* meter = transport_ != nullptr ? &transport_->getTempoMap() : nullptr;
    return cache.byStep.emplace(stepBeats, synth::DrumCellGrid(start, length, stepBeats, meter)).first->second;
}

// One step of the grid a setting was written on (Clip::swingStep and the like), else of the grid on screen.
double DrumMachineComponent::ownStepBeats(const synth::OwnStep& own) const {
    return own.isSet() ? own.beats(beatsPerBar()) : getStepBeats();
}

int DrumMachineComponent::wholeStepsPerBar() const {
    return std::max(1, static_cast<int>(std::lround(beatsPerBar() / getStepBeats())));
}

// The box shows the note that lasts one cell, whichever way the clip stores its grid. A bar-divided grid that is no
// note length (16 cells in a 7/8 bar) selects nothing and says how it divides the bar instead.
void DrumMachineComponent::showGridChoice() {
    const double stepLen = getStepBeats();
    for (const auto& name : stepsCombo_.getChoices()) {
        synth::DrumStep step;
        if (synth::DrumStep::fromName(name, step) && std::abs(step.beats() - stepLen) < drumgrid::kBeatEpsilon) {
            stepsCombo_.setCurrentName(name, juce::dontSendNotification);
            return;
        }
    }
    const auto* c = clip();
    stepsCombo_.setTextWhenNothingSelected(
        juce::String(c != nullptr ? c->stepsPerBar : synth::Clip::kDefaultStepsPerBar) + "/bar");
    stepsCombo_.setSelectedId(0, juce::dontSendNotification);
}

int DrumMachineComponent::getStepCount() const { return clip() != nullptr ? cellGrid().count() : 0; }

//==============================================================================
void DrumMachineComponent::openClip(synth::ClipId id) {
    if (draft_ != nullptr && !(draft_->born() == id))
        draft_.reset(); // reopening the clip it made keeps the way back to the empty grid
    resetForOpen();

    if (doc_ == nullptr || doc_->getClip(id) == nullptr) {
        draft_.reset();
        slots_.clear();
        rowTops_.clear();
        cells_.clear();
        pushRowsToLabels();
        repaint();
        return;
    }
    clipId_ = id;
    showOpened();
}

void DrumMachineComponent::resetForOpen() {
    stopClipPreview();
    wheel_.stop();
    gesture_ = {};
    resetSelection();
    hitMotions_.clear();
    leavingHits_.clear();
    flashes_.clear();
    changed_.clear();
    motionAnim_.stop(vblank_);
    rowAnim_.stop(vblank_);
    changeAnim_.stop(vblank_);
    clearRowLengthState();
    hasPlayheadX_ = false;
    playStep_ = -1;
    pendingSwung_.clear();
    clipId_ = {};
}

// The grid comes up on the clip (or the empty grid) just chosen.
void DrumMachineComponent::showOpened() {
    const auto* c = clip();
    scrollY_ = 0.0;
    slots_.clear();
    syncLanes(false);
    rebuildCells(false); // the first build is the baseline: nothing grows in on open
    seenNotes_ = c->notes;
    restoreWatch_ = RestoreWatch(undoManager_ != nullptr ? undoManager_->getRestoreSerial() : 0);
    ownEditPending_ = false;
    syncRowLengths(false);
    focus_ = {0, 0};
    tabWalk_->reset();
    viewSwitch_.setSelectedIndex(0, juce::dontSendNotification);
    showGridChoice();
    fitViewToClip();
    layoutRows();
    focusCopiedDrum();
    refreshGroove();
    presentDraft(false);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void DrumMachineComponent::closeGrid() {
    stopClipPreview();
    wheel_.stop();
    endGesture(false);
    resetSelection();
    velocityTween_.clear();
    blockTween_.clear();
    focusStepIn_.reset();
    motionAnim_.stop(vblank_);
    rowAnim_.stop(vblank_);
    hitMotions_.clear();
    leavingHits_.clear();
    flashes_.clear();
    changed_.clear();
    changeAnim_.stop(vblank_);
    clearRowLengthState();
    draft_.reset();
    clipId_ = {};
    hasPlayheadX_ = false;
    playStep_ = -1;
    pendingSwung_.clear();
    repaint();
}

void DrumMachineComponent::requestClose() {
    if (onAboutToClose)
        onAboutToClose();
    closeGrid();
    if (onCloseRequested)
        onCloseRequested();
}

// Frames the clip: its start at the label column's right edge, zoomed so the whole clip fits the grid width.
// A pattern on a card shows one page of cells, each as wide as on a full page.
void DrumMachineComponent::fitViewToClip() {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const double gridWidth = std::max(1.0, static_cast<double>(getWidth() - kLabelColumnWidth));
    if (host_ != nullptr) {
        const double pageBeats = getStepsPerPage() * getStepBeats();
        setHorizontalView(gridWidth / pageBeats, c->startBeat + page_ * pageBeats);
        return;
    }
    const double fitted = c->lengthBeats > 0.0 ? gridWidth / c->lengthBeats : view_.pixelsPerBeat;
    setHorizontalView(fitted, c->startBeat);
}

// The cells come from the live tempo map but the hits from the last refresh, so a change of signature must refresh
// before the next paint: one frame of old hits on new cells shows as a jump before the glide.
void DrumMachineComponent::followTimeSignature() {
    if (isOpen() && transport_ != nullptr && transport_->getTempoMapRevision() != shownTempoMapRevision_)
        refreshFromDoc();
}

void DrumMachineComponent::refreshFromDoc() {
    if (!isOpen())
        return;
    if (doc_ == nullptr) {
        requestClose();
        return;
    }
    const bool restored =
        undoManager_ != nullptr && restoreWatch_.take(undoManager_->isRestoring(), undoManager_->getRestoreSerial());
    if (!followDraft(restored))
        return;
    const auto* c = clip();
    if (c == nullptr) {
        requestClose();
        return;
    }
    clipLoop_->clipMayHaveMoved();
    syncLanes(true);
    const auto returned =
        restored ? firstReturnedHit(*c) : std::nullopt; // before outlinePatternChange moves seenNotes_
    const bool sameGrid = shownCells_.sameCells(cellGrid());
    glideRestore_ = restored; // a velocity an undo or redo changed glides (cells and lanes), a live edit does not
    if (!sameGrid)
        resetSelection(); // its steps were cells of the old grid
    else if (restored)
        clearSelection();
    followsNotes_ = host_ != nullptr
                        ? followsNotes_ || restored
                        : sameGrid && (followsNotes_ || (restored && drumgrid::onlyMoved(seenNotes_, c->notes)));
    rebuildCells(host_ == nullptr || sameGrid);
    splitWrappedGlides();
    outlinePatternChange(c->notes);
    syncRowLengths(sameGrid);
    showGridChoice();
    const int steps = getStepCount();
    focus_.step = juce::jlimit(0, std::max(0, steps - 1), focus_.step);
    layoutRows();
    followPattern(sameGrid);
    if (returned) // an undo put a hit back: the keys stand on it, as the lane's cursor stands on a returned dot
        setFocusCell(*returned);
    refreshGroove();
    presentDraft(true);
    glideRestore_ = false;
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
    if (ideasPanel_ != nullptr)
        ideasPanel_->refresh();
}

// Undo and redo hand focus to the first hit they bring back (a redo that deletes returns none, so focus stays put).
std::optional<DrumMachineComponent::Cell> DrumMachineComponent::firstReturnedHit(const synth::Clip& clip) const {
    std::vector<synth::NoteId> before;
    before.reserve(seenNotes_.size());
    for (const auto& note : seenNotes_)
        before.push_back(note.id);
    const auto& cells = cellGrid();
    std::optional<Cell> first;
    for (const auto& note : clip.notes) {
        if (std::find(before.begin(), before.end(), note.id) != before.end())
            continue;
        const int row = rowOfPitch(note.pitch);
        if (row < 0)
            continue;
        const Cell cell{row, cells.cellOf(note.startBeat)};
        if (!first || cell.row < first->row || (cell.row == first->row && cell.step < first->step))
            first = cell;
    }
    return first;
}

//==============================================================================
// Merges the rows the clip needs into the rows on screen, in table order. A row that arrives grows in and one that
// goes shrinks out (startRowMotion); `animate` false, or no motion allowed, lands every row at once.
void DrumMachineComponent::syncLanes(bool animate) {
    pullKitRows();
    const auto target = visibleDrumLanes(clip(), showAll_, hasKit_ ? &kitRows_ : nullptr);
    // The picked row's pad was just switched off: the lane below the grid moves to the first row left.
    if (hasKit_ && kitRows_.hidden.count(selectedPitch_) > 0 && !target.empty())
        setSelectedPitch(target.front().pitch);
    const int focusPitch = slotIndexForRow(focus_.row) >= 0 ? slots_[(size_t)focus_.row].lane.pitch : -1;

    std::map<int, const LaneSlot*> old;
    for (const auto& slot : slots_)
        old[slot.lane.pitch] = &slot;
    std::map<int, const DrumLane*> wanted;
    for (const auto& lane : target)
        wanted[lane.pitch] = &lane;

    std::vector<int> pitches;
    for (const auto& [pitch, slot] : old)
        pitches.push_back(pitch);
    for (const auto& [pitch, lane] : wanted)
        if (old.count(pitch) == 0)
            pitches.push_back(pitch);
    std::sort(pitches.begin(), pitches.end(), [](int a, int b) { return rankOfPitch(a) < rankOfPitch(b); });

    const bool animating = animate && motionAllowed();
    std::vector<LaneSlot> merged;
    for (int pitch : pitches) {
        LaneSlot slot;
        if (old.count(pitch) > 0)
            slot = *old[pitch];
        else
            slot.lane = *wanted[pitch], slot.reveal = animating ? 0.0f : 1.0f;
        if (wanted.count(pitch) > 0)
            slot.lane = *wanted[pitch]; // a renamed pad renames its row
        slot.from = slot.reveal;
        slot.to = wanted.count(pitch) > 0 ? 1.0f : 0.0f;
        if (!animating)
            slot.reveal = slot.to;
        merged.push_back(slot);
    }
    const bool changed = std::any_of(merged.begin(), merged.end(), [](const LaneSlot& s) { return s.reveal != s.to; });
    slots_ = std::move(merged);
    if (!animating)
        slots_.erase(std::remove_if(slots_.begin(), slots_.end(), [](const LaneSlot& s) { return s.to <= 0.0f; }),
                     slots_.end());

    focus_.row = 0;
    for (size_t i = 0; i < slots_.size(); ++i)
        if (slots_[i].lane.pitch == focusPitch)
            focus_.row = static_cast<int>(i);
    pruneSelection();
    if (changed)
        startRowMotion();
    else
        tellHost(host_, DrumHeightStage::landed);
}

void DrumMachineComponent::layoutRows() {
    const double maxScroll = maxScrollY();
    scrollY_ = juce::jlimit(0.0, maxScroll, scrollY_);
    rowTops_.clear();
    int y = canvasTop() - static_cast<int>(std::lround(scrollY_));
    for (const auto& slot : slots_) {
        rowTops_.push_back(y);
        y += rowHeightOf(slot);
    }
    pushRowsToLabels();
}

void DrumMachineComponent::pushRowsToLabels() {
    labels_.setBounds(0, canvasTop(), kLabelColumnWidth, gridHeight());
    std::vector<DrumRowLabels::Row> rows;
    const auto* c = clip();
    for (size_t i = 0; i < slots_.size(); ++i) {
        const auto& slot = slots_[i];
        DrumRowLabels::Row row;
        row.lane = slot.lane;
        row.lane.colour = colourGlide_->drawn(slot.lane.pitch, slot.lane.colour);
        row.top = (i < rowTops_.size() ? rowTops_[i] : canvasTop()) - canvasTop();
        row.height = rowHeightOf(slot);
        row.alpha = slot.reveal;
        row.selected = slot.lane.pitch == selectedPitch_;
        row.detail = describeRowSettings(slot.lane.pitch);
        if (c != nullptr) {
            row.muted = std::binary_search(c->mutedPitches.begin(), c->mutedPitches.end(), slot.lane.pitch);
            row.soloed = std::binary_search(c->soloPitches.begin(), c->soloPitches.end(), slot.lane.pitch);
            row.dimmed = rowSilenced(slot.lane.pitch);
        }
        rows.push_back(std::move(row));
    }
    leaveDepartingRow();
    labels_.setRows(std::move(rows));
}

void DrumMachineComponent::setShowAllDrums(bool showAll) {
    if (showAll_ == showAll)
        return;
    showAll_ = showAll;
    showAllButton_.setToggleState(showAll, juce::dontSendNotification);
    if (!isOpen())
        return;
    syncLanes(true);
    layoutRows();
    refreshClipExtras();
    repaint();
}

int DrumMachineComponent::getLaneCount() const noexcept { return static_cast<int>(slots_.size()); }

int DrumMachineComponent::getLanePitch(int row) const noexcept {
    return slotIndexForRow(row) >= 0 ? slots_[(size_t)row].lane.pitch : -1;
}

int DrumMachineComponent::rowOfPitch(int pitch) const noexcept {
    for (size_t i = 0; i < slots_.size(); ++i)
        if (slots_[i].lane.pitch == pitch && slots_[i].to > 0.0f)
            return static_cast<int>(i);
    return -1;
}

void DrumMachineComponent::setFocusCell(Cell cell) {
    if (slots_.empty())
        return;
    focus_.row = juce::jlimit(0, static_cast<int>(slots_.size()) - 1, cell.row);
    focus_.step = juce::jlimit(0, std::max(0, getStepCount() - 1), cell.step);
    ensureCellVisible(focus_);
    announceFocus();
    repaint();
}

void DrumMachineComponent::lookAndFeelChanged() {
    resized();
    repaint();
}

void DrumMachineComponent::visibilityChanged() {
    if (!isVisible()) {
        endGesture(false);
        wheel_.stop();
    }
}

void DrumMachineComponent::setTimelineDoc(synth::TimelineDoc* doc) {
    if (doc != doc_ && isDraft())
        requestClose(); // the empty grid belongs to the old project
    doc_ = doc;
}

synth::TrackId DrumMachineComponent::getTrackId() const {
    if (isDraft())
        return draft_->track();
    const auto* track = doc_ != nullptr && clipId_.isValid() ? doc_->getTrackForClip(clipId_) : nullptr;
    return track != nullptr ? track->id : synth::TrackId{};
}

const synth::Clip* DrumMachineComponent::draftClip() const { return isDraft() ? &draft_->clip() : nullptr; }

float DrumMachineComponent::draftOutlineAmount() const noexcept { return look_->outline.value(); }

bool DrumMachineComponent::openDraft(synth::TrackId trackId, double playheadBeat) {
    if (doc_ == nullptr)
        return false;
    auto draft = std::make_unique<DrumMachineDraft>(trackId, playheadBeat);
    if (!draft->fit(*doc_, meterOf(transport_)))
        return false;
    if (isDraft() && draft_->track() == trackId && draft_->clip().startBeat == draft->clip().startBeat)
        return true; // already open on this bar: what was set on it stays
    resetForOpen();
    draft->seenReplaceCount = doc_->getReplaceCount();
    draft_ = std::move(draft);
    showOpened();
    return true;
}

} // namespace synth::ui
