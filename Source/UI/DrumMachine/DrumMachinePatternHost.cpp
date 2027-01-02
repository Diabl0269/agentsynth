// DrumMachineComponent: the grid on the Drum Sequencer's card. The card owns the pattern and the rows of controls it
// adds; this unit holds what the grid does differently there: two rows of tools instead of the timeline header, pages
// of steps instead of zoom and scroll, a height that follows its rows and lanes, the hits a playing pass adds or skips,
// and the whole-pattern edits (Move, Randomize, Steps). Every branch elsewhere is behind `host_`, so the timeline's
// grid is untouched. Move and the marks of a playing pass serve a clip on the timeline too.
// docs/modules/drum-sequencer.md#the-card.

#include "DrumCellBorder.h"
#include "DrumClipExtras.h"
#include "DrumIdeasPanel.h"
#include "DrumMachineComponent.h"
#include "DrumMachineDraft.h"
#include "DrumPatternHost.h"
#include "DrumToolbarCaption.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/HearNotes.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kRowPad = 2;
constexpr int kToolRow = 24;
constexpr int kToolRowGap = 4;
constexpr int kStripRow = 18;
constexpr int kToolGap = 4;
constexpr int kGroupGap = 8;
constexpr int kIdeasButtonWidth = 56;
constexpr int kFieldHeight = 20;
constexpr int kPatternHeaderHeight = 2 * kRowPad + 2 * kToolRow + kToolRowGap + kToolRowGap + kStripRow;
constexpr int kPageCells = 16;
constexpr int kTripletPageCells = 12;
constexpr double kShortestPageBeats = 1.0; // a shorter page would need more zoom than the view allows
constexpr float kAddedHitAlpha = 0.28f;
constexpr double kPatternFadeMs = 160.0;
constexpr double kRandomDensity = 0.5;
constexpr const char* kRateCaption = "Rate";
constexpr const char* kHumaniseCaption = "Humanise";
} // namespace

void DrumMachineComponent::setPatternHost(DrumPatternHost* host) {
    host_ = host;
    if (host == nullptr)
        return;
    setOpaque(false); // the card's body shows round the grid
    tabWalk_->setPassive(true);
    for (juce::Component* part :
         {static_cast<juce::Component*>(&backButton_), static_cast<juce::Component*>(&viewSwitch_),
          static_cast<juce::Component*>(&getPlayClipButton()), static_cast<juce::Component*>(&swingField_)})
        part->setVisible(false);
    for (auto* field : extras_->fields()) // the card has its own, for its pattern
        field->setVisible(false);
    for (auto* arrow : extras_->arrows())
        arrow->setVisible(false);
    stepsCombo_.setTitle(kRateCaption);
    stepsCombo_.setTooltip("Rate: the length of one step, straight, triplet or dotted. Hits keep their place in time.");
    setTitle("Drum pattern");
    setRulerBandHeight(kPatternHeaderHeight - kToolbarHeight);
}

int DrumMachineComponent::patternHeight(bool landed) const noexcept {
    int height = canvasTop() + LaneChipRow::kHeight + 2 * kBottomPad + kDrumHostFieldsRow;
    for (const auto& slot : slots_)
        height += landed ? (slot.to > 0.0f ? kRowHeight : 0) : rowHeightOf(slot);
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        height += landed ? (bands_[(size_t)i].to > 0.0f ? kLaneHeight : 0) : laneHeightOf(static_cast<DrumLaneKind>(i));
    return height;
}

