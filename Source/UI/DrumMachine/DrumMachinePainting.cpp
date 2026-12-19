// DrumMachineComponent: painting and the local playhead. The toolbar's controls are child components; this unit
// draws the clip name, the cells and the playhead line. Only the cells in view are visited, and a playhead move
// repaints just the old and new column strips and the line, so a stopped transport costs nothing.

#include "DrumCellBorder.h"
#include "DrumMachineComponent.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/HearNotes.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kSwitchWidth = 184;
constexpr int kPlayClipSlotWidth = 72;
constexpr int kDrumHearNotesWidth = 24;
constexpr int kStepsComboWidth = 56;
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
constexpr float kAccentTickHeight = 2.0f;
constexpr float kChanceFillAlpha = 0.5f;
constexpr int kDenseStepPx = 3;
constexpr float kPlayheadLineWidth = TimelinePlayheadOverlay::kLineWidth;
constexpr int kPlayheadStripHalfWidth = TimelinePlayheadOverlay::kStripHalfWidth;
constexpr double kMaxLineXMagnitude = 1.0e6;
constexpr const char* kStepsCaption = "Steps per bar";
constexpr const char* kShortStepsCaption = "Steps"; // the dropdown's title and tooltip still say it in full

// The font the toolbar captions are drawn in; their rects are measured with it so no caption touches its field at any
// type size.
juce::Font captionFont(const synth::theme::Theme& theme) {
    return juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain);
}

// A caption's rect: its words, then the design system's caption gap up to the control (focus rings paint inside a
// control's bounds, so its bounds edge is its visible edge).
int captionWidth(const synth::theme::Theme& theme, const juce::String& text) {
    return juce::GlyphArrangement::getStringWidthInt(captionFont(theme), text) + theme.metrics.captionGap;
}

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
const char* DrumMachineComponent::stepsCaption() const {
    return shortStepsCaption_ ? kShortStepsCaption : kStepsCaption;
}

int DrumMachineComponent::swingFieldWidth() const { return swingField_.getIdealWidth(kSwingFieldHeight); }

int DrumMachineComponent::humaniseFieldWidth() const { return humaniseField_.getIdealWidth(kSwingFieldHeight); }

