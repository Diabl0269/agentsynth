// SoundBrowserPainting.cpp -- paint(): the path bar, the painted rows (and the slide or fade between two lists), the
// footer. Every colour comes from the theme's tokens.
#include "UI/Layout/ChevronTurn.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserIcons.h"
#include "UI/Library/SoundBrowser/SoundBrowserPackLayout.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr int kSideMargin = kSoundRowSideMargin;
constexpr int kChevronGap = 14;
constexpr int kStatusWidth = 78;

void strokeChevron(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    juce::Path p;
    p.startNewSubPath(area.getX(), area.getY());
    p.lineTo(area.getRight(), area.getCentreY());
    p.lineTo(area.getX(), area.getBottom());
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The icon a row starts with; none for a hint or a shape (the shape keeps its curve thumbnail).
std::optional<SoundRowIcon> iconOf(const SoundBrowserComponent::Row& row) {
    using Kind = SoundBrowserComponent::RowKind;
    switch (row.kind) {
    case Kind::Folder:
        return SoundRowIcon::Folder;
    case Kind::GetPack:
        return SoundRowIcon::Pack;
    case Kind::AddFolder:
        return SoundRowIcon::Plus;
    case Kind::Sound:
        switch (row.entry->kind) {
        case synth::soundbrowser::SoundKind::Loop:
            return SoundRowIcon::Loop;
        case synth::soundbrowser::SoundKind::Instrument:
            return SoundRowIcon::Instrument;
        default:
            return SoundRowIcon::OneShot;
        }
    case Kind::Place:
        if (row.placeId == SoundBrowserComponent::kFavouritesId)
            return SoundRowIcon::Favourites;
        if (row.placeId == SoundBrowserComponent::kRecentId)
            return SoundRowIcon::Recent;
        if (row.placeId == SoundBrowserComponent::kShapesId)
            return SoundRowIcon::Shapes;
        return row.userFolder ? SoundRowIcon::Folder : SoundRowIcon::Pack;
    case Kind::Hint:
    case Kind::Shape:
    case Kind::PackHeading:
        break;
    }
    return std::nullopt;
}

} // namespace

juce::String SoundBrowserComponent::shownName(const Row& row) {
    switch (row.kind) {
    case RowKind::Sound:
    case RowKind::Folder:
    case RowKind::Place:
    case RowKind::GetPack:
        return displayName(row.text);
    default:
        return row.text;
    }
}

void SoundBrowserComponent::layoutPathParts() {
    pathParts_ = getPathParts();
    if (showsFlatResults())
        return;
    const juce::Font font(juce::FontOptions(12.0f));
    const int available = juce::jmax(40, getWidth() - 2 * kSideMargin - kStatusWidth);
    const int n = (int)pathParts_.size();
    const int maxLabel = juce::jmax(36, (available - (n - 1) * kChevronGap) / juce::jmax(1, n));
    int x = kSideMargin;
    for (auto& part : pathParts_) {
        const int w =
            juce::jmin(maxLabel, (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, part.label)) + 2);
        part.bounds = {x, getListTop() - kPathHeight, w, kPathHeight};
        x += w + kChevronGap;
    }
}

void SoundBrowserComponent::paintPathBar(juce::Graphics& g, juce::Colour muted, juce::Colour primary,
                                         juce::Colour accent) {
    const juce::Font font(juce::FontOptions(12.0f));
    g.setFont(font);
    const auto snap = index_.snapshot();
    const int pathTop = getListTop() - kPathHeight;
    if (showsFlatResults()) {
        const int count =
            (int)std::count_if(rows_.begin(), rows_.end(), [](const Row& r) { return r.kind == RowKind::Sound; });
        g.setColour(muted);
        g.drawText(juce::String(count) + (count == 1 ? " sound" : " sounds") + " in all places",
                   juce::Rectangle<int>(kSideMargin, pathTop, getWidth() - 2 * kSideMargin, kPathHeight),
                   juce::Justification::centredLeft, true);
    } else {
        for (int i = 0; i < (int)pathParts_.size(); ++i) {
            const auto& part = pathParts_[(size_t)i];
            const bool last = i == (int)pathParts_.size() - 1;
            const bool hot = i == hoveredPart_ && !last;
            g.setColour(hot ? accent : (last ? primary : muted));
            g.drawText(part.label, part.bounds, juce::Justification::centredLeft, true);
            if (!last)
                strokeChevron(
                    g, {(float)part.bounds.getRight() + 4.0f, (float)part.bounds.getCentreY() - 3.5f, 4.0f, 7.0f},
                    muted.withAlpha(0.7f));
        }
    }
    juce::String status;
    if (snap->scanning)
        status = "Scanning";
    else if (snap->truncated)
        status = "First 50,000";
    if (status.isNotEmpty()) {
        g.setColour(muted.withAlpha(0.8f));
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText(status, getWidth() - kStatusWidth - 6, pathTop, kStatusWidth, kPathHeight,
                   juce::Justification::centredRight);
    }
}