//==============================================================================
// Hear notes, the host's own tools, Ideas, and Humanise, Show all and the host's last tool at the right end; under them
// the host's pattern slots with Rate before its fields at the right.
void DrumMachineComponent::layoutPatternToolbar() {
    const auto& theme = synth::theme::themeOf(*this);
    auto area = getLocalBounds().withHeight(canvasTop()).reduced(kBottomPad, kRowPad);
    auto tools = area.removeFromTop(kToolRow);
    area.removeFromTop(kToolRowGap);
    auto patterns = area.removeFromTop(kToolRow);
    hearNotes_->button().setBounds(tools.removeFromLeft(kToolRow));
    tools.removeFromLeft(kToolGap);
    toolsArea_ = tools.removeFromLeft(host_->toolsWidth);
    tools.removeFromLeft(kToolGap);
    ideasButton_.setBounds(tools.removeFromLeft(kIdeasButtonWidth));
    if (host_->toolsRightWidth > 0) {
        toolsRightArea_ = tools.removeFromRight(host_->toolsRightWidth);
        tools.removeFromRight(kGroupGap);
    }
    const int showAllWidth = theme::AppLookAndFeel::togglePillWidth(showAllButton_.getButtonText());
    showAllButton_.setBounds(tools.removeFromRight(showAllWidth).withSizeKeepingCentre(showAllWidth, kFieldHeight));
    tools.removeFromRight(kGroupGap);
    const int humaniseWidth = humaniseField_.getIdealWidth(kFieldHeight);
    const int humaniseCaption = drumtoolbar::captionWidth(theme, kHumaniseCaption);
    humaniseField_.setBounds(tools.removeFromRight(humaniseWidth).withSizeKeepingCentre(humaniseWidth, kFieldHeight));
    humaniseCaptionBounds_ = tools.removeFromRight(std::min(humaniseCaption, tools.getWidth()));
    patterns.removeFromRight(host_->patternRowRightWidth + kGroupGap);
    const int rateWidth = gridBoxWidth(false);
    stepsCombo_.setBounds(patterns.removeFromRight(rateWidth).withSizeKeepingCentre(rateWidth, kFieldHeight));
    stepsCaptionBounds_ = patterns.removeFromRight(drumtoolbar::captionWidth(theme, kRateCaption));
    moreButton_->setVisible(false);
}

juce::Rectangle<int> DrumMachineComponent::patternFieldsArea() const noexcept {
    return {kBottomPad, chips_.getBottom() + kBottomPad, std::max(0, getWidth() - 2 * kBottomPad),
            kDrumHostFieldsRow - kBottomPad};
}

// What the tools row takes with none of the host's own tools: the host shortens its labels when they do not fit too.
int DrumMachineComponent::patternToolsWidthOfOwn() const {
    const auto& theme = synth::theme::themeOf(*this);
    return 2 * kBottomPad + kToolRow + 2 * kToolGap + kIdeasButtonWidth + kGroupGap +
           drumtoolbar::captionWidth(theme, kHumaniseCaption) + humaniseField_.getIdealWidth(kFieldHeight) + kGroupGap +
           theme::AppLookAndFeel::togglePillWidth(showAllButton_.getButtonText());
}

int DrumMachineComponent::patternHeaderHeight() { return kPatternHeaderHeight; }

int DrumMachineComponent::stepOfBeat(double beatInClip) const { return cellGrid().cellOf(beatInClip); }

juce::Rectangle<int> DrumMachineComponent::patternGridArea() const noexcept {
    return {0, canvasTop(), getWidth(), std::max(0, chips_.getY() - kBottomPad - canvasTop())};
}

// The well the rows and lanes lie in; the rest of the card's body shows through.
void DrumMachineComponent::paintPatternToolbar(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    drumtoolbar::paintCaption(g, theme, kRateCaption, stepsCaptionBounds_);
    drumtoolbar::paintCaption(g, theme, kHumaniseCaption, humaniseCaptionBounds_);
    g.setColour(theme.colors.bg1);
    g.fillRoundedRectangle(patternGridArea().toFloat(), theme.metrics.cornerRadiusSmall);
}

//==============================================================================
float DrumMachineComponent::patternHitShare(drumgrid::CellKey key) const {
    if (key < 0)
        return 1.0f;
    const int pitch = static_cast<int>(key / 1000000), step = static_cast<int>(key % 1000000);
    if (host_ == nullptr)
        return extras_->marks.hitShare(pitch, step);
    return host_->hitShare ? host_->hitShare(pitch, step) : 1.0f;
}

