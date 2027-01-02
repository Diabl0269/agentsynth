// Menu corner tests: the popup menu window must be non-opaque and the background drawn by
// AppLookAndFeel must leave its rounded corners fully transparent in every built-in theme.
// Images use SoftwareImageType because the platform default reads back zeros on the Windows CI.
//
// DestructiveRow: a row that deletes or removes looks like one in every menu and popover (readable red words at rest
// and on hover in every theme, a line above), and no deleting row is added without the shared helper.

#include "../SourceScan.h"
#include "ThemeSweep/ThemeSweepSupport.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/PopoverTheme.h"
#include "UI/Theme/ReadableText.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace {

using synth::theme::AppLookAndFeel;

constexpr int kWidth = 120;
constexpr int kHeight = 80;

TEST(MenuCornerTests, MenuBackgroundColourLeavesTheWindowNonOpaque) {
    // JUCE's menu window is opaque and white-filled exactly when this colour is opaque.
    for (const auto& theme : synth::theme::builtInThemes()) {
        AppLookAndFeel laf;
        laf.applyTheme(theme);
        EXPECT_FALSE(laf.findColour(juce::PopupMenu::backgroundColourId).isOpaque()) << theme.name;
    }
}

TEST(MenuCornerTests, BackgroundCornersAreTransparentAndInteriorIsOpaque) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        AppLookAndFeel laf;
        laf.applyTheme(theme);
        juce::Image img(juce::Image::ARGB, kWidth, kHeight, true, juce::SoftwareImageType());
        {
            juce::Graphics g(img);
            laf.drawPopupMenuBackground(g, kWidth, kHeight);
        }
        for (const auto& corner : {juce::Point<int>(0, 0), juce::Point<int>(kWidth - 1, 0),
                                   juce::Point<int>(0, kHeight - 1), juce::Point<int>(kWidth - 1, kHeight - 1)})
            EXPECT_EQ(img.getPixelAt(corner.x, corner.y).getAlpha(), 0) << theme.name;
        // A "glass" theme's translucent surface is backed, so the panel behind never reads through the rows.
        EXPECT_EQ(img.getPixelAt(kWidth / 2, kHeight / 2).getAlpha(), 255) << theme.name;
    }
}

TEST(MenuCornerTests, SectionHeaderTextIsLegibleOnTheMenuBackgroundInEveryTheme) {
    // addSectionHeader titles (Drum Kit pad menu, cable menu, ...) use headerTextColourId; JUCE's fixed default
    // is unreadable on a light menu surface.
    for (const auto& theme : synth::theme::builtInThemes()) {
        AppLookAndFeel laf;
        laf.applyTheme(theme);
        const auto bg = laf.findColour(juce::PopupMenu::backgroundColourId);
        const auto header = laf.findColour(juce::PopupMenu::headerTextColourId);
        EXPECT_GE(synth::test::theme_sweep::contrastRatio(header, bg), synth::test::theme_sweep::kMinTextContrast)
            << theme.name;
    }
}

} // namespace

namespace {

using synth::ui::kDestructiveRowMarker;

// The rows of `menu` as one letter each: '-' a line, 'D' a destructive row, 'r' any other.
juce::String shapeOf(const juce::PopupMenu& menu) {
    juce::String shape;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
        const auto& item = it.getItem();
        shape << (item.isSeparator ? "-" : item.colour == kDestructiveRowMarker ? "D" : "r");
    }
    return shape;
}

juce::Image paintMenuRow(synth::theme::AppLookAndFeel& look, bool highlighted) {
    juce::Image image(juce::Image::ARGB, 160, 22, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    look.drawPopupMenuBackground(g, 160, 22);
    const auto marker = kDestructiveRowMarker;
    look.drawPopupMenuItem(g, {0, 0, 160, 22}, false, true, highlighted, false, false, "Delete", {}, nullptr, &marker);
    return image;
}

bool containsColour(const juce::Image& image, juce::Colour wanted) {
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) {
            const auto c = image.getPixelAt(x, y);
            if (std::abs(c.getRed() - wanted.getRed()) <= 6 && std::abs(c.getGreen() - wanted.getGreen()) <= 6 &&
                std::abs(c.getBlue() - wanted.getBlue()) <= 6)
                return true;
        }
    return false;
}

// Menu rows starting "Delete" or "Remove" that delete nothing.
const std::set<std::string> kKeepsEverything{"Remove from Macro", "Remove Selection from Macro",
                                             "Remove from favourites"};

