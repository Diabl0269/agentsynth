// ThemeSweepGlyphTests.cpp -- controls that paint a glyph instead of text, which the text sweep cannot read: the
// timeline's clip sizing button in every built-in theme and every mode (each mode must draw a different icon, and the
// button keeps one size in all of them, and its menu-mark notch stays in the chip's corner), and the origin badge
// (docs/layout/theming.md, "Theme sweep guard").
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/Chrome/Badge/Badge.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <vector>

using namespace synth::test::theme_sweep;
using synth::ClipSizingMode;

namespace {

constexpr ClipSizingMode kModes[] = {ClipSizingMode::Trim, ClipSizingMode::CarryContents, ClipSizingMode::Stretch};

int differingPixels(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                ++count;
    return count;
}

} // namespace

TEST(ThemeSweepGlyphs, TheClipSizingButtonDrawsItsOwnIconPerModeInEveryThemeAtOneSize) {
    juce::MessageManager::getInstance();
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        synth::ui::ClipSizingButton field;
        field.setLookAndFeel(&env.lookAndFeel());
        field.setSize(field.getFixedWidth(), 28);
        std::vector<juce::Image> images;
        for (const auto mode : kModes) {
            field.choose(mode);
            EXPECT_EQ(field.getWidth(), field.getFixedWidth()) << "the button keeps one size";
            auto image = renderToImage(field);
            writeSweepPng("sizing-field-" + juce::String(synth::clipSizingModeKey(mode)), theme.id, image);
            images.push_back(std::move(image));
        }
        const auto all = field.getLocalBounds();
        for (size_t a = 0; a < images.size(); ++a)
            for (size_t b = a + 1; b < images.size(); ++b)
                EXPECT_GT(differingPixels(images[a], images[b], all), 20)
                    << theme.id << ": " << synth::clipSizingModeKey(kModes[a]) << " and "
                    << synth::clipSizingModeKey(kModes[b]) << " look the same";
        field.setLookAndFeel(nullptr);
    }
}

// The menu mark is a notch in the chip's lower-right corner. Against a plain toolbar button of the same icon, layout
// and size, every pixel that differs lies inside the chip's lower-right press-corner square (so it never reaches the
// glyph, which stays full size and centred), and the notch shows in every theme, with labels shown and with them off.
TEST(ThemeSweepGlyphs, TheClipSizingNotchSitsInTheChipCornerAndNeverReachesTheGlyph) {
    juce::MessageManager::getInstance();
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const bool captionShown : {true, false}) {
            for (const auto mode : kModes) {
                synth::ui::ClipSizingButton field;
                field.setLookAndFeel(&env.lookAndFeel());
                field.setCaptionShown(captionShown);
                field.choose(mode);
                field.setSize(field.getFixedWidth(), 28);

                synth::ui::ToolbarButton plain("plain");
                plain.setLookAndFeel(&env.lookAndFeel());
                plain.setLayout(synth::ui::ToolbarButtonLayout::Inline);
                plain.setIcon(field.getIcon(), synth::ui::ToolbarGroup::Edit);
                plain.setButtonText(field.getButtonText());
                plain.setSize(field.getWidth(), field.getHeight());

                const auto chip = synth::theme::toolbarChipBounds(field).toNearestInt();
                const int leg = std::min(synth::ui::kSideMenuCornerSize, chip.getHeight() / 2 - 1);
                const auto corner = chip.withTrimmedLeft(chip.getWidth() - leg).withTrimmedTop(chip.getHeight() - leg);
                const auto withNotch = renderToImage(field);
                const auto without = renderToImage(plain);
                const juce::String label = juce::String(theme.id) + " / " + synth::clipSizingModeKey(mode) +
                                           (captionShown ? " / labels" : " / no labels");
                EXPECT_GT(differingPixels(withNotch, without, corner), 3) << label << ": no notch in the corner";
                EXPECT_EQ(differingPixels(withNotch, without, field.getLocalBounds()),
                          differingPixels(withNotch, without, corner))
                    << label << ": the notch reaches outside the chip's corner";
                if (mode == ClipSizingMode::Stretch)
                    writeSweepPng(juce::String("sizing-field-notch-") + (captionShown ? "labels" : "icon"), theme.id,
                                  withNotch);
                field.setLookAndFeel(nullptr);
                plain.setLookAndFeel(nullptr);
            }
        }
    }
}

