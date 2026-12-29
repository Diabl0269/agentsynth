// IconLibraryTests.cpp
// Headless unit tests for the Agent Synth SVG icon registry (synth::theme::IconLibrary).
// Covers: enum coverage, headless null-fallback, clone independence, tint correctness across
// repeated theme switches, and the BinaryData symbol-naming convention guard.

#include "UI/Theme/IconLibrary.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

#ifdef HAS_FONT_ASSETS
#include "BinaryData.h"
#endif

using synth::theme::Icon;
using synth::theme::IconLibrary;

namespace {

// True when Assets BinaryData is linked (the icons actually load). The headless
// test target links Core, which compiles IconLibrary with HAS_FONT_ASSETS,
// so this is normally true; the #else branch keeps the null-path test meaningful regardless.
constexpr bool kAssetsPresent =
#ifdef HAS_FONT_ASSETS
    true;
#else
    false;
#endif

// Render a Drawable into an ARGB image and report whether any pixel is "close enough" to the
// target colour (ignoring antialiased / transparent edges). Tolerance covers SVG edge blending.
bool imageContainsColour(const juce::Image& img, juce::Colour target, int tol = 24) {
    for (int y = 0; y < img.getHeight(); ++y) {
        for (int x = 0; x < img.getWidth(); ++x) {
            const auto p = img.getPixelAt(x, y);
            if (p.getAlpha() < 200)
                continue; // skip transparent / heavily-blended edge pixels
            if (std::abs((int)p.getRed() - (int)target.getRed()) <= tol &&
                std::abs((int)p.getGreen() - (int)target.getGreen()) <= tol &&
                std::abs((int)p.getBlue() - (int)target.getBlue()) <= tol)
                return true;
        }
    }
    return false;
}

// Snapshot an icon (held by a DrawableButton, per the spec) into an image for pixel inspection.
juce::Image snapshotIcon(const IconLibrary& lib, Icon id) {
    auto drawable = lib.getDrawable(id);
    if (drawable == nullptr)
        return {};

    juce::DrawableButton button("icon", juce::DrawableButton::ImageFitted);
    button.setImages(drawable.get());
    button.setSize(48, 48);
    return button.createComponentSnapshot(button.getLocalBounds());
}

} // namespace

// ---------------------------------------------------------------------------
// 1. AllIconEnumValuesHaveEntry
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, AllIconEnumValuesHaveEntry) {
    IconLibrary lib;
    for (int i = 0; i < (int)Icon::kCount; ++i) {
        auto d = lib.getDrawable(static_cast<Icon>(i));
        if (kAssetsPresent)
            EXPECT_NE(d, nullptr) << "Icon index " << i << " returned null with assets present";
        // With assets absent the contract is simply "no crash"; nullptr is acceptable.
    }
}

// ---------------------------------------------------------------------------
// 2. NullFallbackWhenAssetsAbsent
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, NullFallbackWhenAssetsAbsent) {
#ifndef HAS_FONT_ASSETS
    IconLibrary lib;
    for (int i = 0; i < (int)Icon::kCount; ++i)
        EXPECT_EQ(lib.getDrawable(static_cast<Icon>(i)), nullptr);
    EXPECT_EQ(lib.peekDrawable(Icon::ActionUndo), nullptr);
#else
    // Assets are present in this build; verify the guarded path simply doesn't crash and that
    // peek/get are consistent (both non-null) — the genuine no-asset path is compile-guarded.
    IconLibrary lib;
    EXPECT_NO_THROW({
        auto d = lib.getDrawable(Icon::ActionUndo);
        EXPECT_NE(d, nullptr);
        EXPECT_NE(lib.peekDrawable(Icon::ActionUndo), nullptr);
    });
#endif
}

// ---------------------------------------------------------------------------
// 3. ClonedDrawableIsIndependent
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, ClonedDrawableIsIndependent) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";

    IconLibrary lib;
    auto a = lib.getDrawable(Icon::ActionSave);
    auto b = lib.getDrawable(Icon::ActionSave);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_NE(a.get(), b.get()) << "getDrawable must return distinct owned clones";
}