void DrumMachineComponent::layoutToolbar() {
    auto header = getLocalBounds().removeFromTop(kToolbarHeight).reduced(kToolbarPad, 1);
    const auto& theme = synth::theme::themeOf(*this);
    const int fullStepsCaptionW = captionWidth(theme, kStepsCaption);
    const int swingCaptionW = captionWidth(theme, "Swing");
    const int humaniseCaptionW = captionWidth(theme, "Humanise");
    const int showAllWidth = theme::AppLookAndFeel::togglePillWidth(showAllButton_.getButtonText());
    // A header without room for every group at its full gap shortens the first caption before anything else gives
    // way. The caption font is the platform's own where no theme face resolves, so its width differs by system.
    const int fullHeader = header.getWidth() - kClipsBackSlotWidth - kSwitchWidth - kPlayClipSlotWidth -
                           kDrumHearNotesWidth - showAllWidth - 5 * kToolbarPad;
    shortStepsCaption_ = fullHeader < fullStepsCaptionW + kStepsComboWidth + swingCaptionW + swingFieldWidth() +
                                          humaniseCaptionW + humaniseFieldWidth() + 4 * theme.metrics.spacingUnit +
                                          kToolbarPad + kLastButtonMinWidth;
    const int stepsCaptionW = shortStepsCaption_ ? captionWidth(theme, kShortStepsCaption) : fullStepsCaptionW;
    // What the three groups and the Ideas button need with a given gap; the name's share (which gives way first)
    // and the four buttons' pads come off the header before them.
    // A header too narrow for every group with the whole Clips chip keeps the chip's triangle alone; one still too
    // narrow (wider system fonts) takes the chip's remaining room from Play clip, so no field is lost to the chip.
    const int groupsNeeded = stepsCaptionW + kStepsComboWidth + swingCaptionW + swingFieldWidth() + humaniseCaptionW +
                             humaniseFieldWidth() + 3 * kToolbarPad + kLastButtonMinWidth;
    const int fixedWidth = kSwitchWidth + kPlayClipSlotWidth + kDrumHearNotesWidth + showAllWidth + 5 * kToolbarPad;
    const bool compactBack = header.getWidth() - kClipsBackSlotWidth - fixedWidth < groupsNeeded;
    const int backSlot = compactBack ? kClipsBackCompactSlotWidth : kClipsBackSlotWidth;
    const bool tight = header.getWidth() - backSlot - fixedWidth < groupsNeeded;
    const int playWidth = kPlayClipSlotWidth - (tight ? kClipsBackCompactSlotWidth - 2 * kToolbarPad : 0);
    const int beforeGroups = backSlot + kSwitchWidth + playWidth + kDrumHearNotesWidth + showAllWidth + 5 * kToolbarPad;
    const int gap = groupGap(theme, [&](int g) {
        return header.getWidth() - beforeGroups >= stepsCaptionW + kStepsComboWidth + swingCaptionW +
                                                       swingFieldWidth() + humaniseCaptionW + humaniseFieldWidth() +
                                                       2 * g + kToolbarPad + kLastButtonMinWidth;
    });
    const int nameWidth =
        std::max(0, header.getWidth() - backSlot - kSwitchWidth - playWidth - kDrumHearNotesWidth - showAllWidth -
                        kStepsComboWidth - stepsCaptionW - swingCaptionW - swingFieldWidth() - humaniseCaptionW -
                        humaniseFieldWidth() - kIdeasWidth - 11 * kToolbarPad - 2 * (gap - kToolbarPad));
    backButton_.setBounds(clipsBackChipBounds(kToolbarHeight, backSlot));
    header.removeFromLeft(backSlot - (compactBack ? kToolbarPad : 0)); // the name starts where the piano roll's does
    nameBounds_ = header.removeFromLeft(std::min(nameWidth, 220));
    if (!nameBounds_.isEmpty())
        header.removeFromLeft(kToolbarPad);
    viewSwitch_.setBounds(header.removeFromLeft(kSwitchWidth));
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
    // group (and the ones after it) with no bounds, so its parts never overlap the next group's.
    bool room = true;
    const auto takes = [&](int width) {
        room = room && header.getWidth() >= width;
        return room;
    };
    const juce::Rectangle<int> none;
    stepsCaptionBounds_ = swingCaptionBounds_ = humaniseCaptionBounds_ = none;
    if (takes(stepsCaptionW + kStepsComboWidth)) {
        stepsCaptionBounds_ = header.removeFromLeft(stepsCaptionW);
        stepsCombo_.setBounds(header.removeFromLeft(kStepsComboWidth));
        header.removeFromLeft(gap);
    } else {
        stepsCombo_.setBounds(none);
    }
    if (takes(swingCaptionW + swingFieldWidth())) {
        swingCaptionBounds_ = header.removeFromLeft(swingCaptionW);
        swingField_.setBounds(
            header.removeFromLeft(swingFieldWidth()).withSizeKeepingCentre(swingFieldWidth(), kSwingFieldHeight));
        header.removeFromLeft(gap);
    } else {
        swingField_.setBounds(none);
    }
    if (takes(humaniseCaptionW + humaniseFieldWidth())) {
        humaniseCaptionBounds_ = header.removeFromLeft(humaniseCaptionW);
        humaniseField_.setBounds(
            header.removeFromLeft(humaniseFieldWidth()).withSizeKeepingCentre(humaniseFieldWidth(), kSwingFieldHeight));
        header.removeFromLeft(kToolbarPad);
    } else {
        humaniseField_.setBounds(none);
    }
    // The last button may be squeezed to a square before it gives way.
    ideasButton_.setBounds(takes(kLastButtonMinWidth) ? header.removeFromLeft(kIdeasWidth) : none);
}

