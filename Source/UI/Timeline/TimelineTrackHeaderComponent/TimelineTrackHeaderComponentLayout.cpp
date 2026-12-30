// Concern: where a track header row's parts go. A tall row has two rows (name and M/S/R/Monitor over the bottom-row
// controls); a short one has a single row (docs/timeline/tracks.md#short-rows-use-one-row), and the two are blended
// while the layout fades from one to the other. A folder row is one line of its own.
#include "TimelineTrackHeaderCompact.h"
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"

#include "UI/Mixer/MixerHeader/PluginOffBadge.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackTakesButton.h"

#include <algorithm>

namespace synth::ui {

namespace {

using detail::kKindBadgeWidth;

constexpr int kSwatchWidth = 8;
constexpr int kHeightHandleThickness = 5; // the strip along the row's bottom edge
constexpr int kRowPadding = 4;
// The name keeps the design system's space unit (6 px) off the mute button it sits beside.
constexpr int kNameGap = 6;
constexpr int kNameTopInset = 2; // evens out what the gap under the name takes
// What the row's content leaves at the bottom so one pixel stays free above the resize strip.
constexpr int kHeightHandleClearance = kHeightHandleThickness + 1 - kRowPadding;
constexpr int kLaneBadgeHeight = 14;
constexpr int kNameFontHeight = 15;
// The name keeps this much width: the kind badge gives up its room first.
constexpr int kNameMinWidth = 48;
// In a short row the Takes button yields only when the name would fall under this (it stays in the menu and on Ctrl+L).
constexpr int kNameWidthBesideTakes = 44;
// The height of the M/S/R/Monitor buttons and of the bottom row, however tall the track is.
constexpr int kMaxToggleHeight = 25;
constexpr int kMaxBottomRowHeight = 21;
constexpr int kUnboundMarkSize = 16;
constexpr int kShortRowTakesHeight = TrackTakesButton::kMinHeightForCount - 1; // the icon alone

// The badge takes all of its slot or none, so a row has room for it only with the name's minimum still beside it.
bool badgeFits(int rowWidth) { return rowWidth - kKindBadgeWidth >= kNameMinWidth; }
int badgeWidth(float shown) { return juce::roundToInt(static_cast<float>(kKindBadgeWidth) * shown); }

// The M/S/R sizes for a header column `column` px wide, the same for every row so they line up. A narrow column
// packs them tighter, and drops the Monitor slot of a project with no audio track.
struct ToggleMetrics {
    int width = 24;
    int gap = 4;
    int monitorSlot = 28; // the Monitor button and the gap before it
};

ToggleMetrics togglesFor(int column, bool anyAudio) {
    ToggleMetrics m;
    m.width = juce::jlimit(20, 24, 20 + (column - 208) / 6);
    m.gap = juce::jlimit(2, 4, 2 + (column - 208) / 12);
    m.monitorSlot = anyAudio ? m.width + m.gap : juce::jlimit(0, m.width + m.gap, column - 204);
    return m;
}

struct Parts {
    juce::Rectangle<int> swatch, arrow, badge, name, mute, solo, arm, monitor, pluginOff, mark, takes, bottom;
    int badgeRoom = 0; // what the badge and the name share
};

juce::Rectangle<int> capped(juce::Rectangle<int> slot, int height) {
    return slot.withSizeKeepingCentre(slot.getWidth(), std::min(height, slot.getHeight()));
}

void placeToggles(Parts& p, juce::Rectangle<int>& row, const ToggleMetrics& m, int height) {
    // The Monitor slot is kept (empty off an audio track) so M/S/R line up down the column.
    const auto monitorSlot = row.removeFromRight(m.monitorSlot);
    p.monitor = capped(monitorSlot.withTrimmedLeft(std::min(m.gap, m.monitorSlot)), height);
    p.arm = capped(row.removeFromRight(m.width), height);
    row.removeFromRight(m.gap);
    p.solo = capped(row.removeFromRight(m.width), height);
    row.removeFromRight(m.gap);
    p.mute = capped(row.removeFromRight(m.width), height);
    row.removeFromRight(kNameGap);
}

void placeLead(Parts& p, juce::Rectangle<int>& row, float arrowShown, float badgeShown) {
    if (arrowShown > 0.0f) { // the arrow's slot opens and closes with its fade
        const auto slot = row.removeFromLeft(juce::roundToInt(static_cast<float>(TrackFoldArrow::kSize) * arrowShown));
        p.arrow = slot.withSizeKeepingCentre(TrackFoldArrow::kSize, std::min(TrackFoldArrow::kSize, row.getHeight()));
    }
    p.badgeRoom = row.getWidth();
    p.badge = row.removeFromLeft(badgeWidth(badgeShown));
}

void placePluginOff(Parts& p, juce::Rectangle<int>& row, float shown) {
    const int width = juce::roundToInt(static_cast<float>(PluginOffBadge::kSize) * shown);
    p.pluginOff =
        row.removeFromRight(width).withSizeKeepingCentre(width, std::min(PluginOffBadge::kSize, row.getHeight()));
    if (shown > 0.0f)
        row.removeFromRight(juce::roundToInt(static_cast<float>(kNameGap) * shown));
}

struct RowInputs {
    ToggleMetrics toggles;
    float arrowShown = 0.0f;
    float pluginShown = 0.0f;
    int takes = -1; // the take count while the Takes button shows, else -1
    bool marked = false;
    float badgeShown = 0.0f;
};

Parts twoRowParts(juce::Rectangle<int> local, const RowInputs& in) {
    Parts p;
    auto bounds = local.reduced(kRowPadding);
    p.swatch = bounds.removeFromLeft(kSwatchWidth).withTrimmedBottom(kHeightHandleClearance);
    bounds.removeFromLeft(kRowPadding);
    // Both rows keep to the top of a tall header rather than stretching with it.
    auto topRow = bounds.removeFromTop(std::max(0, std::min(bounds.getHeight() / 2, kMaxToggleHeight)));
    const int topHeight = topRow.getHeight();
    placeToggles(p, topRow, in.toggles, kMaxToggleHeight);
    placePluginOff(p, topRow, in.pluginShown);
    placeLead(p, topRow, in.arrowShown, in.badgeShown);
    // The name ends the design system's space unit above the binding chip under it (the chip's row starts 1 px below
    // this one); a row too low for both keeps the name's whole height and gives up the air around it.
    const int inset = kNameGap - 1;
    const int missing = std::max(0, kNameFontHeight - (topHeight - kNameTopInset - inset));
    p.name = topRow.withTrimmedTop(kNameTopInset - std::clamp(missing - inset, 0, kNameTopInset))
                 .withTrimmedBottom(inset - std::min(missing, inset));
    p.bottom = bounds.withTrimmedTop(1).withTrimmedBottom(kHeightHandleClearance);
    p.bottom.setHeight(std::clamp(p.bottom.getHeight(), 0, kMaxBottomRowHeight));
    return p;
}

Parts oneRowParts(juce::Rectangle<int> local, const RowInputs& in) {
    Parts p;
    const int padding = juce::jlimit(0, kRowPadding, (local.getHeight() - 20) / 2);
    auto row = local.reduced(kRowPadding, padding);
    if (padding == 0)
        row.removeFromBottom(1); // the line between rows
    p.swatch = row.removeFromLeft(kSwatchWidth);
    row.removeFromLeft(kRowPadding);
    placeToggles(p, row, in.toggles, kMaxToggleHeight);
    placePluginOff(p, row, in.pluginShown);
    if (in.marked) {
        const auto slot = row.removeFromRight(kUnboundMarkSize);
        p.mark = capped(slot, kUnboundMarkSize);
        row.removeFromRight(kRowPadding);
    }
    if (in.takes >= 0) {
        const int height = std::min(kShortRowTakesHeight, row.getHeight());
        const int width = TrackTakesButton::preferredWidth(in.takes, height);
        const int lead = juce::roundToInt(static_cast<float>(TrackFoldArrow::kSize) * in.arrowShown);
        if (row.getWidth() - lead - width - kRowPadding >= kNameWidthBesideTakes) {
            p.takes = row.removeFromRight(width).withSizeKeepingCentre(width, height);
            row.removeFromRight(kRowPadding);
        }
    }
    placeLead(p, row, in.arrowShown, in.badgeShown);
    p.name = row;
    return p;
}

juce::Rectangle<int> blend(juce::Rectangle<int> from, juce::Rectangle<int> to, float t) {
    const auto at = [t](int a, int b) { return juce::roundToInt((float)a + (float)(b - a) * t); };
    return {at(from.getX(), to.getX()), at(from.getY(), to.getY()), at(from.getWidth(), to.getWidth()),
            at(from.getHeight(), to.getHeight())};
}

// M/S/R letters follow the button down to the shortest row; the look and feel's own size leaves 8 px of a 14 px row.
void sizeToggleText(juce::Button& button) {
    auto& properties = button.getProperties();
    if (button.getHeight() < 20)
        properties.set(synth::theme::AppLookAndFeel::kTextFontHeightProperty,
                       std::clamp(button.getHeight() - 3, 9, 13));
    else
        properties.remove(synth::theme::AppLookAndFeel::kTextFontHeightProperty);
}

void sizeName(juce::Label& label) {
    const float height = (float)std::clamp(label.getHeight(), 1, kNameFontHeight);
    if (label.getFont().getHeight() != height)
        label.setFont(juce::Font(juce::FontOptions(height)));
}

} // namespace

bool TimelineTrackHeaderComponent::anyAudioTrack() const {
    const auto& tracks = doc_.getTracks();
    return std::any_of(tracks.begin(), tracks.end(),
                       [](const synth::Track& t) { return t.kind == synth::TrackKind::Audio; });
}

//==============================================================================
void TimelineTrackHeaderComponent::resized() {
    if (isFolderHeader()) {
        layoutFolderRow();
        return;
    }
    if (isSectionHeader()) { // one short row: arrow, "Patch", count badge
        auto row = getLocalBounds().reduced(kRowPadding, 0).withTrimmedLeft(kRowPadding);
        layoutSectionRow(row);
        nameLabel_.setBounds(row);
        sizeName(nameLabel_);
        compact_->mark.setVisible(false);
        heightHandle_.setVisible(false); // a fixed section row, not a clip row to resize
        return;
    }
    heightHandle_.setVisible(true);
    heightHandle_.setBounds(getLocalBounds().removeFromBottom(kHeightHandleThickness));
    heightHandle_.toFront(false);

    const float shortness = updateCompact();
    applyCompactVisibility(shortness);

    RowInputs in;
    in.toggles = togglesFor(getRight(), anyAudioTrack()); // the column's width: a nested row starts further in
    in.arrowShown = foldArrowFade_.progress();
    in.pluginShown = pluginOffBadge_ != nullptr ? pluginOffBadge_->progress() : 0.0f;
    const bool takesShown = takesButton_ != nullptr && takesButton_->isVisible();
    in.takes = takesShown ? takesButton_->getTakeCount() : -1;
    in.marked = chipWarning_;

    in.badgeShown = compact_->badgeFade.progress();
    auto tall = twoRowParts(getLocalBounds(), in);
    auto low = oneRowParts(getLocalBounds(), in);
    if (getWidth() > 0 && getHeight() > 0) { // the layout the row is heading for decides whether the badge has room
        const float badge = compact_->badgeShown(badgeFits((isCompact() ? low : tall).badgeRoom));
        if (!juce::exactlyEqual(badge, in.badgeShown)) {
            in.badgeShown = badge;
            tall = twoRowParts(getLocalBounds(), in);
            low = oneRowParts(getLocalBounds(), in);
        }
    }

    // The bottom row: the binding chip, sharing with whatever else the track shows. A short row has faded it out.
    auto bottomRow = tall.bottom;
    const auto buttonSlot = [&bottomRow](juce::Component& button, int width) {
        button.setBounds(bottomRow.removeFromRight(width).withSizeKeepingCentre(
            width, std::min(TrackShowModuleButton::kSize, bottomRow.getHeight())));
    };
    buttonSlot(showModuleButton_, TrackShowModuleButton::kSize);
    bottomRow.removeFromRight(kRowPadding);
    if (compact_->freeze) { // Midi and Audio tracks: the Freeze chip sits beside Show module
        buttonSlot(*freezeButton_, TrackShowModuleButton::kSize);
        bottomRow.removeFromRight(kRowPadding);
    }
    juce::Rectangle<int> tallTakes; // an audio track with takes: left of Freeze
    if (takesShown) {
        const int height = std::min(TrackShowModuleButton::kSize, bottomRow.getHeight());
        const int width = TrackTakesButton::preferredWidth(in.takes, height);
        tallTakes = bottomRow.removeFromRight(width).withSizeKeepingCentre(width, height);
        bottomRow.removeFromRight(kRowPadding);
    }
    const auto slide = [&bottomRow, &buttonSlot](juce::Component& button, float shown) {
        if (shown <= 0.0f)
            return;
        buttonSlot(button, juce::roundToInt(static_cast<float>(TrackShowModuleButton::kSize) * shown));
        bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(kRowPadding) * shown));
    };
    const auto shownOf = [](bool wanted, const synth::ui::FadeVisibility& fade) {
        return fade.isFading() ? fade.progress() : (wanted ? 1.0f : 0.0f);
    };
    slide(drumButton_, shownOf(compact_->drum, drumButtonFade_)); // the Drum Kit track's Drum machine button
    if (const float p = shownOf(compact_->channel, channelChipFade_); p > 0.0f) { // grows and shrinks with its fade
        channelChip_.setBounds(
            bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(bottomRow.getWidth() / 2) * p)));
        bottomRow.removeFromRight(juce::roundToInt(static_cast<float>(kRowPadding) * p));
    }
    slide(voiceToggle_, shownOf(compact_->voice, voiceToggleFade_)); // left of the channel chip
    bindingChip_.setBounds(bottomRow);

    colourSwatch_.setBounds(blend(tall.swatch, low.swatch, shortness));
    if (in.arrowShown > 0.0f)
        foldArrow_.setBounds(blend(tall.arrow, low.arrow, shortness));
    kindBadgeBounds_ = blend(tall.badge, low.badge, shortness);
    laneBadgeBounds_ = {};
    nameLabel_.setBounds(blend(tall.name, low.name, shortness));
    sizeName(nameLabel_);
    muteButton_.setBounds(blend(tall.mute, low.mute, shortness));
    soloButton_.setBounds(blend(tall.solo, low.solo, shortness));
    armButton_.setBounds(blend(tall.arm, low.arm, shortness));
    monitorButton_.setBounds(blend(tall.monitor, low.monitor, shortness));
    for (auto* toggle : {&muteButton_, &soloButton_, &armButton_})
        sizeToggleText(*toggle);
    if (pluginOffBadge_ != nullptr)
        pluginOffBadge_->setBounds(blend(tall.pluginOff, low.pluginOff, shortness));
    compact_->mark.setBounds(low.mark);
    if (takesShown) {
        takesButton_->setBounds(low.takes.isEmpty() && shortness >= 1.0f ? juce::Rectangle<int>()
                                                                         : blend(tallTakes, low.takes, shortness));
        takesButton_->setWantsKeyboardFocus(!takesButton_->getBounds().isEmpty());
    }
    layoutActivityDot();
    repaint(); // the badge is painted by the row itself
}