// ---------------------------------------------------------------------------
// 4. TintColourChangeApplied
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, TintColourChangeApplied) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";

    IconLibrary lib;
    const juce::Colour colour1 = juce::Colours::red;
    const juce::Colour colour2 = juce::Colours::lime; // pure green (0xff00ff00)

    lib.setTintColour(Icon::ActionSettings, colour1);
    {
        auto img = snapshotIcon(lib, Icon::ActionSettings);
        ASSERT_TRUE(img.isValid());
        EXPECT_TRUE(imageContainsColour(img, colour1)) << "First tint colour not present";
    }

    lib.setTintColour(Icon::ActionSettings, colour2);
    {
        auto img = snapshotIcon(lib, Icon::ActionSettings);
        ASSERT_TRUE(img.isValid());
        // The new colour must be present and the OLD colour gone (proves we re-tint from the
        // untinted original, not from an already-red drawable).
        EXPECT_TRUE(imageContainsColour(img, colour2)) << "Second tint colour not present";
        EXPECT_FALSE(imageContainsColour(img, colour1)) << "Stale first-tint colour still present";
    }
}

// ---------------------------------------------------------------------------
// 5. RetintMultipleSwitchesStable
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, RetintMultipleSwitchesStable) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";

    IconLibrary lib;
    const juce::Colour a = juce::Colours::cyan;
    const juce::Colour b = juce::Colours::magenta;

    juce::Colour last;
    for (int i = 0; i < 100; ++i) {
        last = (i % 2 == 0) ? a : b;
        EXPECT_NO_THROW(lib.setTintColour(Icon::ToggleMatrix, last));
    }

    // Final tint (i==99 → odd → magenta) must be the colour that renders.
    auto img = snapshotIcon(lib, Icon::ToggleMatrix);
    ASSERT_TRUE(img.isValid());
    EXPECT_TRUE(imageContainsColour(img, last)) << "Final tint colour not stable after 100 switches";
}

// ---------------------------------------------------------------------------
// 6. SvgBinaryDataNamingConvention
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, SvgBinaryDataNamingConvention) {
#ifdef HAS_FONT_ASSETS
    // JUCE's binary-data name mangler STRIPS hyphens (it does not convert them to underscores),
    // so 'action-undo.svg' becomes BinaryData::actionundo_svg. Guarding the exact symbol catches
    // any future CMake rename that would silently break the IconLibrary lookup table.
    EXPECT_NE(BinaryData::actionundo_svg, nullptr);
    EXPECT_GT(BinaryData::actionundo_svgSize, 0);
    EXPECT_NE(BinaryData::catmodulationfx_svg, nullptr);
    EXPECT_GT(BinaryData::catmodulationfx_svgSize, 0);
#else
    GTEST_SKIP() << "BinaryData not linked in this build";
#endif
}

// ---------------------------------------------------------------------------
// 7. TransportPlayIsScaffolding
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, TransportPlayIsScaffolding) {
    // TransportPlay is in the enum and loads without crashing; it is intentionally not wired to
    // any DrawableButton this phase (compile-level expectation — nothing to assert at runtime
    // beyond a clean load).
    IconLibrary lib;
    EXPECT_NO_THROW({
        auto d = lib.getDrawable(Icon::TransportPlay);
        if (kAssetsPresent)
            EXPECT_NE(d, nullptr);
    });
    static_assert((int)Icon::TransportPlay == 0, "TransportPlay must remain the first enum value");
}

// ---------------------------------------------------------------------------
// 8. WaveformIconsLoadAndAreNonNull
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, WaveformIconsLoadAndAreNonNull) {
    // All four waveform glyph icons must load successfully when assets are present.
    IconLibrary lib;
    const Icon kWaveformIcons[] = {Icon::WaveformSine, Icon::WaveformSaw, Icon::WaveformSquare, Icon::WaveformTriangle};
    for (const auto id : kWaveformIcons) {
        auto d = lib.getDrawable(id);
        if (kAssetsPresent)
            EXPECT_NE(d, nullptr) << "Waveform icon " << (int)id << " returned null with assets present";
        // No assets → nullptr is expected and acceptable (null fallback contract).
    }
}

// ---------------------------------------------------------------------------
// 9. WaveformIconTintStability
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, WaveformIconTintStability) {
    // Repeated setTintColour calls on a waveform icon must always produce the target colour
    // (no tint accumulation from re-tinting an already-tinted drawable).
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";

    IconLibrary lib;
    const juce::Colour colA = juce::Colours::orange;
    const juce::Colour colB = juce::Colours::deepskyblue;

    juce::Colour last;
    for (int i = 0; i < 100; ++i) {
        last = (i % 2 == 0) ? colA : colB;
        EXPECT_NO_THROW(lib.setTintColour(Icon::WaveformSine, last));
    }

    // Final tint (i==99 → odd → deepskyblue) must render correctly.
    auto img = snapshotIcon(lib, Icon::WaveformSine);
    ASSERT_TRUE(img.isValid());
    EXPECT_TRUE(imageContainsColour(img, last)) << "Final tint colour not stable after 100 switches";
}