std::vector<DrumMachineComponent::HeaderCaptionForTest> DrumMachineComponent::headerCaptionsForTest() const {
    const auto& theme = synth::theme::themeOf(*this);
    std::vector<HeaderCaptionForTest> out;
    for (const auto& [text, rect] : {std::pair<const char*, juce::Rectangle<int>>{stepsCaption(), stepsCaptionBounds_},
                                     {"Swing", swingCaptionBounds_},
                                     {"Humanise", humaniseCaptionBounds_}}) {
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
    layoutToolbar();
    layoutBottom();
    layoutRows();
}

void DrumMachineComponent::paintToolbar(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.surface);
    g.fillRect(0, 0, getWidth(), kToolbarHeight);
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(kToolbarHeight - 1, 0.0f, static_cast<float>(getWidth()));
    const auto* c = clip();
    const int nameLeft = clipEditorNameLeft(backButton_.getBounds());
    paintClipEditorName(g, theme,
                        {nameLeft, nameBounds_.getY(), nameBounds_.getRight() - nameLeft, nameBounds_.getHeight()},
                        c != nullptr ? c->name : juce::String());
    g.setFont(captionFont(theme));
    g.setColour(theme.colors.textMuted);
    // Right-justified inside the rect minus the gap, so the text ends one caption gap short of its control.
    g.drawText(stepsCaption(), stepsCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
    g.drawText("Swing", swingCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
    g.drawText("Humanise", humaniseCaptionBounds_.withTrimmedRight(theme.metrics.captionGap),
               juce::Justification::centredRight, true);
}

// "for Kick" beside the lane chips: the row the lanes edit.
void DrumMachineComponent::paintLaneCaption(juce::Graphics& g) {
    if (forBounds_.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.setColour(theme.colors.textMuted);
    g.drawText("for " + drumLaneForPitch(selectedPitch_).name, forBounds_, juce::Justification::centredLeft, true);
}

//==============================================================================
void DrumMachineComponent::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg1);
    paintToolbar(g);
    paintLaneCaption(g);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(gridRegion());
        paintCells(g);
        paintRowEdges(g);
        paintPlayhead(g);
    }
}

// A dense grid (a step under a few pixels wide) draws plain rectangles: rounded corners and insets would eat the cell.
void DrumMachineComponent::paintCells(juce::Graphics& g) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const auto clipBounds = g.getClipBounds();
    const double stepLen = getStepBeats();
    const int steps = getStepCount();
    const int first = std::max(0, static_cast<int>(std::floor((xToBeat(clipBounds.getX()) - c->startBeat) / stepLen)));
    const int last =
        std::min(steps - 1, static_cast<int>(std::floor((xToBeat(clipBounds.getRight()) - c->startBeat) / stepLen)));
    const bool dense = stepLen * view_.pixelsPerBeat < kDenseStepPx;
    for (int row = 0; row < static_cast<int>(slots_.size()); ++row) {
        const int top = rowTop(row);
        const int height = rowHeightOf(slots_[(size_t)row]);
        if (height <= 0 || top + height < clipBounds.getY() || top > clipBounds.getBottom())
            continue;
        for (int step = first; step <= last; ++step)
            paintCell(g, slots_[(size_t)row], row, step, cellBounds(row, step), dense);
        paintLeavingHits(g, slots_[(size_t)row], row, dense);
    }
}

// What the pieces of one cell's painting share.
struct DrumMachineComponent::CellPaint {
    drumgrid::CellKey key = 0;
    drumgrid::CellKey hitKey = 0; ///< the cell whose hit is drawn: this one, or for a ghost the cell it repeats
    int step = 0;
    bool ghost = false;
    float leaving = -1.0f; ///< 0..1 progress of a previous-grid hit shrinking out; -1 for a cell of this grid
    int pitch = 0;
    juce::Rectangle<float> area;
    float radius = 0.0f;
    float rowAlpha = 1.0f;
    bool dense = false;
};

