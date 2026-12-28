// ModuleLibraryPainting.cpp -- paint(): rows, pinned chrome and the search-highlight /
// chevron / category-icon drawing helpers it calls.
#include "ModuleLibraryComponent.h"
#include "ModuleLibrarySnippetRow.h"
#include "UI/Chrome/Badge/Badge.h"
#include "UI/Layout/FocusVisible.h"
#include <cmath>

namespace synth::ui {
SnippetRowRects snippetRowRects(int contentWidth, int rowY, int rowHeight, int countTextWidth, bool customModule,
                                bool factory) {
    constexpr int kLabelLeft = 20;
    constexpr int kGap = 6;
    constexpr int kCardW = 14;
    constexpr int kCardH = 11;
    const int badgeW = badgeWidth(factory ? BadgeKind::Factory : BadgeKind::Yours);
    const int badgeLeft = contentWidth - kSnippetRowRightMargin - badgeW;
    const int countLeft = badgeLeft - kGap - countTextWidth;
    SnippetRowRects r;
    r.badge = {badgeLeft, rowY + (rowHeight - kBadgeHeight) / 2, badgeW, kBadgeHeight};
    r.count = {countLeft, rowY, countTextWidth, rowHeight};
    int labelRight = countLeft;
    if (customModule) {
        const int cardLeft = countLeft - kGap - kCardW;
        r.card = {cardLeft, rowY + (rowHeight - kCardH) / 2, kCardW, kCardH};
        labelRight = cardLeft;
    }
    r.label = {kLabelLeft, rowY, juce::jmax(0, labelRight - kGap - kLabelLeft), rowHeight};
    return r;
}

juce::Rectangle<int> snippetImportRect(int contentWidth, int rowY) {
    constexpr int kW = 58;
    constexpr int kH = 18;
    constexpr int kHeaderH = 20;
    return {contentWidth - kSnippetRowRightMargin - kW, rowY + (kHeaderH - kH) / 2, kW, kH};
}

void paintCustomModuleGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    const auto body = area.reduced(0.5f);
    g.setColour(colour);
    g.drawRoundedRectangle(body, 2.0f, 1.0f);
    g.fillRect(body.withHeight(3.5f));
    g.fillRect(body.getX() + 3.0f, body.getBottom() - 4.0f, body.getWidth() - 6.0f, 1.2f);
}
} // namespace synth::ui

namespace {
juce::Font snippetCountFont() { return juce::Font(juce::FontOptions(12.0f)); }

struct RowLook {
    juce::Font font;
    juce::Colour label, muted, accent;
};
struct RowSpan {
    int contentWidth, y, height;
};

// The name, the "(n)" count left of the Yours badge, and the badge at the row's right margin.
void paintSnippetRow(juce::Graphics& g, const synth::theme::Theme& theme, const juce::String& name, int moduleCount,
                     bool customModule, bool factory, const juce::String& query, RowSpan span, const RowLook& look) {
    const auto countText = "(" + juce::String(moduleCount) + ")";
    const auto r = synth::ui::snippetRowRects(
        span.contentWidth, span.y, span.height,
        (int)std::ceil(juce::GlyphArrangement::getStringWidth(snippetCountFont(), countText)), customModule, factory);
    synth::ui::drawSearchHighlightedText(g, name, query, r.label, look.font, look.label, look.accent.withAlpha(0.28f),
                                         look.accent);
    const auto badge = factory ? synth::ui::BadgeKind::Factory : synth::ui::BadgeKind::Yours;
    synth::ui::paintBadge(g, theme, badge, r.badge.toFloat());
    if (customModule)
        synth::ui::paintCustomModuleGlyph(g, r.card.toFloat(), look.accent);
    g.setColour(look.muted);
    g.setFont(snippetCountFont());
    g.drawText(countText, r.count, juce::Justification::centredRight);
}

// The "Import..." text control at the right end of the Snippets header row.
void paintImportControl(juce::Graphics& g, int contentWidth, int rowY, bool hovered, juce::Colour accent,
                        juce::Colour muted) {
    const auto area = synth::ui::snippetImportRect(contentWidth, rowY);
    if (hovered) {
        g.setColour(accent.withAlpha(0.16f));
        g.fillRoundedRectangle(area.toFloat(), 4.0f);
    }
    g.setColour(hovered ? accent : muted);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText("Import...", area, juce::Justification::centred);
}
} // namespace

