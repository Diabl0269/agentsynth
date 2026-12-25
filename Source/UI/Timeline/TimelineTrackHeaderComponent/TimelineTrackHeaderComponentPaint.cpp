// TimelineTrackHeaderComponentPaint.cpp
//
// Layout and painting for TimelineTrackHeaderComponent: theme-derived colours, resized() and the
// fold-arrow/badge layout, paint(), the reorder-drag lift and paintOverChildren(). The class is
// declared in TimelineTrackHeaderComponent.h; sibling TimelineTrackHeaderComponent*.cpp files in
// this directory hold the rest of it.

#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"

#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/FolderMuteLook.h"
#include "UI/Timeline/TrackFreezeButton.h"

namespace synth::ui {

namespace {

constexpr int kSwatchWidth = 8;
constexpr int kHeightHandleThickness = 5; // the strip along the row's bottom edge
// Widened from 20 (laid out edge-to-edge, no gap): the M/S/R toggles read as one fused
// block at that width, and this row was the worst offender in the timeline-panel button-size
// sweep. Paired with kToggleGap below rather than just grown, so the buttons are also visually
// separable now.
constexpr int kToggleWidth = 24;
// Inter-toggle gap, applied only BETWEEN adjacent M/S/R buttons (never before the first or after
// the last) — see TimelineTrackHeaderComponent::resized(). Growing kToggleWidth alone would have
// left them still touching.
constexpr int kToggleGap = 4;
constexpr int kRowPadding = 3;
// The name keeps the design system's space unit (6 px) off the mute button it sits beside.
constexpr int kNameGap = 6;
constexpr int kNameTopInset = 2; // evens out what the gap under the name takes
// What the row's content leaves at the bottom so one pixel stays free above the resize strip.
constexpr int kHeightHandleClearance = kHeightHandleThickness + 1 - kRowPadding;
// Narrowed from 34 now that the badge draws a themed icon rather than "MIDI"/"AUD"/"AUTO" text —
// the icon needs far less width than the longest label did, and the freed space goes to the name.
constexpr int kKindBadgeWidth = 20;
constexpr float kKindBadgeIconSize = 14.0f;
constexpr int kLaneBadgeHeight = 14;

// The width a row inside a folder keeps for its name before its kind badge may take any: indenting a row in a narrow
// column gives up the badge, not the name.
constexpr int kIndentedNameWidth = 44;

// The badge's slot in what is left of the name row; it closes and opens by degrees, so nothing jumps as the row slides
// in or the column is resized. A row at the top level always has it.
int badgeWidthIn(int rowWidth, bool indented) {
    return indented ? juce::jlimit(0, kKindBadgeWidth, rowWidth - kIndentedNameWidth) : kKindBadgeWidth;
}

// How much of the badge shows in a slot `width` px wide: gone by the time it is half closed.
float badgeAlphaIn(int width) {
    return juce::jlimit(0.0f, 1.0f, 2.0f * static_cast<float>(width) / static_cast<float>(kKindBadgeWidth) - 1.0f);
}

// The theme's colours the header paints with.
struct HeaderColours {
    juce::Colour surface;
    juce::Colour surfaceHi;
    juce::Colour border;
    juce::Colour text;
    juce::Colour textMuted;
    juce::Colour warning;
    juce::Colour accent;
    juce::Colour bg0;
    juce::Colour muteOn;
    juce::Colour soloOn;
    juce::Colour armOn;
};

// A folder: a tab on a body, in the muted ink the kind badges use.
void paintFolderGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink) {
    const auto box = juce::Rectangle<float>(14.0f, 10.0f).withCentre(area.getCentre());
    juce::Path path;
    path.startNewSubPath(box.getX(), box.getY() + 1.5f);
    path.lineTo(box.getX(), box.getBottom());
    path.lineTo(box.getRight(), box.getBottom());
    path.lineTo(box.getRight(), box.getY() + 2.5f);
    path.lineTo(box.getX() + 6.0f, box.getY() + 2.5f);
    path.lineTo(box.getX() + 4.5f, box.getY());
    path.lineTo(box.getX() + 1.5f, box.getY());
    path.closeSubPath();
    g.setColour(ink.withAlpha(0.25f));
    g.fillPath(path);
    g.setColour(ink.withAlpha(0.8f));
    g.strokePath(path, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved));
}