// A folder row is one short line: swatch, chevron, folder glyph, name, then S and M at the right edge.
void TimelineTrackHeaderComponent::layoutFolderRow() {
    heightHandle_.setVisible(false); // a fixed row, not a clip row to resize
    compact_->mark.setVisible(false);
    const auto toggles = togglesFor(getRight(), anyAudioTrack());
    auto bounds = getLocalBounds().reduced(kRowPadding);
    colourSwatch_.setBounds(bounds.removeFromLeft(kSwatchWidth));
    bounds.removeFromLeft(kRowPadding);
    muteButton_.setBounds(capped(bounds.removeFromRight(toggles.width), kMaxToggleHeight));
    bounds.removeFromRight(toggles.gap);
    soloButton_.setBounds(capped(bounds.removeFromRight(toggles.width), kMaxToggleHeight));
    bounds.removeFromRight(kNameGap);
    foldArrow_.setBounds(
        bounds.removeFromLeft(TrackFoldArrow::kSize)
            .withSizeKeepingCentre(TrackFoldArrow::kSize, juce::jmin(TrackFoldArrow::kSize, bounds.getHeight())));
    kindBadgeBounds_ = bounds.removeFromLeft(badgeWidth(compact_->badgeShown(badgeFits(bounds.getWidth()))));
    laneBadgeBounds_ = {};
    nameLabel_.setBounds(bounds);
    sizeName(nameLabel_);
    for (auto* toggle : {&muteButton_, &soloButton_})
        sizeToggleText(*toggle);
}

// The arrow leads the name row so it lines up with the lane rows indented beneath it. Only the section header draws a
// lane-count badge: a track row's header column is too narrow to fit one beside the name, so a folded track's arrow
// says the count in its name and tooltip instead.
void TimelineTrackHeaderComponent::layoutSectionRow(juce::Rectangle<int>& row) {
    const int laneCount = shownLaneCount();
    if (const float p = foldArrowFade_.progress(); p > 0.0f) // the arrow's slot opens and closes with its fade
        foldArrow_.setBounds(
            row.removeFromLeft(juce::roundToInt(static_cast<float>(TrackFoldArrow::kSize) * p))
                .withSizeKeepingCentre(TrackFoldArrow::kSize, juce::jmin(TrackFoldArrow::kSize, row.getHeight())));
    kindBadgeBounds_ = {};
    laneBadgeBounds_ = {};
    if (laneCount > 0) {
        const int width = countBadgeWidth(patchCountText(patchVoiceCount_, laneCount));
        laneBadgeBounds_ = row.removeFromRight(width).withSizeKeepingCentre(width, kLaneBadgeHeight);
    }
}

} // namespace synth::ui