// ---------------------------------------------------------------------------
// 10. WaveformIconBinaryDataSymbols
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, WaveformIconBinaryDataSymbols) {
    // Verify the exact BinaryData symbol names produced by JUCE's mangler for the four waveform
    // SVG files (hyphens stripped, dot-before-extension becomes '_').
    // 'waveform-sine.svg' → waveformsine_svg, etc.
#ifdef HAS_FONT_ASSETS
    EXPECT_NE(BinaryData::waveformsine_svg, nullptr);
    EXPECT_GT(BinaryData::waveformsine_svgSize, 0);
    EXPECT_NE(BinaryData::waveformsaw_svg, nullptr);
    EXPECT_GT(BinaryData::waveformsaw_svgSize, 0);
    EXPECT_NE(BinaryData::waveformsquare_svg, nullptr);
    EXPECT_GT(BinaryData::waveformsquare_svgSize, 0);
    EXPECT_NE(BinaryData::waveformtriangle_svg, nullptr);
    EXPECT_GT(BinaryData::waveformtriangle_svgSize, 0);
#else
    GTEST_SKIP() << "BinaryData not linked in this build";
#endif
}

// ---------------------------------------------------------------------------
// 11. WaveformIconEnumCountCoversNewIcons
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, WaveformIconEnumCountCoversNewIcons) {
    // kCount's own value is asserted by ActionDetachWindowIconEnumCountAndOrdinal below. The
    // static_assert in IconLibrary.cpp enforces kTable alignment at compile time regardless; this test only spot-
    // checks that appending later entries never shifted the waveform ordinals below.
    // Spot-check ordinal positions of the new waveform icons (shifted +2 by ActionNew at index 6
    // and ThemeToggle at index 13, then +1 more by ActionFeedback at index 9; CatIO is appended
    // after FollowPlayhead so it doesn't shift anything before it).
    EXPECT_EQ((int)Icon::WaveformSine, 25);
    EXPECT_EQ((int)Icon::WaveformSaw, 26);
    EXPECT_EQ((int)Icon::WaveformSquare, 27);
    EXPECT_EQ((int)Icon::WaveformTriangle, 28);
}

// ---------------------------------------------------------------------------
// 12. CatIOIconLoadsAndHasExpectedOrdinal
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, CatIOIconLoadsAndHasExpectedOrdinal) {
    // CatIO is appended after FollowPlayhead (index 40, shifted +1 by ActionFeedback at index 9),
    // immediately before kCount — see the comment on the enum entry for why it isn't grouped next
    // to the other CatXxx values.
    EXPECT_EQ((int)Icon::CatIO, 41);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::CatIO);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "CatIO icon returned null with assets present";
}

// ---------------------------------------------------------------------------
// 13. CatIOBinaryDataSymbol
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, CatIOBinaryDataSymbol) {
    // 'cat-io.svg' -> BinaryData::catio_svg (hyphen stripped, same mangling as every other icon).
#ifdef HAS_FONT_ASSETS
    EXPECT_NE(BinaryData::catio_svg, nullptr);
    EXPECT_GT(BinaryData::catio_svgSize, 0);
#else
    GTEST_SKIP() << "BinaryData not linked in this build";
#endif
}

// ---------------------------------------------------------------------------
// 14. ActionDetachWindowIconEnumCountAndOrdinal (docs/mixer/panel.md)
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, ActionDetachWindowIconEnumCountAndOrdinal) {
    // Appended immediately before kCount, same append-only convention CatIO used -- kCount grows
    // from 42 to 43, and ActionDetachWindow lands at CatIO's old kCount slot (41), now 42.
    // ToolRange, MixerSources, TogglePanel, MixerSplit, ActionDockBack, the seven Timeline/Mixer toolbar glyphs and
    // the top bar's Search glyph, the three clip sizing glyphs and the three Snap mode glyphs were appended after it
    // later, then ClipKeepOnly, ClipReverse, ClipNormalize and MixerAllEqs, so kCount is 66 now.
    EXPECT_EQ((int)Icon::kCount, 66);
    EXPECT_EQ((int)Icon::ActionDetachWindow, 42);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::ActionDetachWindow);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "ActionDetachWindow icon returned null with assets present";
}

// ---------------------------------------------------------------------------
// 15. ActionDetachWindowBinaryDataSymbol
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, ActionDetachWindowBinaryDataSymbol) {
    // 'action-detach-window.svg' -> BinaryData::actiondetachwindow_svg (hyphens stripped, same
    // mangling as every other icon).
#ifdef HAS_FONT_ASSETS
    EXPECT_NE(BinaryData::actiondetachwindow_svg, nullptr);
    EXPECT_GT(BinaryData::actiondetachwindow_svgSize, 0);
#else
    GTEST_SKIP() << "BinaryData not linked in this build";
#endif
}