// The origin badge (Yours, Factory, Pack, Marketplace) in every built-in theme: its text reaches 4.5:1 against its own
// fill composited over each surface it can sit on, and the strip of all four is written as a PNG to look at.
TEST(ThemeSweepGlyphs, TheOriginBadgeTextReadsInEveryThemeOnEverySurface) {
    juce::MessageManager::getInstance();
    constexpr synth::ui::BadgeKind kinds[] = {synth::ui::BadgeKind::Yours, synth::ui::BadgeKind::Factory,
                                              synth::ui::BadgeKind::Pack, synth::ui::BadgeKind::Marketplace};
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const auto kind : kinds) {
            const auto colours = synth::ui::badgeColours(theme, kind);
            for (const auto surface : {theme.colors.bg0, theme.colors.bg1, theme.colors.surface}) {
                const auto fill = surface.overlaidWith(colours.fill);
                EXPECT_GE(contrastRatio(colours.text, fill), kMinTextContrast)
                    << theme.id << " / " << synth::ui::badgeText(kind);
            }
        }
        juce::Component strip;
        strip.setLookAndFeel(&env.lookAndFeel());
        strip.setOpaque(true);
        int x = 8;
        std::vector<std::unique_ptr<synth::ui::Badge>> badges;
        for (const auto kind : kinds) {
            auto badge = std::make_unique<synth::ui::Badge>(kind);
            const auto ideal = badge->getIdealBounds();
            badge->setBounds(x, 8, ideal.getWidth(), ideal.getHeight());
            strip.addAndMakeVisible(*badge);
            x += ideal.getWidth() + 8;
            badges.push_back(std::move(badge));
        }
        strip.setSize(x, 32);
        writeSweepPng("origin-badges", theme.id, renderToImage(strip));
        strip.setLookAndFeel(nullptr);
    }
}

namespace {

// How far two colours are apart, as the sum of the channel differences.
int colourDistance(juce::Colour a, juce::Colour b) {
    return std::abs((int)a.getRed() - (int)b.getRed()) + std::abs((int)a.getGreen() - (int)b.getGreen()) +
           std::abs((int)a.getBlue() - (int)b.getBlue());
}

bool isAccent(juce::Colour pixel, juce::Colour accent) { return colourDistance(pixel, accent) <= 36; }

// The pixel in `area` that contrasts most with `ground`: the ink of the text drawn there.
juce::Colour inkIn(const juce::Image& image, juce::Rectangle<int> area, juce::Colour ground) {
    juce::Colour best = ground;
    double bestRatio = 1.0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x) {
            const auto pixel = image.getPixelAt(x, y);
            const double ratio = contrastRatio(pixel, ground);
            if (ratio > bestRatio) {
                bestRatio = ratio;
                best = pixel;
            }
        }
    return best;
}

} // namespace

// Theme-sweep guard for inline editors: the number field's typing box in every theme, at the card height and at the
// drum strip's compact one, with the number selected (as it opens) and with the caret only. Its digits read at 4.5:1
// against the field, and exactly one accent ring shows: the field's own, at the edge, with none inside it.
TEST(ThemeSweepGlyphs, TheNumberFieldEditorShowsOneRingAndReadableDigitsInEveryTheme) {
    juce::MessageManager::getInstance();
    synth::ui::setFocusRingsShownForTest(true);
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const int height : {24, 18}) {
            synth::ui::CardStepper field("Steps");
            field.setLookAndFeel(&env.lookAndFeel());
            field.setTypable(true);
            field.setRange(1, 128, 8);
            field.setValue(12);
            field.setValueText("12");
            field.setSize(80, height);
            field.setVisible(true);
            field.showEditor();
            ASSERT_TRUE(field.isEditing());
            for (const bool selected : {true, false}) {
                if (!selected)
                    field.getTextEditor().moveCaretToEnd();
                const juce::String label =
                    theme.id + (height == 24 ? " card" : " compact") + (selected ? " selected" : " caret");
                const auto image = renderToImage(field);
                if (selected)
                    writeSweepPng("number-field-editor-" + juce::String(height), theme.id, image);
                const auto ground =
                    image.getPixelAt(field.getTextEditor().getX() + 1, field.getTextEditor().getY() + 1);
                const auto ink = inkIn(image, field.getTextEditor().getBounds().reduced(1), ground);
                EXPECT_GE(contrastRatio(ink, ground), kMinTextContrast) << label << ": the digits are hard to read";
                if (!selected) {
                    EXPECT_LT(colourDistance(ink, theme.colors.textPrimary), 120)
                        << label << ": digits not in the text colour";
                }

                const int midY = height / 2;
                const int midX = 40;
                EXPECT_TRUE(isAccent(image.getPixelAt(0, midY), theme.colors.accent) ||
                            isAccent(image.getPixelAt(1, midY), theme.colors.accent))
                    << label << ": the field's own ring shows at its left edge";
                EXPECT_TRUE(isAccent(image.getPixelAt(midX, 0), theme.colors.accent) ||
                            isAccent(image.getPixelAt(midX, 1), theme.colors.accent))
                    << label << ": the field's own ring shows at its top edge";
                for (int d = 2; d < 7; ++d) {
                    EXPECT_FALSE(isAccent(image.getPixelAt(d, midY), theme.colors.accent))
                        << label << ": a second ring inside the first, at x " << d;
                    EXPECT_FALSE(isAccent(image.getPixelAt(midX, d), theme.colors.accent))
                        << label << ": a second ring inside the first, at y " << d;
                }
            }
            field.setLookAndFeel(nullptr);
        }
    }
    synth::ui::setFocusRingsShownForTest(false);
}
