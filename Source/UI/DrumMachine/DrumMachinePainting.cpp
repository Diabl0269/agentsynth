// DrumMachineComponent: painting and the local playhead. The toolbar's controls are child components; this unit
// draws the clip name, the cells and the playhead line. Only the cells in view are visited, and a playhead move
// repaints just the old and new column strips and the line, so a stopped transport costs nothing.

#include "DrumCellBorder.h"
#include "DrumClipExtras.h"
#include "DrumMachineComponent.h"
#include "DrumMachineDraft.h"
#include "DrumPatternHost.h"
#include "DrumToolbarCaption.h"
#include "UI/DrumMachine/DrumLaneScroller.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/HearNotes.h"

#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PanelEdge.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kDraftOutlineWidth = 1.5f;
constexpr float kDraftOutlineDash = 5.0f;
constexpr float kDraftOutlineGap = 4.0f;
} // namespace

namespace {
constexpr int kPlayClipSlotWidth = 72;
constexpr int kDrumHearNotesWidth = 24;
constexpr int kLastButtonMinWidth = 18;
constexpr int kSwingFieldHeight = 18;
constexpr int kIdeasWidth = 56;
constexpr int kToolbarPad = 4;
constexpr float kRestingAlpha = 0.55f;
constexpr float kSilencedAlpha = 0.35f;
constexpr float kMutedHitAlpha = 0.4f;
constexpr float kBeatGroupShadeAlpha = 0.03f;
constexpr float kPlayColumnAlpha = 0.16f;
constexpr float kFlashAlpha = 0.55f;
constexpr float kChanceFillAlpha = 0.5f;
constexpr float kPlayheadLineWidth = TimelinePlayheadOverlay::kLineWidth;
constexpr int kPlayheadStripHalfWidth = TimelinePlayheadOverlay::kStripHalfWidth;
constexpr double kMaxLineXMagnitude = 1.0e6;
constexpr const char* kGridCaption = "Grid";
constexpr int kMoreSlot = kHeaderMoreWidth + kToolbarPad;
constexpr int kCompactGridBoxPad = 6; // each side of the compact Grid box's text, inside its rounded ends

using drumtoolbar::captionFont;
using drumtoolbar::captionWidth;

// The space between one header group's control and the next group's caption: two spacing units, so a caption reads
// as belonging to the field after it (one gap) and not to the one before (two). `groupsFit` says whether all the groups
// and the Ideas button fit with a gap of the given size; a header too narrow gives the gap up (to the caption gap, then
// to the pad) before any field loses its room, so a wider font never costs a field.
template <typename Fits>
int groupGap(const synth::theme::Theme& theme, Fits groupsFit) {
    for (const int gap : {2 * theme.metrics.spacingUnit, theme.metrics.captionGap})
        if (gap > kToolbarPad && groupsFit(gap))
            return gap;
    return kToolbarPad;
}
} // namespace

static_assert(DrumMachineComponent::kToolbarHeight == 20, "the toolbar matches the piano roll's header height");

//==============================================================================
int DrumMachineComponent::swingFieldWidth() const { return swingField_.getIdealWidth(kSwingFieldHeight); }

int DrumMachineComponent::humaniseFieldWidth() const { return humaniseField_.getIdealWidth(kSwingFieldHeight); }

// Sets the Grid box full size or compact and returns the width its longest choice needs.
int DrumMachineComponent::gridBoxWidth(bool compact) {
    if (stepsCombo_.isCompact() != compact)
        stepsCombo_.setCompact(compact);
    return theme::AppLookAndFeel::comboBoxWidthToFitItems(stepsCombo_) + (compact ? 2 * kCompactGridBoxPad : 0);
}

void DrumMachineComponent::setRollRestWidths(std::pair<int, int> fullAndNarrow) {
    if (rollRest_ == fullAndNarrow)
        return;
    rollRest_ = fullAndNarrow;
    layoutToolbar();
}