// ---------------------------------------------------------------------------
// ToolRangeIconEnumOrdinal (the Range edit tool, EditTool::Range)
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, ToolRangeIconEnumOrdinal) {
    // Appended immediately before kCount, like CatIO and ActionDetachWindow, so no existing
    // ordinal moved.
    EXPECT_EQ((int)Icon::ToolRange, 43);
    EXPECT_EQ((int)Icon::ToolDraw, 36);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::ToolRange);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "ToolRange icon returned null with assets present";
#ifdef HAS_FONT_ASSETS
    EXPECT_GT(BinaryData::toolrange_svgSize, 0);
#endif
}

// ---------------------------------------------------------------------------
// MixerSourcesIconEnumOrdinalAndBinaryData (the mixer header's sources badge)
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, MixerSourcesIconEnumOrdinalAndBinaryData) {
    // Appended immediately before kCount, after ToolRange, so no existing ordinal moved.
    EXPECT_EQ((int)Icon::MixerSources, 44);
    EXPECT_EQ((int)Icon::ToolRange, 43);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::MixerSources);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "MixerSources icon returned null with assets present";
#ifdef HAS_FONT_ASSETS
    EXPECT_GT(BinaryData::mixersources_svgSize, 0);
#endif
}

// ---------------------------------------------------------------------------
// MixerSplitIconEnumOrdinalAndBinaryData (the mixer insert list's split row)
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, MixerSplitIconEnumOrdinalAndBinaryData) {
    // Appended immediately before kCount, after TogglePanel, so no existing ordinal moved.
    EXPECT_EQ((int)Icon::MixerSplit, 46);
    EXPECT_EQ((int)Icon::TogglePanel, 45);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::MixerSplit);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "MixerSplit icon returned null with assets present";
#ifdef HAS_FONT_ASSETS
    EXPECT_GT(BinaryData::mixersplit_svgSize, 0);
#endif
}

// ---------------------------------------------------------------------------
// ActionDockBackIconEnumOrdinalAndBinaryData (the detached panel's dock-back button)
// ---------------------------------------------------------------------------
TEST(IconLibraryTest, ActionDockBackIconEnumOrdinalAndBinaryData) {
    // Appended immediately before kCount, after MixerSplit, so no existing ordinal moved.
    EXPECT_EQ((int)Icon::ActionDockBack, 47);
    EXPECT_EQ((int)Icon::MixerSplit, 46);
    EXPECT_EQ((int)Icon::kCount, 66);
    EXPECT_NE((int)Icon::ActionDockBack, (int)Icon::ActionDetachWindow);

    IconLibrary lib;
    auto d = lib.getDrawable(Icon::ActionDockBack);
    if (kAssetsPresent)
        EXPECT_NE(d, nullptr) << "ActionDockBack icon returned null with assets present";
#ifdef HAS_FONT_ASSETS
    EXPECT_GT(BinaryData::actiondockback_svgSize, 0);
#endif
}

// ---------------------------------------------------------------------------
// Multi-role recolour (the toolbar's glyphs)
// ---------------------------------------------------------------------------
namespace {

// Every fill and stroke colour in `d`, recursively.
void collectColours(const juce::Drawable& d, std::vector<juce::Colour>& out) {
    if (auto* shape = dynamic_cast<const juce::DrawableShape*>(&d)) {
        if (shape->getFill().isColour() && !shape->getFill().colour.isTransparent())
            out.push_back(shape->getFill().colour);
        if (shape->getStrokeFill().isColour() && !shape->getStrokeFill().colour.isTransparent())
            out.push_back(shape->getStrokeFill().colour);
    }
    if (auto* composite = dynamic_cast<const juce::DrawableComposite*>(&d))
        for (int i = 0; i < composite->getNumChildren(); ++i)
            collectColours(composite->getChild(i), out);
}

bool isPlaceholder(juce::Colour c) {
    const auto rgb = c.getARGB() | 0xff000000u;
    return rgb == synth::theme::kRoleHue || rgb == synth::theme::kRoleInk || rgb == synth::theme::kRolePaper;
}

const Icon kToolbarIcons[] = {Icon::ToggleLibrary,     Icon::ActionNew,      Icon::ActionSave,   Icon::ActionLoad,
                              Icon::ActionSettings,    Icon::ActionFeedback, Icon::ActionUndo,   Icon::ActionRedo,
                              Icon::ActionAutoArrange, Icon::ToggleMinimap,  Icon::ToggleMatrix, Icon::ToggleAI,
                              Icon::TogglePanel,       Icon::ThemeToggle};

} // namespace