void ModuleLibraryComponent::paint(juce::Graphics& g) {
    // Resolve theme tokens from the active LnF; fall back to plain colors when our LnF
    // isn't installed (e.g. headless tests).
    juce::Colour bgColour = juce::Colours::darkgrey.darker();
    juce::Colour headerColour = juce::Colours::grey;
    juce::Colour itemColour = juce::Colours::white;
    juce::Colour accentColour = juce::Colours::lightblue;
    juce::Colour mutedColour = juce::Colours::grey;

    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf != nullptr) {
        const auto& c = lf->getTheme().colors;
        bgColour = c.bg0;
        headerColour = c.textMuted;
        itemColour = c.textPrimary;
        accentColour = c.accent;
        mutedColour = c.textMuted;
    }

    g.fillAll(bgColour);

    // Rows stop short of the scrollbar when it is on screen, so text never runs under the thumb.
    const int contentWidth = getRowContentWidth();
    const auto rows = buildRows();
    const juce::String query = normalisedSearchQuery(searchQuery);

    // ---- Rows: clipped below the pinned chrome and shifted by the scroll offset ----
    // The clip is what keeps a scrolled row from painting over the search field or the strip;
    // setOrigin then moves the content-space row.y values into component space.
    {
        juce::Graphics::ScopedSaveState scrolled(g);
        g.reduceClipRegion(0, kPinnedChromeHeight, getWidth(), juce::jmax(0, getHeight() - kPinnedChromeHeight));
        g.setOrigin(0, -scrollOffset);

        if (rows.empty() && isSearchActive()) {
            g.setColour(mutedColour);
            g.setFont(juce::Font(juce::FontOptions(13.0f)));
            g.drawText("No matching modules", 20, kPinnedChromeHeight + 12, contentWidth - 40, 24,
                       juce::Justification::centredLeft);
        }

        for (const auto& row : rows) {
            const auto& entry = entries[(size_t)row.entryIndex];

            if (entry.kind == RowKind::Header) {
                // Disclosure chevron drawn as a path — glyph coverage for ▾/▸ is not guaranteed
                // across the embedded typefaces (see the theming font limitation). It rotates on
                // the same progress value as the fold, so the two read as one motion. Search
                // forces matching sections open, so the chevron matches that layout.
                const float chevronProgress = isSearchActive() ? 0.0f : getSectionProgress(entry.text);
                synth::theme::paintDisclosureChevron(g, juce::Rectangle<float>(8.0f, (float)row.y + 6.0f, 8.0f, 8.0f),
                                                     1.0f - chevronProgress, synth::theme::themeOf(*this), false);

                // Category icon at x=20 (null-guarded — no-op when LnF absent).
                synth::theme::Icon catIcon = categoryIconForHeader(entry.text);
                const juce::Drawable* icon = (lf != nullptr) ? lf->peekIcon(catIcon) : nullptr;

                const juce::Font headerFont(juce::FontOptions(12.0f));
                const juce::String headerLabel = entry.text;
                if (icon != nullptr) {
                    icon->drawWithin(g, juce::Rectangle<float>(20.0f, (float)row.y + 2.0f, 16.0f, 16.0f),
                                     juce::RectanglePlacement::centred, 1.0f);
                    synth::ui::drawSearchHighlightedText(g, headerLabel, query, {40, row.y, contentWidth - 50, 20},
                                                         headerFont, headerColour, accentColour.withAlpha(0.28f),
                                                         accentColour);
                } else {
                    synth::ui::drawSearchHighlightedText(g, headerLabel, query, {20, row.y, contentWidth - 30, 20},
                                                         headerFont, headerColour, accentColour.withAlpha(0.28f),
                                                         accentColour);
                }
                if (entry.text == kSnippetsHeader)
                    paintImportControl(g, contentWidth, row.y, importHovered, accentColour, mutedColour);
                continue;
            }

            // A row mid-fold is truncated, not resized: clip to the visible slice and keep
            // drawing the text at its natural height, so it is cut off rather than squashed or
            // re-centred as the section closes. juce::Graphics::drawText does not clip on its
            // own, hence the explicit region.
            std::optional<juce::Graphics::ScopedSaveState> rowClip;
            if (row.height < kItemHeight) {
                rowClip.emplace(g);
                g.reduceClipRegion(0, row.y, getWidth(), row.height);
            }

            if (entry.kind == RowKind::EmptyHint) {
                const juce::Font hintFont(juce::FontOptions(13.0f));
                synth::ui::drawSearchHighlightedText(
                    g, entry.text, query, {20, row.y, contentWidth - 40, kItemHeight - 4}, hintFont,
                    mutedColour.withAlpha(0.7f), accentColour.withAlpha(0.28f), accentColour);
                continue;
            }

            // Sub-group label inside a section (e.g. "VST3" / "AudioUnit" under Plugins) — painted
            // in the same muted style as a Header but smaller and indented, so it reads as a
            // sub-level without competing with the section title. Clicking it folds just that
            // format group, via the same chevron-plus-fold affordance as a Header (scaled down
            // since it is a lesser hierarchy level), independently of the section's own fold.
            if (entry.kind == RowKind::SubHeader) {
                const float chevronProgress =
                    isSearchActive() ? 0.0f : getSectionProgress(subsectionKey(entry.section, entry.text));
                synth::theme::paintDisclosureChevron(g, juce::Rectangle<float>(20.0f, (float)row.y + 8.0f, 6.0f, 6.0f),
                                                     1.0f - chevronProgress, synth::theme::themeOf(*this), false);
                g.setColour(mutedColour.withAlpha(0.6f));
                g.setFont(juce::Font(juce::FontOptions(10.5f)));
                g.drawText(entry.text, 32, row.y, contentWidth - 44, kItemHeight - 4, juce::Justification::centredLeft);
                continue;
            }

            // Command row — reads like a hint until hovered, so an empty Plugins section looks
            // like a prompt rather than like a broken module row.
            if (entry.kind == RowKind::Action) {
                const bool hot = row.entryIndex == hoveredIndex;
                if (hot) {
                    g.setColour(accentColour.withAlpha(0.12f));
                    g.fillRect(0, row.y, contentWidth, row.height);
                }
                g.setColour(hot ? accentColour : mutedColour.withAlpha(0.85f));
                g.setFont(juce::Font(juce::FontOptions(13.0f)));
                g.drawText(entry.text, 20, row.y, contentWidth - 40, kItemHeight - 4, juce::Justification::centredLeft);
                continue;
            }

            // Draggable row (module, snippet or plugin).
            const bool enabled = isEntryEnabled(row.entryIndex);

            if (row.entryIndex == hoveredIndex && enabled) {
                g.setColour(accentColour.withAlpha(0.12f));
                g.fillRect(0, row.y, contentWidth, row.height);
            }

            // Greyed out = already in the patch and not addable again.
            const juce::Colour labelColour = enabled ? itemColour : mutedColour.withAlpha(0.5f);
            const juce::Font itemFont(juce::FontOptions(16.0f));
            if (entry.kind == RowKind::Snippet || entry.kind == RowKind::ReadyMade) {
                paintSnippetRow(g, synth::theme::themeOf(*this), entry.text, entry.moduleCount, entry.customModule,
                                entry.kind == RowKind::ReadyMade, query, {contentWidth, row.y, kItemHeight - 4},
                                {itemFont, labelColour, mutedColour, accentColour});
            } else {
                synth::ui::drawSearchHighlightedText(g, entry.text, query,
                                                     {20, row.y, contentWidth - 60, kItemHeight - 4}, itemFont,
                                                     labelColour, accentColour.withAlpha(0.28f), accentColour);
            }
            if (entry.kind == RowKind::Plugin) {
                // The format tag is load-bearing, not decoration: the same plugin often ships as
                // both VST3 and AU, and the two are different entries with different state.
                g.setColour(mutedColour);
                g.setFont(juce::Font(juce::FontOptions(11.0f)));
                g.drawText(entry.detail, contentWidth - 74, row.y, 64, kItemHeight - 4,
                           juce::Justification::centredRight);
            }
        }

        // Keyboard-focus outline — a distinct treatment from the hover fill above (an
        // outline rather than a translucent fill, so the two never read as the same state when a
        // mouse hover and a keyboard focus land on different rows at once). A second pass over
        // `rows` rather than folding into the switch above, so it applies uniformly to every row
        // kind (including Header/SubHeader, which `continue` out of that switch early) without
        // threading an extra branch through each one.
        if (keyboardFocusedIndex >= 0 && synth::ui::focusMarksShown()) {
            for (const auto& row : rows) {
                if (row.entryIndex != keyboardFocusedIndex)
                    continue;
                g.setColour(accentColour.withAlpha(0.9f));
                g.drawRect(0, row.y, contentWidth, row.height, 1);
                break;
            }
        }
    }

    // ---- Pinned chrome: the search field is a child TextEditor in the top 32 px; the
    // collapse-all strip (plus the "?" help button sharing its row) is drawn here so scrolled
    // rows cannot show through it. ----
    {
        const bool allCollapsed = areAllSectionsCollapsed();
        g.setColour(bgColour);
        g.fillRect(0, kSearchHeight, getWidth(), kTopStripHeight);

        // "?" help button, left of the Collapse all / Expand all label — paint() and the mouse
        // handlers share getHelpButtonBounds() so the drawn button and the clickable button can
        // never drift apart (the same reason cable paint/hit-test share one enumeration
        // elsewhere in this app — see GraphEditor::buildVisibleCables).
        const auto helpBoundsInt = getHelpButtonBounds();
        const auto helpBoundsF = helpBoundsInt.toFloat();
        if (helpButtonHovered) {
            g.setColour(accentColour.withAlpha(0.16f));
            g.fillEllipse(helpBoundsF);
        }
        g.setColour(helpButtonHovered ? accentColour : mutedColour);
        g.drawEllipse(helpBoundsF.reduced(0.5f), 1.0f);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText("?", helpBoundsInt, juce::Justification::centred);

        g.setColour(topStripHovered ? accentColour : mutedColour);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText(allCollapsed ? "Expand all" : "Collapse all", 10 + kHelpButtonSize + kHelpButtonMargin,
                   kSearchHeight + 2, contentWidth - 20 - kHelpButtonSize - kHelpButtonMargin, kTopStripHeight - 4,
                   juce::Justification::centredRight);
    }
}