// Everything the header had no room for, each with the control's own greyed state and action.
void DrumMachineComponent::fillMoreMenu(juce::PopupMenu& menu) {
    juce::Component::SafePointer<DrumMachineComponent> safe(this);
    if (stepsCombo_.getWidth() == 0) {
        juce::PopupMenu grid;
        for (int i = 0; i < stepsCombo_.getNumItems(); ++i) {
            const int id = stepsCombo_.getItemId(i);
            grid.addItem(stepsCombo_.getItemText(i), stepsCombo_.isItemEnabled(id), id == stepsCombo_.getSelectedId(),
                         [safe, id] {
                             if (safe != nullptr)
                                 safe->stepsCombo_.setSelectedId(id, juce::sendNotificationSync);
                         });
        }
        menu.addSubMenu(kGridCaption, grid, stepsCombo_.isEnabled());
    }
    const auto percents = [&](const juce::String& name, const CardStepper& field,
                              std::function<void(DrumMachineComponent&, int)> set) {
        juce::PopupMenu sub;
        for (const int percent : {0, 10, 25, 50, 75, 100})
            sub.addItem(juce::String(percent) + "%", true, percent == field.getValue(), [safe, set, percent] {
                if (safe != nullptr)
                    set(*safe, percent);
            });
        menu.addSubMenu(name + " (" + juce::String(field.getValue()) + "%)", sub, field.isEnabled());
    };
    if (swingField_.getWidth() == 0)
        percents("Swing", swingField_, [](DrumMachineComponent& d, int percent) {
            d.swingField_.setValue(percent);
            d.commitSwingField();
        });
    if (humaniseField_.getWidth() == 0)
        percents("Humanise", humaniseField_,
                 [](DrumMachineComponent& d, int percent) { d.setHumanise(percent / 100.0); });
    if (extras_->variation.getWidth() == 0)
        percents("Variation", extras_->variation, [](DrumMachineComponent& d, int percent) {
            d.extras_->variation.setValue(percent);
            d.commitClipAmount(d.extras_->variation);
        });
    if (extras_->moveLeft->getWidth() == 0)
        addMoveToMenu(menu);
    if (extras_->density.getWidth() == 0)
        for (auto* field : {&extras_->density, &extras_->chance})
            percents(field->getTitle(), *field, [field](DrumMachineComponent& d, int percent) {
                field->setValue(percent);
                d.commitClipAmount(*field);
            });
    if (ideasButton_.getWidth() == 0)
        menu.addItem("Ideas...", ideasButton_.isEnabled(), false, [safe] {
            if (safe != nullptr)
                safe->openIdeasPanel();
        });
}