void DrumMachineComponent::paintCell(juce::Graphics& g, const LaneSlot& slot, int row, int step,
                                     juce::Rectangle<int> rect, bool dense) {
    if (rect.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const int pitch = slot.lane.pitch;
    CellPaint cell;
    cell.key = drumgrid::cellKey(pitch, step);
    const int source = ghostSourceStep(row, step);
    cell.ghost = source >= 0;
    cell.hitKey = cell.ghost ? drumgrid::cellKey(pitch, source) : cell.key;
    cell.step = step;
    cell.pitch = pitch;
    cell.area = rect.toFloat();
    cell.radius = dense ? 0.0f : theme.metrics.cornerRadiusSmall;
    cell.rowAlpha = slot.reveal * (rowSilenced(pitch) ? kSilencedAlpha : 1.0f);
    cell.dense = dense;
    paintCellBase(g, cell, step);

    // A leaving hit is drawn from the velocity its motion remembers, since the cell no longer holds it.
    int velocity = getCellVelocity(row, step);
    const auto motion = hitMotions_.find(cell.key);
    if (cell.ghost) {
        const auto repeated = cells_.find(cell.hitKey);
        velocity = repeated == cells_.end() ? 0 : repeated->second.velocity;
    } else if (velocity == 0 && motion != hitMotions_.end() && !motion->second.growing) {
        velocity = motion->second.velocity;
    }
    if (velocity > 0) {
        paintCellHit(g, slot, cell, velocity);
    } else {
        g.setColour(theme.colors.border.withMultipliedAlpha(cell.rowAlpha * kRestingAlpha));
        if (!dense)
            drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kRestingBorderWidth);
    }
    if (gesture_.kind == Gesture::Kind::Stroke && gesture_.strokeKeys.count(cell.key) > 0)
        paintStrokeOutline(g, cell.area, cell.radius);
    // A cell a pattern change just touched keeps an outline in the theme's change colour that fades out. A line in the
    // canvas colour inside it parts it from a hit's lane colour, which no single outline colour contrasts with
    // everywhere; it leaves a gap for an accented hit's tick.
    if (const float amount = changedAmount(cell.key); amount > 0.0f) {
        if (!cell.dense) {
            juce::Graphics::ScopedSaveState state(g);
            if (velocity > 0 && drawnHit(cell.hitKey, velocity).y > 0.0f)
                g.excludeClipRegion(
                    rect.withHeight(static_cast<int>(drumcell::kChangeOutlineWidth * 2.0f))); // the tick's band
            g.setColour(theme.colors.bg1.withMultipliedAlpha(amount));
            drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kChangeOutlineWidth,
                                   drumcell::kChangeOutlineWidth); // covers 1.5..3 px in
        }
        g.setColour(theme.colors.changeOutline.withMultipliedAlpha(amount));
        drumcell::strokeBorder(g, cell.area, cell.radius, drumcell::kChangeOutlineWidth); // covers 0..1.5 px in
    }
}

// The hits of the previous grid, still shrinking out at their old places after the resolution changed.
void DrumMachineComponent::paintLeavingHits(juce::Graphics& g, const LaneSlot& slot, int row, bool dense) {
    const auto& theme = synth::theme::themeOf(*this);
    for (const auto& hit : leavingHits_) {
        if (hit.pitch != slot.lane.pitch)
            continue;
        CellPaint cell;
        cell.key = cell.hitKey = -1; // no cell of the current grid: no motion, mark or flash is looked up for it
        cell.pitch = hit.pitch;
        cell.area = cellRectForSpan(row, hit.startBeat, hit.lengthBeats).toFloat();
        cell.radius = dense ? 0.0f : theme.metrics.cornerRadiusSmall;
        cell.rowAlpha = slot.reveal * (rowSilenced(hit.pitch) ? kSilencedAlpha : 1.0f);
        cell.dense = dense;
        cell.leaving = leavingProgress(hit);
        if (!cell.area.isEmpty())
            paintCellHit(g, slot, cell, hit.velocity);
    }
}

// The empty cell: its surface, the shaded beat group and the playing column's tint.
void DrumMachineComponent::paintCellBase(juce::Graphics& g, const CellPaint& cell, int step) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    // Every other beat group is shaded like the step sequencer's every other group of four, so the pulse stays
    // readable; steps per beat is a whole number for every choice.
    const double stepsPerBeat = static_cast<double>(stepsPerBar()) / std::max(1.0, beatsPerBar());
    const int group = static_cast<int>(std::floor(static_cast<double>(step) / std::max(1.0, stepsPerBeat)));
    g.setColour(colors.surface.withMultipliedAlpha(cell.rowAlpha));
    g.fillRoundedRectangle(cell.area, cell.radius);
    if (group % 2 == 1) {
        g.setColour(colors.textPrimary.withAlpha(kBeatGroupShadeAlpha * cell.rowAlpha));
        g.fillRoundedRectangle(cell.area, cell.radius);
    }
    if (showsPlayhead() && step == playStep_) {
        g.setColour(colors.accent.withAlpha(kPlayColumnAlpha * cell.rowAlpha));
        g.fillRoundedRectangle(cell.area, cell.radius);
    }
}