// A hit the pass adds: the row's colour, faint, in a dashed border, so it never reads as one that is stored.
void DrumMachineComponent::paintAddedHits(juce::Graphics& g, const LaneSlot& slot, int row,
                                          const std::vector<CellPaint>& cells) {
    juce::ignoreUnused(row);
    if (host_ != nullptr && !host_->addedHits)
        return;
    for (const auto& added : host_ != nullptr ? host_->addedHits() : extras_->marks.addedHits()) {
        if (added.pitch != slot.lane.pitch || added.alpha <= 0.0f)
            continue;
        for (const auto& cell : cells) {
            if (cell.step != added.step || cell.hits.velocity > 0)
                continue;
            const auto colour = drawnRowColour(cell.pitch);
            const float alpha = cell.rowAlpha * added.alpha;
            g.setColour(colour.withMultipliedAlpha(kAddedHitAlpha * alpha));
            g.fillRoundedRectangle(cell.area, cell.radius);
            if (cell.dense)
                continue;
            juce::Path border, dashed;
            border.addRoundedRectangle(cell.area.reduced(0.5f), cell.radius);
            const float dashes[] = {3.0f, 2.0f};
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, border, dashes, 2);
            const auto& colors = synth::theme::themeOf(*this).colors;
            g.setColour(readableOn(colour, colors.bg1.overlaidWith(colors.surface), 3.0f).withMultipliedAlpha(alpha));
            g.fillPath(dashed);
        }
    }
}

//==============================================================================
// 16 cells to a page, 12 of a triplet grid (a bar or half of one); the finest triplets take 24, a whole beat.
int DrumMachineComponent::getStepsPerPage() const {
    synth::DrumStep step;
    const bool triplet =
        synth::DrumStep::fromName(stepsCombo_.getCurrentName(), step) && step.kind == synth::NoteKind::triplet;
    int cells = triplet ? kTripletPageCells : kPageCells;
    while (cells * getStepBeats() < kShortestPageBeats - drumgrid::kBeatEpsilon)
        cells *= 2;
    return cells;
}

int DrumMachineComponent::getPageCount() const {
    const int perPage = getStepsPerPage();
    return std::max(1, (getStepCount() + perPage - 1) / perPage);
}

void DrumMachineComponent::capturePatternGrid() {
    if (host_ != nullptr)
        look_->grid.capture(*this, patternGridArea());
}

void DrumMachineComponent::showPage(int page) {
    page = juce::jlimit(0, getPageCount() - 1, page);
    if (host_ == nullptr || page == page_)
        return;
    capturePatternGrid();
    page_ = page;
    fitViewToClip();
    look_->grid.toFront(false);
    look_->grid.playAt(patternGridArea(), kPatternFadeMs);
    if (host_->changed)
        host_->changed();
}

// After every refresh: the page stays one the pattern has, and a grid that changed its step or length fades over from
// the picture taken before the edit.
void DrumMachineComponent::followPattern(bool sameGrid) {
    followsNotes_ = false;
    if (host_ == nullptr)
        return;
    page_ = juce::jlimit(0, getPageCount() - 1, page_);
    fitViewToClip();
    if (!sameGrid) {
        look_->grid.toFront(false);
        look_->grid.playAt(patternGridArea(), kPatternFadeMs);
    }
    if (host_->changed)
        host_->changed();
}

void DrumMachineComponent::swapPattern(const std::function<void()>& load, bool fade) {
    endGesture(false);
    for (auto& band : bands_)
        band.lane->cancelDrag(); // the rest of the ramp would write into the new pattern
    if (fade)
        capturePatternGrid();
    load();
    if (!isOpen() || clip() == nullptr)
        return;
    resetSelection();
    syncLanes(true);
    if (rowOfPitch(selectedPitch_) < 0 && !slots_.empty())
        setSelectedPitch(slots_.front().lane.pitch);
    hitMotions_.clear();
    changed_.clear();
    rebuildCells(false);
    seenNotes_ = clip()->notes;
    ownEditPending_ = false;
    syncRowLengths(false);
    showGridChoice();
    focus_.step = juce::jlimit(0, std::max(0, getStepCount() - 1), focus_.step);
    layoutRows();
    refreshGroove();
    followPattern(!fade);
    announceFocus();
    repaint();
    if (ideasPanel_ != nullptr)
        ideasPanel_->refresh();
}