void DrumMachineComponent::layoutToolbar() {
    if (host_ != nullptr) {
        layoutPatternToolbar();
        return;
    }
    auto header = getLocalBounds().removeFromTop(kToolbarHeight).reduced(kToolbarPad, 1);
    const auto& theme = synth::theme::themeOf(*this);
    int stepsCaptionW = captionWidth(theme, kGridCaption);
    const int swingCaptionW = captionWidth(theme, "Swing");
    const int humaniseCaptionW = captionWidth(theme, "Humanise");
    const int showAllWidth = theme::AppLookAndFeel::togglePillWidth(showAllButton_.getButtonText());
    int stepsBoxW = gridBoxWidth(false);
    // What the three groups and the Ideas button need with a given gap; the name's share (which gives way first)
    // and the four buttons' pads come off the header before them.
    // A header too narrow for every group with the whole Clips chip keeps the chip's triangle alone; one still too
    // narrow (wider system fonts) takes the chip's remaining room from Play clip, and then the Grid box turns compact
    // (no chevron, smaller text), so no field is lost to either.
    const auto groupsNeeded = [&] {
        return stepsCaptionW + stepsBoxW + swingCaptionW + swingFieldWidth() + humaniseCaptionW + humaniseFieldWidth() +
               3 * kToolbarPad + kLastButtonMinWidth;
    };
    // The switch turns compact when its words would cost either view a control: a rule of the header's width and the
    // kit alone, so both views show the same switch at the same place.
    const int fixedRest = kPlayClipSlotWidth + kDrumHearNotesWidth + showAllWidth + 5 * kToolbarPad;
    const int tightRest = fixedRest - (kClipsBackCompactSlotWidth - 2 * kToolbarPad);
    const int fullBoxW = stepsBoxW;
    stepsBoxW = gridBoxWidth(true);
    const int leastDrum = tightRest + groupsNeeded() + kMoreSlot;
    stepsBoxW = gridBoxWidth(false);
    jassert(stepsBoxW == fullBoxW);
    // What narrows the Clips chip, Play clip and the Grid box is Ideas' full width: they give way before its word
    // is cut. The squeezed square is only for the header that has nothing left to give.
    const auto comfortNeeded = [&] { return groupsNeeded() + kIdeasWidth - kLastButtonMinWidth + kMoreSlot; };
    const int afterBack = header.getWidth() - kClipsBackCompactSlotWidth;
    const bool compactSwitch = afterBack - kViewSwitchWidth < std::max(leastDrum, rollRest_.second);
    const int switchWidth = compactSwitch ? kViewSwitchCompactWidth : kViewSwitchWidth;
    viewSwitch_.setCompact(compactSwitch);
    const int fixedWidth = switchWidth + fixedRest;
    const bool compactBack = header.getWidth() - kClipsBackSlotWidth - fixedWidth < comfortNeeded();
    const int backSlot = compactBack ? kClipsBackCompactSlotWidth : kClipsBackSlotWidth;
    const bool tight = header.getWidth() - backSlot - fixedWidth < comfortNeeded();
    const int playWidth = kPlayClipSlotWidth - (tight ? kClipsBackCompactSlotWidth - 2 * kToolbarPad : 0);
    if (header.getWidth() - backSlot - fixedWidth + kPlayClipSlotWidth - playWidth < comfortNeeded())
        stepsBoxW = gridBoxWidth(true);
    const int beforeGroups = backSlot + switchWidth + playWidth + kDrumHearNotesWidth + showAllWidth + 5 * kToolbarPad;
    // Variation, then Move, come in whole while every group before them and Ideas keep their full size and spacing and
    // a short clip name still reads in full; the More button holds what is left out.
    const int groupsRoom = header.getWidth() - beforeGroups;
    const auto rowNeeded = [&](int extras, int g) {
        const bool more = extras < 2 || extras_->density.getWidth() == 0;
        return stepsCaptionW + stepsBoxW + swingCaptionW + swingFieldWidth() + humaniseCaptionW + humaniseFieldWidth() +
               2 * g + kToolbarPad + headerExtrasWidth(extras, g) + (more ? kMoreSlot : 0);
    };
    // The last thing to give before a control goes to the menu: the word "Grid", since the box beside it reads as one.
    if (groupsRoom < rowNeeded(0, kToolbarPad) + kLastButtonMinWidth)
        stepsCaptionW = 0;
    const int nameRoom =
        juce::GlyphArrangement::getStringWidthInt(captionFont(theme), DrumMachineDraft::kName) + 3 * kToolbarPad;
    int extras = 2;
    while (extras > 0 && groupsRoom < rowNeeded(extras, 2 * theme.metrics.spacingUnit) + kIdeasWidth + nameRoom)
        --extras;
    const int lastButton = extras > 0 ? kIdeasWidth : kLastButtonMinWidth;
    const int gap = groupGap(theme, [&](int g) { return groupsRoom >= rowNeeded(extras, g) + lastButton; });
    // The name also gives way to the piano roll's controls after the switch, which this header's width holds too.
    const int rollRoom =
        header.getWidth() - backSlot - switchWidth - kToolbarPad -
        (header.getWidth() - backSlot - switchWidth >= rollRest_.first ? rollRest_.first : rollRest_.second);
    const int nameWidth =
        juce::jlimit(0, std::max(0, rollRoom), groupsRoom - rowNeeded(extras, gap) - kIdeasWidth - 3 * kToolbarPad);
    backButton_.setBounds(clipsBackChipBounds(kToolbarHeight, backSlot));
    header.removeFromLeft(backSlot - (compactBack ? kToolbarPad : 0)); // the name starts where the piano roll's does
    nameBounds_ = header.removeFromLeft(std::min(nameWidth, 220));
    if (!nameBounds_.isEmpty())
        header.removeFromLeft(kToolbarPad);
    viewSwitch_.setBounds(header.removeFromLeft(switchWidth));
    header.removeFromLeft(kToolbarPad);
    clipLoop_->button().setBounds(header.removeFromLeft(playWidth));
    header.removeFromLeft(kToolbarPad);
    // Play clip's own top and height: Tab sorts by y before x.
    hearNotes_->button().setBounds(header.removeFromLeft(kDrumHearNotesWidth)
                                       .withY(clipLoop_->button().getY())
                                       .withHeight(clipLoop_->button().getHeight()));
    header.removeFromLeft(kToolbarPad);
    showAllButton_.setBounds(header.removeFromLeft(showAllWidth));
    header.removeFromLeft(kToolbarPad);
    // The groups after the name's own share each go in whole or not at all: a toolbar too narrow for one leaves that
    // group (and the ones after it) with no bounds, so its parts never overlap the next group's. What is left out is
    // in the More button's menu at the header's end.
    const juce::Rectangle<int> moreSlot = header;
    const auto place = [&](juce::Rectangle<int> row) {
        bool room = true;
        const auto takes = [&](int width) {
            room = room && row.getWidth() >= width;
            return room;
        };
        const juce::Rectangle<int> none;
        stepsCaptionBounds_ = swingCaptionBounds_ = humaniseCaptionBounds_ = none;
        if (takes(stepsCaptionW + stepsBoxW)) {
            stepsCaptionBounds_ = row.removeFromLeft(stepsCaptionW);
            stepsCombo_.setBounds(row.removeFromLeft(stepsBoxW));
            row.removeFromLeft(gap);
        } else {
            stepsCombo_.setBounds(none);
        }
        if (takes(swingCaptionW + swingFieldWidth())) {
            swingCaptionBounds_ = row.removeFromLeft(swingCaptionW);
            swingField_.setBounds(
                row.removeFromLeft(swingFieldWidth()).withSizeKeepingCentre(swingFieldWidth(), kSwingFieldHeight));
            row.removeFromLeft(gap);
        } else {
            swingField_.setBounds(none);
        }
        if (takes(humaniseCaptionW + humaniseFieldWidth())) {
            humaniseCaptionBounds_ = row.removeFromLeft(humaniseCaptionW);
            humaniseField_.setBounds(row.removeFromLeft(humaniseFieldWidth())
                                         .withSizeKeepingCentre(humaniseFieldWidth(), kSwingFieldHeight));
        } else {
            humaniseField_.setBounds(none);
        }
        placeHeaderExtras(row, room ? extras : 0, gap);
        if (room)
            row.removeFromLeft(kToolbarPad);
        // The last button may be squeezed to a square before it gives way.
        ideasButton_.setBounds(takes(kLastButtonMinWidth) ? row.removeFromLeft(kIdeasWidth) : none);
        return room;
    };
    const bool all = place(moreSlot) && !extras_->someInMenu();
    moreButton_->setVisible(!all);
    if (!all) {
        auto row = moreSlot;
        moreButton_->setBounds(row.removeFromRight(kHeaderMoreWidth).reduced(0, 2));
        row.removeFromRight(kToolbarPad);
        place(row);
    }
}