void SoundBrowserComponent::paintRow(juce::Graphics& g, const Row& row, int index, juce::Rectangle<int> area) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const int width = area.getWidth();
    if (row.kind == RowKind::Hint) {
        g.setColour(c.textMuted);
        g.setFont(juce::Font(juce::FontOptions(12.5f)));
        g.drawText(row.text, area.withTrimmedLeft(kSideMargin).withTrimmedRight(kSideMargin),
                   juce::Justification::centredLeft, true);
        return;
    }
    if (index == selected_) {
        g.setColour(c.accent.withAlpha(0.16f));
        g.fillRect(area);
    } else if (index == hovered_) {
        g.setColour(c.accent.withAlpha(0.10f));
        g.fillRect(area);
    }

    if (const auto icon = iconOf(row)) {
        const auto colour = index == selected_
                                ? c.accent
                                : (row.kind == RowKind::GetPack ? c.textPrimary.withAlpha(kGreyedAlpha) : c.textMuted);
        paintSoundRowIcon(g, *icon, rowIconCell(area), colour.withMultipliedAlpha(row.missing ? kGreyedAlpha : 1.0f));
    }

    const juce::Font nameFont(juce::FontOptions(14.0f));
    const juce::Font detailFont(juce::FontOptions(12.0f));
    if (row.kind == RowKind::Sound) {
        const auto detail = row.entry.has_value() ? soundDetailTextFitting(*row.entry, detailFont,
                                                                           soundDetailMaxWidth(width), detailFields_)
                                                  : row.detail;
        // While the switched-on details change, the old text fades out under the new one and the name's room eases.
        const bool fading = detailFade_ < 1.0f && row.entry.has_value();
        const auto oldDetail =
            fading ? soundDetailTextFitting(*row.entry, detailFont, soundDetailMaxWidth(width), previousDetailFields_)
                   : juce::String();
        float detailW = juce::GlyphArrangement::getStringWidth(detailFont, detail);
        const int detailRight = width - kSideMargin;
        const int newLeft = detailRight - (int)std::ceil(detailW);
        int oldLeft = newLeft;
        if (fading) {
            const float oldW = juce::GlyphArrangement::getStringWidth(detailFont, oldDetail);
            oldLeft = detailRight - (int)std::ceil(oldW);
            detailW = oldW + (detailW - oldW) * detailFade_;
        }
        const int detailLeft = detailRight - (int)std::ceil(detailW);
        const bool favourite = row.entry.has_value() && lists_.isFavourite(row.entry->path);
        int nameRight = detailLeft - 8;
        if (favourite) {
            juce::Path star;
            star.addStar({(float)detailLeft - 12.0f, (float)area.getCentreY()}, 5, 2.6f, 5.4f);
            g.setColour(c.accent);
            g.fillPath(star);
            nameRight -= 14;
        }
        const auto query = isSearchActive() ? query_.trim() : juce::String();
        drawSearchHighlightedText(g, shownName(row), query,
                                  {area.getX() + kSoundRowTextLeft, area.getY(),
                                   juce::jmax(0, nameRight - kSoundRowTextLeft), area.getHeight()},
                                  nameFont, c.textPrimary, c.accent.withAlpha(0.28f), c.accent);
        g.setFont(detailFont);
        if (fading && oldDetail != detail) {
            g.setColour(c.textMuted.withMultipliedAlpha(1.0f - detailFade_));
            g.drawText(oldDetail, oldLeft, area.getY(), detailRight - oldLeft, area.getHeight(),
                       juce::Justification::centredRight);
            g.setColour(c.textMuted.withMultipliedAlpha(detailFade_));
        } else {
            g.setColour(c.textMuted);
        }
        g.drawText(detail, newLeft, area.getY(), detailRight - newLeft, area.getHeight(),
                   juce::Justification::centredRight);
    } else if (row.kind == RowKind::GetPack) {
        paintPackRow(g, row, index, area);
    } else if (row.kind == RowKind::PackHeading) {
        paintPackHeadingRow(g, row, area);
    } else if (row.kind == RowKind::AddFolder) {
        paintAddFolderRow(g, area);
    } else if (row.kind == RowKind::Shape) {
        paintShapeRow(g, row, area);
    } else {
        paintPlaceRow(g, row, area);
    }
    if (index == selected_ && hasKeyboardFocus(false) && focusMarksShown()) {
        g.setColour(c.accent.withAlpha(0.9f));
        g.drawRect(area, 1);
    }
}