void paintKindBadge(juce::Graphics& g, const juce::Component& header, juce::Rectangle<int> slot, synth::TrackKind kind,
                    juce::Colour ink) {
    const auto badge = slot.reduced(1, 3).toFloat();
    g.setColour(ink.withAlpha(0.15f));
    g.fillRoundedRectangle(badge, 3.0f);
    g.setColour(ink.withAlpha(0.6f));
    g.drawRoundedRectangle(badge, 3.0f, 1.0f);

    const auto* laf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&header.getLookAndFeel());
    if (const auto* icon = laf != nullptr ? laf->peekIcon(detail::kindBadgeIcon(kind)) : nullptr) {
        const auto area = juce::Rectangle<float>(kKindBadgeIconSize, kKindBadgeIconSize).withCentre(badge.getCentre());
        icon->drawWithin(g, area, juce::RectanglePlacement::centred, 1.0f);
        return;
    }
    g.setColour(ink);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), laf != nullptr ? laf->getTheme().type.micro : 8.5f,
                         juce::Font::plain));
    g.drawText(detail::kindBadgeText(kind), slot, juce::Justification::centred, false);
}

HeaderColours coloursFor(const juce::Component& component) {
    const auto& c = synth::theme::themeOf(component).colors;
    HeaderColours result;
    result.surface = c.surface;
    result.surfaceHi = c.surfaceHi;
    result.border = c.border;
    result.text = c.textPrimary;
    result.textMuted = c.textMuted;
    result.warning = c.warning;
    result.accent = c.accent;
    result.bg0 = c.bg0;
    result.muteOn = c.trackMuteOn;
    result.soloOn = c.trackSoloOn;
    result.armOn = c.trackArmOn;
    return result;
}

} // namespace

//==============================================================================
// Every colour this component bakes via setColour rather than reading live in paint(): the
// binding chip's warning/normal treatment (moved here unchanged from refreshFromDoc(), which
// used to be the ONLY place that applied it — hence the theme-switch bug this fixes) plus the
// M/S/R buttons' active-state colours. `chipWarning_` and the chip's visibility are DOC state, so
// this only ever re-applies colours for whatever state refreshFromDoc() last computed; it never
// recomputes which state that is.
void TimelineTrackHeaderComponent::applyThemeDerivedColours() {
    const auto colours = coloursFor(*this);

    bindingChip_.setColour(juce::TextButton::buttonColourId, chipWarning_ ? colours.warning : colours.surface);
    bindingChip_.setColour(juce::TextButton::textColourOffId, chipWarning_ ? colours.surface : colours.text);

    // Active-state fill for each of M/S/R, with a dark contrasting label so the button text still
    // reads once the fill turns bright orange/yellow/red — the same buttonOnColourId/bg0 pairing
    // AppLookAndFeel's own defaults use for the accent-coloured "on" state everywhere else.
    muteButton_.setColour(juce::TextButton::buttonOnColourId, colours.muteOn); // the ringed M's ink too
    muteButton_.setColour(juce::TextButton::textColourOnId, colours.bg0);
    soloButton_.setColour(juce::TextButton::buttonOnColourId, colours.soloOn);
    soloButton_.setColour(juce::TextButton::textColourOnId, colours.bg0);
    armButton_.setColour(juce::TextButton::buttonOnColourId, colours.armOn);
    armButton_.setColour(juce::TextButton::textColourOnId, colours.bg0);
}

void TimelineTrackHeaderComponent::lookAndFeelChanged() { applyThemeDerivedColours(); }