std::vector<DrumMachineComponent::HeaderCaptionForTest> DrumMachineComponent::headerCaptionsForTest() const {
    const auto& theme = synth::theme::themeOf(*this);
    std::vector<HeaderCaptionForTest> out;
    for (const auto& [text, rect] : {std::pair<const char*, juce::Rectangle<int>>{kGridCaption, stepsCaptionBounds_},
                                     {"Swing", swingCaptionBounds_},
                                     {"Humanise", humaniseCaptionBounds_},
                                     {"Variation", extras_->variationCaption},
                                     {"Move", extras_->moveCaption}}) {
        HeaderCaptionForTest c{text, rect};
        if (!rect.isEmpty()) {
            c.textRight = rect.getRight() - theme.metrics.captionGap;
            c.textLeft = c.textRight - juce::GlyphArrangement::getStringWidthInt(captionFont(theme), text);
        }
        out.push_back(c);
    }
    return out;
}

void DrumMachineComponent::resized() {
    layoutBottom(); // first: the header's More button holds the lane row's fields when they do not fit
    layoutToolbar();
    layoutRows();
    if (host_ != nullptr)
        fitViewToClip();
}

void DrumMachineComponent::paintToolbar(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.surface);
    g.fillRect(0, 0, getWidth(), kToolbarHeight);
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(kToolbarHeight - 1, 0.0f, static_cast<float>(getWidth()));
    const int nameLeft = clipEditorNameLeft(backButton_.getBounds());
    paintClipEditorName(g, theme,
                        {nameLeft, nameBounds_.getY(), nameBounds_.getRight() - nameLeft, nameBounds_.getHeight()},
                        look_->name);
    g.setFont(captionFont(theme));
    g.setColour(theme.colors.textMuted);
    // Right-justified inside the rect minus the gap, so the text ends one caption gap short of its control.
    g.drawText(kGridCaption, stepsCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
    g.drawText("Swing", swingCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
    g.drawText("Humanise", humaniseCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
    paintClipCaptions(g, true);
}

// "for Kick" beside the lane chips: the row the lanes edit.
void DrumMachineComponent::paintLaneCaption(juce::Graphics& g) {
    if (host_ == nullptr)
        paintClipCaptions(g, false);
    if (forBounds_.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.setColour(theme.colors.textMuted);
    g.drawText("for " + drumLaneFor(kitRows(), selectedPitch_).name, forBounds_, juce::Justification::centredLeft,
               true);
}

//==============================================================================
void DrumMachineComponent::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    if (host_ != nullptr) {
        paintPatternToolbar(g);
    } else {
        g.fillAll(theme.colors.bg1);
        paintToolbar(g);
    }
    paintLaneCaption(g);
    focusStepIn_.follow(focusRingKey());
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(gridRegion());
        paintCells(g);
        paintRowEdges(g);
        paintCopyPreview(g);
        paintBarLines(g); // over a preview too
        paintDraftOutline(g);
        paintSelection(g);
        paintPlayhead(g);
    }
    paintCopyHint(g);
}

// One line down the rows, in the colour of the timeline's bar lines.
void DrumMachineComponent::paintBarLines(juce::Graphics& g) {
    if (slots_.empty())
        return;
    const int last = static_cast<int>(slots_.size()) - 1;
    const int bottom = std::min(gridRegion().getBottom(), rowTop(last) + rowHeightOf(slots_[(size_t)last]));
    drumblocks::paintBarLines(g, synth::theme::themeOf(*this), barLineXs(), static_cast<float>(canvasTop()),
                              static_cast<float>(bottom));
}

// Row by row: the cells first, then the hits, so a hit on its way to another grid's cell is never covered by the cell
// next to it.
void DrumMachineComponent::paintCells(juce::Graphics& g) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const auto clipBounds = g.getClipBounds();
    const auto& grid = cellGrid();
    const int first = std::max(0, grid.cellOf(xToBeat(clipBounds.getX()) - c->startBeat));
    const int last = std::min(grid.count() - 1, grid.cellOf(xToBeat(clipBounds.getRight()) - c->startBeat));
    for (int row = 0; row < static_cast<int>(slots_.size()); ++row) {
        const auto& slot = slots_[(size_t)row];
        const int top = rowTop(row);
        const int height = rowHeightOf(slot);
        if (height <= 0 || top + height < clipBounds.getY() || top > clipBounds.getBottom())
            continue;
        std::vector<CellPaint> cells;
        for (int step = first; step <= last; ++step)
            if (auto cell = cellToPaint(slot, row, step); !cell.area.isEmpty())
                cells.push_back(std::move(cell));
        paintRowBases(g, slot, row, cells);
        for (const auto& cell : cells)
            paintCell(g, cell);
        paintAddedHits(g, slot, row, cells);
        paintLeavingHits(g, slot, row);
    }
}