// The deleting rows in `code` that do not go through the shared helper.
std::vector<std::string> unmarkedDeletingRows(const std::string& code) {
    std::vector<std::string> found;
    const std::regex literal("\"((?:Delete|Remove)[^\"]*)\"");
    // A row added straight to a menu: every deleting literal up to the end of the words (a `;` or a lambda's `{`).
    const std::regex plain("\\baddItem\\s*\\([^;{]*");
    for (std::sregex_iterator it(code.begin(), code.end(), plain), end; it != end; ++it) {
        const auto call = it->str();
        for (std::sregex_iterator word(call.begin(), call.end(), literal); word != end; ++word)
            if (!kKeepsEverything.count((*word)[1].str()))
                found.push_back((*word)[1].str());
    }
    // A named item must be handed to the helper; a file's own add() wrapper and a popover row must mention it.
    const std::regex named("PopupMenu::Item\\s+(\\w+)\\s*\\([^;{]*?\"((?:Delete|Remove)[^\"]*)\"");
    for (std::sregex_iterator it(code.begin(), code.end(), named), end; it != end; ++it)
        if (!std::regex_search(
                code, std::regex("(?:addDestructiveItem|destructiveItem)\\s*\\([^;]*\\b" + (*it)[1].str() + "\\b")))
            found.push_back((*it)[2].str());
    const std::regex wrapped("(?:\\badd\\s*\\(|Row>\\s*\\()\\s*\"((?:Delete|Remove)[^\"]*)\"([^;]*)");
    for (std::sregex_iterator it(code.begin(), code.end(), wrapped), end; it != end; ++it) {
        const bool popoverRow = it->str().rfind("Row>", 0) == 0;
        const bool marked = popoverRow ? (*it)[2].str().find("true") != std::string::npos
                                       : code.find("addDestructiveItem") != std::string::npos;
        if (!marked)
            found.push_back((*it)[1].str());
    }
    return found;
}

} // namespace

TEST(DestructiveRow, TheRedReadsAtRestAndOnHoverInEveryThemeAndInPopovers) {
    for (const auto& base : synth::theme::builtInThemes()) {
        for (const auto& theme : {base, synth::theme::popoverThemeOf(base)}) {
            const auto ground = synth::theme::windowBackgroundFor(theme);
            const auto hovered = ground.overlaidWith(synth::ui::destructiveHoverFill(theme));
            const auto ink = synth::ui::destructiveInk(theme);
            EXPECT_GE(synth::theme::contrastBetween(ink, ground), 4.5) << base.name;
            EXPECT_GE(synth::theme::contrastBetween(ink, hovered), 4.5) << base.name;
            EXPECT_GT(ink.getFloatRed(), ink.getFloatBlue()) << base.name << ": still a red";
        }
    }
}

TEST(DestructiveRow, TheMenuDrawsItsWordsRedAndItsHighlightRedInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel look;
        look.applyTheme(theme);
        EXPECT_TRUE(containsColour(paintMenuRow(look, false), synth::ui::destructiveInk(theme))) << theme.name;
        const auto expected =
            synth::theme::windowBackgroundFor(theme).overlaidWith(synth::ui::destructiveHoverFill(theme));
        EXPECT_TRUE(containsColour(paintMenuRow(look, true), expected)) << theme.name;
    }
}

TEST(DestructiveRow, ALineSitsAboveTheFirstDestructiveRowOnly) {
    juce::PopupMenu menu;
    menu.addItem(1, "Split");
    synth::ui::addDestructiveItem(menu, 2, "Delete");
    synth::ui::addDestructiveItem(menu, 3, "Delete and close gap");
    EXPECT_EQ(shapeOf(menu), "r-DD");

    juce::PopupMenu lined;
    lined.addItem(1, "Rename");
    lined.addSeparator();
    synth::ui::addDestructiveItem(lined, "Delete", [] {}, false);
    EXPECT_EQ(shapeOf(lined), "r-D") << "never two lines";

    juce::PopupMenu alone;
    synth::ui::addDestructiveItem(alone, 1, "Delete");
    EXPECT_EQ(shapeOf(alone), "D") << "no line at the top of a menu";
}

TEST(DestructiveRow, TheScanCatchesAPlainDeletingRow) {
    EXPECT_EQ(unmarkedDeletingRows("menu.addItem(3, \"Delete\");").size(), 1u);
    EXPECT_EQ(unmarkedDeletingRows("m.addItem(n > 1 ? \"Remove this\" : \"Hide\", [] {});").size(), 1u);
    EXPECT_EQ(unmarkedDeletingRows("juce::PopupMenu::Item gone(\"Delete x\"); menu.addItem(gone);").size(), 1u);
    EXPECT_TRUE(
        unmarkedDeletingRows("juce::PopupMenu::Item gone(\"Delete x\"); addDestructiveItem(menu, gone);").empty());
    EXPECT_TRUE(unmarkedDeletingRows("synth::ui::addDestructiveItem(menu, 3, \"Delete\");").empty());
}

TEST(DestructiveRow, EveryDeletingRowGoesThroughTheSharedHelper) {
    for (const auto& [path, code] : synth::test::source_scan::sourceTexts()) {
        if (path.rfind("Source/UI/", 0) != 0 || !synth::test::source_scan::mentionsAny(code, {"\"Delete", "\"Remove"}))
            continue;
        for (const auto& words : unmarkedDeletingRows(code))
            ADD_FAILURE() << path << ": \"" << words
                          << "\" deletes: add it with synth::ui::addDestructiveItem (UI/Layout/DestructiveRow.h), "
                             "or list it in kKeepsEverything if it deletes nothing";
    }
}