// A Place or Folder row: name, count (or Scanning, or Not found for a folder that is gone) and a chevron. A missing
// folder is dimmed.
void SoundBrowserComponent::paintPlaceRow(juce::Graphics& g, const Row& row, juce::Rectangle<int> area) const {
    const auto& c = synth::theme::themeOf(*this).colors;
    const int width = area.getWidth();
    const float alpha = row.missing ? kGreyedAlpha : 1.0f;
    const int detailWidth = 76;
    strokeChevron(g, {(float)width - kSideMargin - 5.0f, (float)area.getCentreY() - 4.0f, 5.0f, 8.0f}, c.textMuted);
    const int countRight = width - kSideMargin - 14;
    g.setColour(c.textMuted.withAlpha(alpha));
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.drawText(row.detail, countRight - detailWidth, area.getY(), detailWidth, area.getHeight(),
               juce::Justification::centredRight);
    g.setColour(c.textPrimary.withAlpha(alpha));
    g.setFont(juce::Font(juce::FontOptions(14.0f)));
    g.drawText(shownName(row), area.getX() + kSoundRowTextLeft, area.getY(),
               juce::jmax(0, countRight - detailWidth - 6 - kSoundRowTextLeft), area.getHeight(),
               juce::Justification::centredLeft, true);
}

// Paints the rows with the list's top-left at the origin; the caller clips and positions.
void SoundBrowserComponent::paintRows(juce::Graphics& g, int width) const {
    const int viewport = listArea().getHeight();
    const int first = juce::jmax(0, scrollOffset_ / kRowHeight);
    for (int i = first; i < (int)rows_.size(); ++i) {
        const int y = i * kRowHeight - scrollOffset_;
        if (y >= viewport)
            break;
        paintRow(g, rows_[(size_t)i], i, {0, y, width, kRowHeight});
    }
}

// The list while the Get more packs open or shut. Everything up to and including the heading paints as at rest. The
// rows below it paint in the open layout, shifted up by the share of the pack block that is still hidden, and clipped
// to the area under the heading, so the packs come out from under it (or go back under it) and the rows after the
// block follow without a jump. Under Reduce Motion nothing moves and only the packs fade.
SoundBrowserComponent::FoldLayout SoundBrowserComponent::foldLayout() const {
    FoldLayout layout;
    if (foldMode_ == FoldMode::None || (foldMode_ == FoldMode::Slide && !getMoreTurn_->isTurning()))
        return layout;
    const auto headingAt =
        std::find_if(rows_.begin(), rows_.end(), [](const Row& row) { return row.kind == RowKind::PackHeading; });
    if (headingAt == rows_.end())
        return layout;
    layout.heading = (int)(headingAt - rows_.begin());
    int inRows = 0;
    while (layout.heading + 1 + inRows < (int)rows_.size() &&
           rows_[(size_t)(layout.heading + 1 + inRows)].kind == RowKind::GetPack)
        ++inRows;
    layout.closing = inRows == 0;
    layout.packs = layout.closing ? (int)foldPacks_.size() : inRows;
    if (foldMode_ == FoldMode::Slide)
        layout.shift = (int)std::lround((1.0f - getMoreTurn_->openness()) * (float)(layout.packs * kRowHeight));
    return layout;
}