DrumMachineComponent::CellPaint DrumMachineComponent::cellToPaint(const LaneSlot& slot, int row, int step) const {
    CellPaint cell;
    const int pitch = slot.lane.pitch;
    const auto& cells = cellGrid();
    const int source = ghostSourceStep(row, step);
    cell.key = drumgrid::cellKey(pitch, step);
    cell.ghost = source >= 0;
    cell.hitKey = cell.ghost ? drumgrid::cellKey(pitch, source) : cell.key;
    cell.step = step;
    cell.pitch = pitch;
    cell.area = cellBounds(row, step).toFloat();
    if (const auto* c = clip())
        cell.shownShare = std::min(cells.length(step), c->lengthBeats - cells.start(step)) / cells.step();
    cell.radius = cellRadius(cells.step());
    cell.rowAlpha = slot.reveal * (rowSilenced(pitch) ? kSilencedAlpha : 1.0f);
    cell.dense = cell.radius <= 0.0f;
    cell.hits = hitsToPaint(cell, row);
    return cell;
}

// A leaving hit is drawn from what its motion remembers, since the cell no longer holds it.
drumgrid::CellHits DrumMachineComponent::hitsToPaint(const CellPaint& cell, int row) const {
    if (cell.ghost) {
        auto hits = shownHits(cell.hitKey);
        drumgrid::dropHitsPast(hits, cellGrid().length(cell.step) / cellGrid().step());
        return hits;
    }
    const int velocity = getCellVelocity(row, cell.step);
    if (velocity > 0)
        return gesture_.kind == Gesture::Kind::Stroke && gesture_.strokeKeys.count(cell.key) > 0
                   ? drumgrid::previewHit(velocity)
                   : shownHits(cell.key);
    const auto motion = hitMotions_.find(cell.key);
    return motion != hitMotions_.end() && !motion->second.growing ? motion->second.hits : drumgrid::CellHits{};
}

// The row's empty cells. Just after the step changed, the previous grid's cells with these fading in over them.
void DrumMachineComponent::paintRowBases(juce::Graphics& g, const LaneSlot& slot, int row,
                                         const std::vector<CellPaint>& cells) {
    const float fade = gridFade();
    const auto* c = clip();
    if (fade < 1.0f && c != nullptr && fadingCells_.step() > 0.0) {
        const auto visible = g.getClipBounds();
        const double from = std::max(0.0, xToBeat(visible.getX()) - c->startBeat);
        const double to = std::min(c->lengthBeats, xToBeat(visible.getRight()) - c->startBeat);
        CellPaint old;
        old.pitch = slot.lane.pitch;
        old.radius = cellRadius(fadingCells_.step());
        old.dense = old.radius <= 0.0f;
        old.rowAlpha = slot.reveal * (rowSilenced(old.pitch) ? kSilencedAlpha : 1.0f);
        for (old.step = fadingCells_.cellOf(from); fadingCells_.start(old.step) < to; ++old.step) {
            const double start = fadingCells_.start(old.step);
            old.key = drumgrid::cellKey(old.pitch, old.step);
            old.area =
                cellRectForSpan(row, start, std::min(fadingCells_.length(old.step), c->lengthBeats - start)).toFloat();
            paintCellBase(g, old, fadingCells_, fadingHits_.count(old.key) == 0);
        }
        g.beginTransparencyLayer(fade);
        g.setColour(synth::theme::themeOf(*this).colors.bg1);
        g.fillRect(visible.withY(rowTop(row)).withHeight(rowHeightOf(slot)));
    }
    for (const auto& cell : cells)
        paintCellBase(g, cell, cellGrid(), cell.hits.velocity <= 0);
    if (fade < 1.0f && c != nullptr && fadingCells_.step() > 0.0)
        g.endTransparencyLayer();
}