//==============================================================================
void TimelineTrackHeaderComponent::resized() {
    if (isFolderHeader()) {
        layoutFolderRow();
        return;
    }
    if (isSectionHeader()) { // one short row: arrow, "Patch", count badge
        auto row = getLocalBounds().reduced(kRowPadding, 0).withTrimmedLeft(kRowPadding);
        layoutFoldArrowAndBadges(row);
        nameLabel_.setBounds(row);
        heightHandle_.setVisible(false); // a fixed section row, not a clip row to resize
        return;
    }
    heightHandle_.setVisible(true);
    heightHandle_.setBounds(getLocalBounds().removeFromBottom(kHeightHandleThickness));
    heightHandle_.toFront(false);
    auto bounds = getLocalBounds().reduced(kRowPadding);

    colourSwatch_.setBounds(bounds.removeFromLeft(kSwatchWidth).withTrimmedBottom(kHeightHandleClearance));
    bounds.removeFromLeft(kRowPadding);

    // Top row: (fold arrow) + kind badge + (folded lane badge) + name, then Monitor/R/S/M right to left.
    // Bottom row: the binding chip, full width.
    auto topRow = bounds.removeFromTop(bounds.getHeight() / 2);
    // The Monitor slot is kept on every row (empty off an audio track) so M/S/R line up down the column.
    monitorButton_.setBounds(topRow.removeFromRight(kToggleWidth));
    topRow.removeFromRight(kToggleGap);
    armButton_.setBounds(topRow.removeFromRight(kToggleWidth));
    topRow.removeFromRight(kToggleGap);
    soloButton_.setBounds(topRow.removeFromRight(kToggleWidth));
    topRow.removeFromRight(kToggleGap);
    muteButton_.setBounds(topRow.removeFromRight(kToggleWidth));
    topRow.removeFromRight(kNameGap);
    if (pluginOffBadge_ != nullptr)
        detail::layoutPluginOffBadge(*pluginOffBadge_, topRow, kNameGap);

    layoutFoldArrowAndBadges(topRow);
    // The name ends the design system's space unit above the binding chip under it (the chip's row starts 1 px below
    // this one), which is the gap its caption pairing measures.
    nameLabel_.setBounds(topRow.withTrimmedTop(kNameTopInset).withTrimmedBottom(kNameGap - 1));

    // Bottom row: the binding chip, sharing with the channel chip when one is showing.
    auto bottomRow = bounds.withTrimmedTop(1).withTrimmedBottom(kHeightHandleClearance);
    const auto showSlot = bottomRow.removeFromRight(TrackShowModuleButton::kSize);
    showModuleButton_.setBounds(showSlot.withSizeKeepingCentre(
        TrackShowModuleButton::kSize, juce::jmin(TrackShowModuleButton::kSize, showSlot.getHeight())));
    bottomRow.removeFromRight(kRowPadding);
    if (freezeButton_->isVisible()) { // Midi and Audio tracks: the Freeze chip sits beside Show module
        freezeButton_->setBounds(
            bottomRow.removeFromRight(TrackShowModuleButton::kSize)
                .withSizeKeepingCentre(TrackShowModuleButton::kSize,
                                       juce::jmin(TrackShowModuleButton::kSize, bottomRow.getHeight())));
        bottomRow.removeFromRight(kRowPadding);
    }
    detail::layoutTakesButton(takesButton_.get(), bottomRow, kRowPadding); // an audio track with takes: left of Freeze
    if (const float p = drumButtonFade_.progress(); p > 0.0f) {            // the Drum Kit track's Drum machine button
        const int width = juce::roundToInt(static_cast<float>(TrackShowModuleButton::kSize) * p);
        drumButton_.setBounds(bottomRow.removeFromRight(width).withSizeKeepingCentre(
            width, juce::jmin(TrackShowModuleButton::kSize, bottomRow.getHeight())));
        bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(kRowPadding) * p));
    }
    if (const float p = channelChipFade_.progress(); p > 0.0f) { // the chip's share grows and shrinks with its fade
        channelChip_.setBounds(
            bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(bottomRow.getWidth() / 2) * p)));
        bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(kRowPadding) * p));
    }
    if (const float p = voiceToggleFade_.progress(); p > 0.0f) { // the voice toggle sits left of the channel chip
        const int width = juce::roundToInt(static_cast<float>(TrackShowModuleButton::kSize) * p);
        voiceToggle_.setBounds(bottomRow.removeFromRight(width).withSizeKeepingCentre(
            width, juce::jmin(TrackShowModuleButton::kSize, bottomRow.getHeight())));
        bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(kRowPadding) * p));
    }
    bindingChip_.setBounds(bottomRow);
    layoutActivityDot();
}

// A folder row is one short line: swatch, chevron, folder glyph, name, then S and M at the right edge.
void TimelineTrackHeaderComponent::layoutFolderRow() {
    heightHandle_.setVisible(false); // a fixed row, not a clip row to resize
    auto bounds = getLocalBounds().reduced(kRowPadding);
    colourSwatch_.setBounds(bounds.removeFromLeft(kSwatchWidth));
    bounds.removeFromLeft(kRowPadding);
    muteButton_.setBounds(bounds.removeFromRight(kToggleWidth));
    bounds.removeFromRight(kToggleGap);
    soloButton_.setBounds(bounds.removeFromRight(kToggleWidth));
    bounds.removeFromRight(kNameGap);
    foldArrow_.setBounds(
        bounds.removeFromLeft(TrackFoldArrow::kSize)
            .withSizeKeepingCentre(TrackFoldArrow::kSize, juce::jmin(TrackFoldArrow::kSize, bounds.getHeight())));
    kindBadgeBounds_ = bounds.removeFromLeft(badgeWidthIn(bounds.getWidth(), getX() > 0));
    laneBadgeBounds_ = {};
    nameLabel_.setBounds(bounds);
}