void SoundBrowserComponent::paintFoldedRows(juce::Graphics& g, int width) const {
    const auto layout = foldLayout();
    if (layout.heading < 0) {
        paintRows(g, width);
        return;
    }
    const int heading = layout.heading;
    const int packs = layout.packs;
    const bool closing = layout.closing;
    const int shift = layout.shift;
    const int total = (int)rows_.size() + (closing ? packs : 0);
    const int viewport = listArea().getHeight();
    const bool slide = foldMode_ == FoldMode::Slide;
    const float packAlpha = slide ? 1.0f : (closing ? 1.0f - foldFade_ : foldFade_);
    // The packs of a closing fold are not in rows_ and take an index no selection or hover can match.
    const auto paintAt = [&](int k, int dy) {
        const bool pack = k > heading && k <= heading + packs;
        const Row& row = pack && closing ? foldPacks_[(size_t)(k - heading - 1)]
                                         : rows_[(size_t)(closing && k > heading + packs ? k - packs : k)];
        const int index = pack && closing ? -2 : (closing && k > heading + packs ? k - packs : k);
        const int y = k * kRowHeight - scrollOffset_ - dy;
        if (y < viewport && y + kRowHeight > 0)
            paintRow(g, row, index, {0, y, width, kRowHeight});
    };
    for (int k = 0; k <= heading; ++k)
        paintAt(k, 0);
    const int top = (heading + 1) * kRowHeight - scrollOffset_;
    juce::Graphics::ScopedSaveState below(g);
    if (!g.reduceClipRegion(juce::Rectangle<int>(0, top, width, viewport - top)))
        return;
    const bool layer = packAlpha < 1.0f;
    if (layer)
        g.beginTransparencyLayer(packAlpha);
    for (int k = heading + 1; k <= heading + packs; ++k)
        paintAt(k, shift);
    if (layer)
        g.endTransparencyLayer();
    for (int k = heading + packs + 1; k < total; ++k)
        paintAt(k, shift);
}

// Where the sound lives, led by the row's details and then by what Match key will do, so the part that matters most is
// the last to be cut when the line is ellipsised.
juce::String SoundBrowserComponent::soundFooterLine(const synth::soundbrowser::SoundEntry& entry,
                                                    const SoundDetailFields& fields) const {
    auto line = displayName(entry.placeName);
    for (const auto& part : juce::StringArray::fromTokens(entry.folder, "/", ""))
        line += " > " + displayName(part);
    if (const auto details = soundFooterFieldsText(entry, fields, filters_.songKey()); details.isNotEmpty())
        line = details + "  -  " + line;
    const auto match = entry.kind == synth::soundbrowser::SoundKind::Loop ? matchKeyText(loopTargetFor(entry))
                       : footer_.isMatchKey()                             ? matchKeyNotLoopFooterText(entry.kind)
                                                                          : juce::String();
    if (match.isNotEmpty())
        line = match + "  -  " + line;
    return line;
}