synth::theme::Icon ModuleLibraryComponent::categoryIconForHeader(const juce::String& header) {
    if (header.equalsIgnoreCase(kSnippetsHeader) || header.equalsIgnoreCase(kPluginsHeader))
        return synth::theme::Icon::CatUtility;
    if (header.equalsIgnoreCase("Sources"))
        return synth::theme::Icon::CatSources;
    if (header.equalsIgnoreCase("Sequencing"))
        return synth::theme::Icon::CatSequencing;
    if (header.startsWithIgnoreCase("Envelopes"))
        return synth::theme::Icon::CatEnvelopes;
    if (header.equalsIgnoreCase("Filters"))
        return synth::theme::Icon::CatFilters;
    if (header.startsWithIgnoreCase("Modulation"))
        return synth::theme::Icon::CatModulationFX;
    if (header.equalsIgnoreCase("Time FX"))
        return synth::theme::Icon::CatTimeFX;
    if (header.equalsIgnoreCase("Dynamics"))
        return synth::theme::Icon::CatDynamics;
    // Audio Input / Audio Output's singleton section — previously fell back to CatUtility,
    // which gave the graph's actual source/sink no visual identity of its own.
    if (header.equalsIgnoreCase("I/O"))
        return synth::theme::Icon::CatIO;
    // "Utility" and any unrecognised headers fall back to CatUtility.
    return synth::theme::Icon::CatUtility;
}