// The arrow leads the name row so it lines up with the lane rows indented beneath it. Only the
// section header draws a lane-count badge: a track row's header column is too narrow to fit one
// beside the name, so a folded track's arrow says the count in its name and tooltip instead.
void TimelineTrackHeaderComponent::layoutFoldArrowAndBadges(juce::Rectangle<int>& row) {
    const auto* t = track();
    const int laneCount = t != nullptr ? shownLaneCount() : 0;
    if (const float p = foldArrowFade_.progress(); p > 0.0f) // the arrow's slot opens and closes with its fade
        foldArrow_.setBounds(
            row.removeFromLeft(juce::roundToInt(static_cast<float>(TrackFoldArrow::kSize) * p))
                .withSizeKeepingCentre(TrackFoldArrow::kSize, juce::jmin(TrackFoldArrow::kSize, row.getHeight())));
    kindBadgeBounds_ =
        isSectionHeader() ? juce::Rectangle<int>() : row.removeFromLeft(badgeWidthIn(row.getWidth(), getX() > 0));
    laneBadgeBounds_ = {};
    if (laneCount > 0 && isSectionHeader()) {
        const int width = countBadgeWidth(patchCountText(patchVoiceCount_, laneCount));
        laneBadgeBounds_ = row.removeFromRight(width).withSizeKeepingCentre(width, kLaneBadgeHeight);
    }
}

void TimelineTrackHeaderComponent::paint(juce::Graphics& g) {
    const auto colours = coloursFor(*this);

    if (isSectionHeader()) {
        g.fillAll(colours.surfaceHi);
        g.setColour(colours.border);
        g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
        if (const auto* t = track())
            paintCountBadge(g, laneBadgeBounds_, patchCountText(patchVoiceCount_, shownLaneCount()), *this);
        return;
    }

    g.fillAll(isFolderHeader() ? colours.surfaceHi : colours.surface);
    if (selected_) {
        g.setColour(colours.accent.withAlpha(0.16f));
        g.fillRect(getLocalBounds());
    }

    // Tinted left edge in the track's colour — the row's identity at a glance, even when the
    // swatch button itself is under the cursor.
    g.setColour(getDrawnColour().withMultipliedAlpha(0.35f));
    g.fillRect(0, 0, 3, getHeight());

    g.setColour(colours.border);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());

    // Track-kind badge: a themed glyph right of the swatch, before the name. Fixed per TrackKind
    // (see kindBadgeIcon above) — this is identity chrome, not a control. Falls back to the old
    // text pill when there's no themed LnF (headless) or the icon asset is absent, so a headless
    // build/test still gets a legible badge.
    const auto* t = track();
    const float badgeAlpha = badgeAlphaIn(kindBadgeBounds_.getWidth());
    if (t != nullptr && badgeAlpha > 0.0f) {
        if (badgeAlpha < 1.0f)
            g.beginTransparencyLayer(badgeAlpha);
        if (isFolderHeader()) // its own glyph, no kind badge: a folder is not a kind of source
            paintFolderGlyph(g, kindBadgeBounds_.toFloat().reduced(2.0f, 0.0f), colours.textMuted);
        else
            paintKindBadge(g, *this, kindBadgeBounds_, t->kind, colours.textMuted);
        if (badgeAlpha < 1.0f)
            g.endTransparencyLayer();
    }
    if (t != nullptr && !isFolderHeader())
        paintLaneCountBadge(g, laneBadgeBounds_, shownLaneCount(), *this);
}

// 0..1 strength of the lifted look (a light wash and an accent border) while the row is being
// reorder-dragged; a no-op when unchanged.
void TimelineTrackHeaderComponent::setLift(float lift) {
    if (lift == lift_)
        return;
    lift_ = lift;
    repaint();
}

void TimelineTrackHeaderComponent::paintOverChildren(juce::Graphics& g) {
    if (lift_ > 0.0f) {
        const auto accent = synth::theme::themeOf(*this).colors.accent;
        g.setColour(juce::Colours::white.withAlpha(0.05f * lift_));
        g.fillRect(getLocalBounds());
        g.setColour(accent.withMultipliedAlpha(lift_));
        g.drawRect(getLocalBounds(), 1);
    }
    // Reuses the region-root outline verbatim (same colour/alpha/thickness) rather than a
    // bespoke treatment — a track header row is now a real focusable leaf exactly the way a region
    // root is, just nested one level deeper (see docs/timeline/tracks.md#focus-outline).
    // It marks one row, not a panel, so unlike a region root's it goes with the rings after a mouse press.
    if (focusMarksShown() || regionOutlinesShownForTest())
        synth::ui::paintFocusRegionOutline(*this, g);
}

} // namespace synth::ui