void DrumMachineComponent::paintCell(juce::Graphics& g, const CellPaint& cell) {
    const auto& theme = synth::theme::themeOf(*this);
    if (cell.hits.velocity > 0)
        paintCellHit(g, cell);
    if (gesture_.kind == Gesture::Kind::Stroke && gesture_.strokeKeys.count(cell.key) > 0)
        paintStrokeOutline(g, cell.area, cell.radius);
    // A cell a pattern change just touched keeps an outline in the theme's change colour that fades out. A line in the
    // canvas colour inside it parts it from a hit's lane colour, which no single outline colour contrasts with
    // everywhere; it leaves a gap for an accented hit's tick.
    if (const float amount = changedAmount(cell.key); amount > 0.0f) {
        if (!cell.dense) {
            juce::Graphics::ScopedSaveState state(g);
            if (accentTick(cell.hits) > 0.0f)
                g.excludeClipRegion(cell.area.toNearestInt().withHeight(
                    static_cast<int>(drumcell::kChangeOutlineWidth * 2.0f))); // the tick's band
            g.setColour(theme.colors.bg1.withMultipliedAlpha(amount));
            drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kChangeOutlineWidth,
                                   drumcell::kChangeOutlineWidth); // covers 1.5..3 px in
        }
        g.setColour(theme.colors.changeOutline.withMultipliedAlpha(amount));
        drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kChangeOutlineWidth); // covers 0..1.5 px in
    }
}

// The hits of the previous grid, still shrinking out at their old places after the resolution changed.
void DrumMachineComponent::paintLeavingHits(juce::Graphics& g, const LaneSlot& slot, int row) {
    for (const auto& hit : leavingHits_) {
        if (hit.pitch != slot.lane.pitch)
            continue;
        CellPaint cell;
        cell.key = cell.hitKey = -1; // no cell of the current grid: no motion, mark or flash is looked up for it
        cell.pitch = hit.pitch;
        cell.area = cellRectForSpan(row, hit.startBeat, hit.lengthBeats).toFloat();
        cell.shownShare = hit.shownShare;
        cell.radius = cellRadius(hit.lengthBeats / hit.shownShare);
        cell.rowAlpha = slot.reveal * (rowSilenced(hit.pitch) ? kSilencedAlpha : 1.0f);
        cell.dense = cell.radius <= 0.0f;
        cell.leaving = leavingProgress(hit);
        cell.hits = hit.hits;
        if (!cell.area.isEmpty())
            paintCellHit(g, cell);
    }
}

// The cell without its hit: its surface, the shaded beat group, the playing column's tint, and an `empty` one's border.
void DrumMachineComponent::paintCellBase(juce::Graphics& g, const CellPaint& cell, const synth::DrumCellGrid& cells,
                                         bool empty) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    // Every other beat group is shaded like the step sequencer's every other group of four, so the pulse stays
    // readable. A cell belongs to the beat it starts in, so a dotted grid's groups differ in size.
    // Where the cells start again at bar lines so do the groups.
    const double start = cells.start(cell.step);
    const double from = cells.restartsAtBars() ? cells.bars()[(size_t)cells.barOf(start)].start : 0.0;
    const int group = static_cast<int>(std::floor(start - from + drumgrid::kBeatEpsilon));
    g.setColour(colors.surface.withMultipliedAlpha(cell.rowAlpha));
    g.fillRoundedRectangle(cell.area, cell.radius);
    if (group % 2 == 1) {
        g.setColour(colors.textPrimary.withAlpha(kBeatGroupShadeAlpha * cell.rowAlpha));
        g.fillRoundedRectangle(cell.area, cell.radius);
    }
    if (showsPlayhead() && cell.step == playStep_ && &cells != &fadingCells_) {
        g.setColour(colors.accent.withAlpha(kPlayColumnAlpha * cell.rowAlpha));
        g.fillRoundedRectangle(cell.area, cell.radius);
    }
    if (empty && !cell.dense) {
        g.setColour(colors.border.withMultipliedAlpha(cell.rowAlpha * kRestingAlpha));
        drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kRestingBorderWidth);
    }
}