void DrumMachineComponent::setPatternPlayhead(std::optional<double> beat) {
    if (beat.has_value()) {
        setTransportPlaying(true);
        setPlayheadBeat(*beat);
        return;
    }
    setTransportPlaying(false);
    playStep_ = -1;
    pendingSwung_.clear();
}

//==============================================================================
// Turns the pattern round by one step. A drum with a length of its own turns inside that length, so nothing that did
// not play comes into it; what is stored past an end stays where it is.
bool DrumMachineComponent::shiftPattern(int direction) {
    const auto* c = clip();
    if (c == nullptr || c->notes.empty() || direction == 0)
        return false;
    endGesture(false);
    clearSelection();
    const double by = direction * getStepBeats();
    struct Move {
        synth::NoteId id;
        double start;
        int pitch;
    };
    std::vector<Move> moves;
    for (const auto& note : c->notes) {
        const double own = rawRowEndBeats(note.pitch);
        const double length = own > 0.0 && own < c->lengthBeats ? own : c->lengthBeats;
        if (note.startBeat >= length - drumgrid::kBeatEpsilon)
            continue;
        double start = note.startBeat + by;
        if (start < -drumgrid::kBeatEpsilon)
            start += length;
        if (length - start < drumgrid::kBeatEpsilon)
            start = std::max(0.0, start - length);
        start = std::max(0.0, start);
        moves.push_back({note.id, start, note.pitch});
    }
    if (moves.empty())
        return false;
    record([this, &moves](synth::ClipId) {
        const synth::TimelineDoc::NotificationBatch batch(*doc_);
        for (const auto& move : moves)
            doc_->moveNote(move.id, move.start, move.pitch);
    });
    followsNotes_ = true;
    refreshFromDoc();
    announce(direction < 0 ? "Pattern moved one step left" : "Pattern moved one step right");
    return true;
}

// A hit that went round an end does not fly back across the grid: it shrinks out at one end and grows in at the other.
void DrumMachineComponent::splitWrappedGlides() {
    if (!followsNotes_)
        return;
    const float half = static_cast<float>(gridRegion().getWidth()) * 0.5f;
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& [key, hits] : cells_) {
        bool wrapped = false;
        float offset = 0.0f;
        for (const auto id : hits.ids)
            if (const float x = blockTween_.offsetFor(id.value).getX(); std::abs(x) > half) {
                offset = x;
                wrapped = true;
                blockTween_.erase(id.value);
            }
        if (!wrapped)
            continue;
        const int step = static_cast<int>(key % 1000000);
        const double length = shownCells_.length(step);
        beginHitMotion(key, true, hits);
        const double from = shownCells_.start(step) + static_cast<double>(offset) / view_.pixelsPerBeat;
        if (from >= 0.0)
            leavingHits_.push_back({static_cast<int>(key / 1000000), from, length, 1.0, hits, now});
    }
}

void DrumMachineComponent::randomizePattern(int seed) {
    if (const auto* c = clip())
        applyIdeaNotes(drumideas::randomize(c->notes, ideaGrid(), kRandomDensity, false, seed).notes, nullptr,
                       "New random pattern");
}

void DrumMachineComponent::setPatternSteps(int steps) {
    const auto* c = clip();
    const double beats = steps * getStepBeats();
    if (c == nullptr || steps < 1 || std::abs(beats - c->lengthBeats) < drumgrid::kBeatEpsilon)
        return;
    capturePatternGrid();
    recordSetting([beats](synth::TimelineDoc& d, synth::ClipId id) { d.resizeClip(id, beats); });
}

} // namespace synth::ui