// A hit: the fill to its velocity (dimmer when it only plays some of the time), the accent tick, its marks and the
// flash, all in the hit's grow-in or shrink-out motion.
void DrumMachineComponent::paintCellHit(juce::Graphics& g, const LaneSlot& slot, const CellPaint& cell, int velocity) {
    const auto& area = cell.area;
    // Under the changed outline the fill pulls in so its soft edge hides beneath the outline's stroke.
    const float inset = drumcell::changeFillInset(changedAmount(cell.key));
    const auto fillArea = area.reduced(inset);
    const float fillRadius = std::max(0.0f, cell.radius - inset);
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
    const bool noteMuted = present && found->second.muted;
    const auto marks = present ? describeCellMarks(found->second, getRowSwing(cell.pitch), cell.step) : DrumCellMarks{};
    // An undo or redo that changed the velocity eases the fill's height and the tick's strength (Reduce Motion: a
    // fade).
    const auto drawn = drawnHit(cell.hitKey, velocity);
    const float alpha =
        cell.rowAlpha * motionAlpha * velocityTween_.alphaFor(cell.hitKey) * (noteMuted ? kMutedHitAlpha : 1.0f);
    const float fillHeight = std::max(1.0f, fillArea.getHeight() * drawn.x / 127.0f);
    const auto fill = fillArea.withTop(fillArea.getBottom() - fillHeight);
    const auto centre = area.getCentre();
    const auto scaled = juce::AffineTransform::scale(scale, scale, centre.x, centre.y);
    juce::Path body;
    body.addRoundedRectangle(fillArea.getX(), fillArea.getY(), fillArea.getWidth(), fillArea.getHeight(), fillRadius);
    body.applyTransform(scaled);
    juce::Path fillPath;
    fillPath.addRoundedRectangle(fill.getX(), fill.getY(), fill.getWidth(), fill.getHeight(), fillRadius);
    fillPath.applyTransform(scaled);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(body.getBounds().getSmallestIntegerContainer());
        g.setColour(slot.lane.colour.withMultipliedAlpha(alpha * (marks.dimmed ? kChanceFillAlpha : 1.0f)));
        g.fillPath(fillPath);
        if (drawn.y > 0.0f && !cell.dense) {
            // The tick spans the hit's whole width from its top edge, clipped to the hit's rounded shape (the same
            // shape the fill and the changed outline use), so no lane colour shows above or beside it.
            juce::Graphics::ScopedSaveState tickState(g);
            g.reduceClipRegion(body);
            g.setColour(juce::Colours::white.withMultipliedAlpha(alpha * drawn.y));
            g.fillRect(juce::Rectangle<float>(fillArea.getX(), fillArea.getY(), fillArea.getWidth(), kAccentTickHeight)
                           .transformedBy(scaled));
        }
    }
    {
        // The marks move with the hit and may sit just outside its body (an early tick), so they are not clipped to it.
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(scaled);
        paintCellMarks(g, area, marks, alpha, cell.dense);
    }
    const float flash = flashAmount(cell.key);
    if (flash > 0.0f) {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(body.getBounds().getSmallestIntegerContainer());
        g.setColour(juce::Colours::white.withAlpha(kFlashAlpha * flash * alpha));
        g.fillPath(fillPath);
    }
}

//==============================================================================
void DrumMachineComponent::paintPlayhead(juce::Graphics& g) {
    if (hasPlayheadX_)
        clipLoop_->paintPlayhead(g, gridRegion(), kPlayheadLineWidth, synth::theme::themeOf(*this).colors.accent,
                                 playheadLineX_, [this](double beat) { return beatToX(beat); });
}

void DrumMachineComponent::paintOverChildren(juce::Graphics& g) {
    if (!showsFocusRing(*this) || !clipId_.isValid() || slots_.empty())
        return;
    const auto rect = cellBounds(focus_.row, focus_.step);
    if (rect.isEmpty() || !gridRegion().intersects(rect))
        return;
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(gridRegion());
    const auto& theme = synth::theme::themeOf(*this);
    const bool dense = getStepBeats() * view_.pixelsPerBeat < kDenseStepPx; // the cells are square then
    drumcell::strokeFocusRing(g, theme, rect.toFloat(), dense ? 0.0f : theme.metrics.cornerRadiusSmall);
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
        const int candidate = rel < 0.0 ? -1 : drumgrid::cellOf(rel, getStepBeats());
        step = candidate >= 0 && candidate < getStepCount() ? candidate : -1;
    }
    if (step != playStep_) {
        const int previous = playStep_;
        playStep_ = step;
        if (showsPlayhead()) {
            if (previous >= 0)
                requestRepaintStrip(columnStrip(previous));
            if (step >= 0) {
                requestRepaintStrip(columnStrip(step));
                flashSkippedSteps(previous, step);
            }
        }
    }
    if (c != nullptr)
        flushSwungFlashes(absoluteBeat - c->startBeat);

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

} // namespace synth::ui