// A hit: its blocks (dimmer when it only plays some of the time), its marks and the flash, all in the hit's grow-in or
// shrink-out motion.
void DrumMachineComponent::paintCellHit(juce::Graphics& g, const CellPaint& cell) {
    float motionAlpha = 1.0f;
    float scale = 1.0f;
    if (cell.ghost)
        motionAlpha = kGhostAlpha * ghostFadeAt(cell.key); // a repeat past the drum's end: faint, fading in
    else if (cell.leaving >= 0.0f) {
        // The same shrink (or Reduce Motion fade) a removed hit takes in hitScaleAt.
        if (prefersReducedMotion())
            motionAlpha = 1.0f - cell.leaving;
        else
            scale = 1.0f - easeInCubic(cell.leaving);
    } else
        scale = hitScaleAt(cell.key, motionAlpha);
    const auto found = cells_.find(cell.hitKey);
    const bool present = found != cells_.end();
    DrumCellMarks marks;
    if (present)
        marks = marksOf(cell.pitch, cell.step, shownHits(cell.hitKey));
    const float alpha = cell.rowAlpha * motionAlpha * (present && found->second.muted ? kMutedHitAlpha : 1.0f) *
                        patternHitShare(cell.key); // a repeat past the drum's end is a hit of its own
    const auto centre = cell.area.getCentre();
    const auto scaled = juce::AffineTransform::scale(scale, scale, centre.x, centre.y);
    const auto blocks = paintCellBlocks(g, cell, scaled, alpha, marks.dimmed ? kChanceFillAlpha : 1.0f);
    {
        // The marks move with the hit and may sit just outside its body (an early tick), so they are not clipped to it.
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(scaled);
        paintCellMarks(g, cell.area, marks, alpha, cell,
                       drumcell::focusInset(cell.area, focusStepIn_.amount(cell.key)));
    }
    const float flash = flashAmount(cell.key);
    if (flash > 0.0f) {
        g.setColour(juce::Colours::white.withAlpha(kFlashAlpha * flash * alpha));
        g.fillPath(blocks);
    }
}

std::optional<drumgrid::CellKey> DrumMachineComponent::focusRingKey() const {
    if (!showsFocusRing(*this) || !isOpen() || focus_.row < 0 || focus_.row >= static_cast<int>(slots_.size()))
        return std::nullopt;
    return drumgrid::cellKey(slots_[(size_t)focus_.row].lane.pitch, focus_.step);
}

//==============================================================================
void DrumMachineComponent::paintPlayhead(juce::Graphics& g) {
    if (hasPlayheadX_)
        clipLoop_->paintPlayhead(g, gridRegion(), kPlayheadLineWidth, synth::theme::themeOf(*this).colors.accent,
                                 playheadLineX_, [this](double beat) { return beatToX(beat); });
}

void DrumMachineComponent::paintOverChildren(juce::Graphics& g) {
    // The edge of the fixed lane window, on the grid's last pixel row: outside the window, so no lane's ring is under
    // it, and painted before the grid's ring, which stays on top.
    if (laneScroller_->getHeight() > 0) {
        g.setColour(synth::theme::panelEdgeColour(synth::theme::themeOf(*this).colors));
        g.fillRect(0, laneScroller_->getY() - 1, getWidth(), 1);
    }
    if (!showsFocusRing(*this) || !isOpen() || slots_.empty())
        return;
    const auto rect = cellBounds(focus_.row, focus_.step);
    if (rect.isEmpty() || !gridRegion().intersects(rect))
        return;
    juce::Graphics::ScopedSaveState state(g);
    const auto& theme = synth::theme::themeOf(*this);
    // A narrow cell's ring stands further out, so at the grid's edge it needs that much room past the grid.
    const bool outside = drumcell::gapStandsOutside(rect.toFloat());
    g.reduceClipRegion(gridRegion().expanded(outside ? drumcell::focusRingSpill(theme) : 0));
    drumcell::strokeFocusRing(g, theme, rect.toFloat(), cellRadius(getStepBeats()));
}

//==============================================================================
void DrumMachineComponent::setTransportPlaying(bool playing) {
    clipLoop_->transportChanged(playing); // the song plays alone, or hands over to a Play clip pressed while it played
    if (playing_ == playing)
        return;
    playing_ = playing;
    if (playStep_ >= 0)
        requestRepaintStrip(columnStrip(playStep_));
}