TEST(IconLibraryTest, RoleRecolourMapsEveryPlaceholder) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";
    IconLibrary lib;
    const synth::theme::IconRoleColours roles{juce::Colour(0xffe05020), juce::Colour(0xffe05020).withAlpha(0.45f),
                                              juce::Colour(0xff102030), juce::Colour(0xfff0f0e0)};
    for (const auto icon : kToolbarIcons) {
        auto d = lib.createRecoloured(icon, roles);
        ASSERT_NE(d, nullptr) << (int)icon;
        std::vector<juce::Colour> colours;
        collectColours(*d, colours);
        ASSERT_FALSE(colours.empty()) << (int)icon;
        bool hasHue = false;
        for (const auto c : colours) {
            EXPECT_FALSE(isPlaceholder(c)) << "icon " << (int)icon << " kept " << c.toDisplayString(true);
            hasHue |= (c.getARGB() | 0xff000000u) == (roles.hue.getARGB() | 0xff000000u);
        }
        // Save is the floppy in its own fixed colours.
        EXPECT_TRUE(hasHue || icon == Icon::ActionSave) << "icon " << (int)icon << " has no colour-role shape";
    }
}

TEST(IconLibraryTest, APlainWhiteGlyphRecoloursWholeSoAToolbarButtonCanShowItOnAnyTheme) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";
    IconLibrary lib;
    const auto hue = juce::Colour(0xffe05020);
    for (const auto icon : {Icon::ToolSplit, Icon::ModuleDelete, Icon::ClipKeepOnly, Icon::ClipReverse,
                            Icon::ClipNormalize, Icon::TrackAutomation}) {
        auto d = lib.createRecoloured(icon, {hue, hue, juce::Colours::black, juce::Colours::black});
        ASSERT_NE(d, nullptr) << (int)icon;
        std::vector<juce::Colour> colours;
        collectColours(*d, colours);
        EXPECT_NE(std::count(colours.begin(), colours.end(), hue), 0) << (int)icon;
        EXPECT_EQ(std::count(colours.begin(), colours.end(), juce::Colours::white), 0) << (int)icon;
    }
}

TEST(IconLibraryTest, RoleRecolourAlwaysStartsFromTheOriginal) {
    if (!kAssetsPresent)
        GTEST_SKIP() << "Requires embedded assets";
    IconLibrary lib;
    // Roles that are themselves placeholder colours: a recolour of a recoloured glyph would map them again.
    const synth::theme::IconRoleColours swapped{
        juce::Colour(synth::theme::kRoleInk), juce::Colour(synth::theme::kRoleInk).withAlpha(0.45f),
        juce::Colour(synth::theme::kRolePaper), juce::Colour(synth::theme::kRoleHue)};
    const synth::theme::IconRoleColours plain{juce::Colours::red, juce::Colours::red.withAlpha(0.45f),
                                              juce::Colours::blue, juce::Colours::lime};
    auto first = lib.createRecoloured(Icon::ActionSettings, swapped);
    auto second = lib.createRecoloured(Icon::ActionSettings, plain);
    std::vector<juce::Colour> colours;
    collectColours(*second, colours);
    for (const auto c : colours)
        EXPECT_FALSE(isPlaceholder(c)) << c.toDisplayString(true);

    // Classify-then-write in one pass: the cog (hue) took the ink placeholder colour and its hole (ink)
    // the paper one, with neither re-mapped.
    std::vector<juce::Colour> firstColours;
    collectColours(*first, firstColours);
    int inkCount = 0;
    for (const auto c : firstColours)
        inkCount += (c.getARGB() | 0xff000000u) == synth::theme::kRoleInk ? 1 : 0;
    EXPECT_EQ(inkCount, 1) << "only the cog takes the swapped hue";
}

TEST(IconLibraryTest, TogglePanelIconEnumOrdinalAndBinaryData) {
    // Appended immediately before kCount, after MixerSources, so no existing ordinal moved.
    EXPECT_EQ((int)Icon::TogglePanel, 45);
    EXPECT_EQ((int)Icon::MixerSources, 44);
    IconLibrary lib;
    if (kAssetsPresent)
        EXPECT_NE(lib.getDrawable(Icon::TogglePanel), nullptr);
#ifdef HAS_FONT_ASSETS
    EXPECT_GT(BinaryData::togglepanel_svgSize, 0);
#endif
}
