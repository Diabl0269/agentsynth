// TimelineTrackHeaderComponentPaint.cpp
//
// Painting for TimelineTrackHeaderComponent: theme-derived colours, paint(), the reorder-drag lift and
// paintOverChildren(). The class is declared in TimelineTrackHeaderComponent.h; sibling
// TimelineTrackHeaderComponent*.cpp files in this directory hold the rest of it.

#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"

#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/FolderMuteLook.h"

namespace synth::ui {

namespace {

using detail::kKindBadgeWidth;
constexpr float kKindBadgeIconSize = 14.0f;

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
    const auto badge = slot.reduced(1, juce::jlimit(0, 3, (slot.getHeight() - 14) / 2)).toFloat();
    g.setColour(ink.withAlpha(0.15f));
    g.fillRoundedRectangle(badge, 3.0f);
    g.setColour(ink.withAlpha(0.6f));
    g.drawRoundedRectangle(badge, 3.0f, 1.0f);

    const auto* laf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&header.getLookAndFeel());
    if (const auto* icon = laf != nullptr ? laf->peekIcon(detail::kindBadgeIcon(kind)) : nullptr) {
        const float side = juce::jmin(kKindBadgeIconSize, badge.getHeight());
        const auto area = juce::Rectangle<float>(side, side).withCentre(badge.getCentre());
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