void DrumMachineComponent::setPlayheadBeat(double absoluteBeat) {
    clipLoop_->follow(absoluteBeat);
    if (!std::isfinite(absoluteBeat))
        return;
    playheadBeat_ = absoluteBeat;
    const auto* c = clip();

    // The playing column: the step under the playhead, none outside the clip.
    int step = -1;
    if (c != nullptr) {
        const double rel = absoluteBeat - c->startBeat;
        const int candidate = rel < 0.0 ? -1 : cellGrid().cellOf(rel);
        step = candidate >= 0 && candidate < getStepCount() ? candidate : -1;
    }
    if (step != playStep_) {
        const int previous = playStep_;
        playStep_ = step;
        if (showsPlayhead()) {
            if (previous >= 0)
                requestRepaintStrip(columnStrip(previous));
            if (step >= 0) {
                refreshPassMarks(false); // a new pass shows from its first step
                requestRepaintStrip(columnStrip(step));
                flashSkippedSteps(previous, step);
            }
        }
    }
    if (c != nullptr)
        flushSwungFlashes(absoluteBeat - c->startBeat);
    if (host_ != nullptr)
        return; // a card marks the playing step, with no line between its ticks

    const int x =
        static_cast<int>(std::llround(std::clamp(beatToX(absoluteBeat), -kMaxLineXMagnitude, kMaxLineXMagnitude)));
    const int previousX = hasPlayheadX_ ? playheadLineX_ : x;
    if (hasPlayheadX_ && x == playheadLineX_)
        return;
    hasPlayheadX_ = true;
    playheadLineX_ = x;
    const auto strip = [this](int lineX) {
        return juce::Rectangle<int>(lineX - kPlayheadStripHalfWidth, canvasTop(), 2 * kPlayheadStripHalfWidth + 1,
                                    gridRegion().getHeight());
    };
    const auto dirty = strip(previousX).getUnion(strip(x)).getIntersection(gridRegion());
    if (!dirty.isEmpty())
        requestRepaintStrip(dirty);
}

//==============================================================================
// Swing, Humanise, Play clip and the Piano roll need a clip.
void DrumMachineComponent::syncDraftControls() {
    const bool draft = isDraft();
    const auto* stop = tabWalk_->focusedStop();
    const bool losesFocus = draft && (stop == &swingField_ || stop == &humaniseField_ || stop == &clipLoop_->button());
    swingField_.setEnabled(!draft);
    swingField_.setTooltip(draft ? juce::String(kAddAHitFirst) : look_->swingTooltip);
    humaniseField_.setEnabled(!draft);
    humaniseField_.setTooltip(draft ? juce::String(kAddAHitFirst) : look_->humaniseTooltip);
    viewSwitch_.setSegmentEnabled(1, !draft);
    clipLoop_->setUnavailable(draft ? juce::String(kAddAHitFirst) : juce::String());
    syncClipExtras();
    if (losesFocus)
        grabKeyboardFocus();
}

void DrumMachineComponent::setupDraftLook() {
    look_->swingTooltip = swingField_.getTooltip();
    look_->humaniseTooltip = humaniseField_.getTooltip();
    viewSwitch_.setDisabledSegmentTooltip(kAddAHitFirst);
    clipLoop_->onRefused = [this] { announce(kAddAHitFirst); };
    addChildComponent(look_->header);
    addChildComponent(look_->grid);
}

// Brings the header and the outline to the state the grid is in; `animate` false for a grid that just opened.
void DrumMachineComponent::presentDraft(bool animate) {
    const bool draft = isDraft();
    const bool changes = animate && draft != look_->shown;
    const juce::Rectangle<int> strip(0, 0, getWidth(), kToolbarHeight);
    if (changes)
        look_->header.capture(*this, strip); // before the name and the greying change
    const auto* c = clip();
    look_->name = c != nullptr ? c->name : juce::String();
    look_->shown = draft;
    syncDraftControls();
    if (!animate) {
        look_->outline.snapTo(draft);
        return;
    }
    look_->outline.setShown(draft);
    if (changes) {
        look_->header.toFront(false);
        look_->header.playAt(strip, FadeVisibility::kFadeInMs);
    }
}

// A dashed line round the rows while the song holds no clip for them.
void DrumMachineComponent::paintDraftOutline(juce::Graphics& g) {
    const float amount = look_->outline.value();
    if (amount <= 0.0f || slots_.empty())
        return;
    const int last = static_cast<int>(slots_.size()) - 1;
    auto area = gridRegion();
    area.setBottom(std::min(area.getBottom(), rowTop(last) + rowHeightOf(slots_[(size_t)last])));
    const auto& theme = synth::theme::themeOf(*this);
    juce::Path box, dashed;
    box.addRectangle(area.toFloat().reduced(kDraftOutlineWidth * 0.5f));
    const float dashes[] = {kDraftOutlineDash, kDraftOutlineGap};
    juce::PathStrokeType(kDraftOutlineWidth).createDashedStroke(dashed, box, dashes, 2);
    g.setColour(theme.colors.textMuted.withMultipliedAlpha(amount));
    g.fillPath(dashed);
}

} // namespace synth::ui