void SoundBrowserComponent::paintFooter(juce::Graphics& g) {
    if (footerMode_ == FooterMode::Hidden)
        return;
    const auto& c = synth::theme::themeOf(*this).colors;
    const int height = footerHeight();
    const juce::Rectangle<int> whole(0, getHeight() - height, getWidth(), height);
    g.setColour(c.surface);
    g.fillRect(whole);
    g.setColour(c.border);
    g.fillRect(whole.withHeight(1));
    if (footerMode_ == FooterMode::Compact) {
        paintCompactName(g);
        return;
    }

    const auto area = whole.withHeight(kFooterInfoHeight);
    const auto inner = area.reduced(kSideMargin, 8);
    const auto nameArea = inner.withHeight(18);
    const auto subArea = inner.withTrimmedTop(20).withHeight(15);
    if (selected_ < 0 || selected_ >= (int)rows_.size() || !rows_[(size_t)selected_].navigable()) {
        g.setColour(c.textMuted);
        g.setFont(juce::Font(juce::FontOptions(12.5f)));
        g.drawText("Select a sound", nameArea, juce::Justification::centredLeft);
        return;
    }
    const auto& row = rows_[(size_t)selected_];
    g.setColour(c.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(14.0f)));
    g.drawText(shownName(row), nameArea, juce::Justification::centredLeft, true);
    g.setColour(c.textMuted);
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    juce::String sub;
    if (row.kind == RowKind::Sound) {
        sub = soundFooterLine(*row.entry, detailFields_);
        if (detailFade_ < 1.0f) {
            if (const auto old = soundFooterLine(*row.entry, previousDetailFields_); old != sub) {
                g.setColour(c.textMuted.withMultipliedAlpha(1.0f - detailFade_));
                g.drawText(old, subArea, juce::Justification::centredLeft, true);
                g.setColour(c.textMuted.withMultipliedAlpha(detailFade_));
            }
        }
    } else if (row.kind == RowKind::Shape) {
        sub = shapeKindAndSource(*row.shape);
    } else if (row.kind == RowKind::PackHeading) {
        sub = row.detail + " you can download";
    } else if (row.kind == RowKind::GetPack) {
        sub = row.busy ? row.detail : "Not downloaded - " + synth::soundpacks::formatPackSize(row.bytes);
    } else if (row.kind == RowKind::AddFolder) {
        sub = "Choose a folder of sounds";
    } else if (row.missing || row.scanning) {
        sub = row.missing ? "Not found" : "Scanning";
    } else {
        sub = juce::String(row.soundCount) + (row.soundCount == 1 ? " sound" : " sounds");
    }
    g.drawText(sub, subArea, juce::Justification::centredLeft, true);
}

// The compact footer has room for the name only, ellipsised, between the Play button and the volume.
void SoundBrowserComponent::paintCompactName(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    const auto area = footer_.getCompactNameBounds().translated(footer_.getX(), footer_.getY());
    const bool have = selected_ >= 0 && selected_ < (int)rows_.size() && rows_[(size_t)selected_].navigable();
    g.setColour(have ? c.textPrimary : c.textMuted);
    g.setFont(juce::Font(juce::FontOptions(13.0f)));
    g.drawText(have ? shownName(rows_[(size_t)selected_]) : juce::String("Select a sound"), area,
               juce::Justification::centredLeft, true);
}

void SoundBrowserComponent::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    g.fillAll(c.bg0);
    paintPathBar(g, c.textMuted, c.textPrimary, c.accent);

    const auto area = listArea();
    {
        juce::Graphics::ScopedSaveState clipped(g);
        g.reduceClipRegion(area);
        const int width = contentWidth();
        const bool moving = listMotion_ < 1.0f && !previousList_.isNull();
        if (foldMode_ == FoldMode::Slide && !getMoreTurn_->isTurning())
            endFold();
        const bool slide = moving && motionDirection_ != 0 && !prefersReducedMotion();
        if (!moving) {
            juce::Graphics::ScopedSaveState rows(g);
            g.setOrigin(area.getPosition());
            if (foldMode_ != FoldMode::None)
                paintFoldedRows(g, width);
            else
                paintRows(g, width);
        } else if (slide) {
            const int w = area.getWidth();
            const int oldX = (int)std::lround(-(float)motionDirection_ * listMotion_ * (float)w);
            const int newX = (int)std::lround((float)motionDirection_ * (1.0f - listMotion_) * (float)w);
            g.drawImageAt(previousList_, area.getX() + oldX, area.getY());
            juce::Graphics::ScopedSaveState rows(g);
            g.setOrigin(area.getX() + newX, area.getY());
            paintRows(g, width);
        } else {
            g.setOpacity(1.0f - listMotion_);
            g.drawImageAt(previousList_, area.getX(), area.getY());
            g.beginTransparencyLayer(listMotion_);
            {
                juce::Graphics::ScopedSaveState rows(g);
                g.setOrigin(area.getPosition());
                paintRows(g, width);
            }
            g.endTransparencyLayer();
        }
    }
    // With a row selected its outline is the list's ring; with none (an empty list, or nothing chosen yet) the list
    // itself shows it, so focus on the list is never invisible.
    if (selected_ < 0)
        paintFocusRing(g, area.toFloat().reduced(1.0f), *this);
    paintFooter(g);
    if (dropGlow_ > 0.0f)
        paintDropOutline(g);
}

} // namespace synth::ui
