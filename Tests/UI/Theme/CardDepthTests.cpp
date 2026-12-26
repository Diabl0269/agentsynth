// CardDepthTests.cpp -- what a card paints at each Depth level (docs/layout/theming.md#depth-levels).
//
// Soft is today's card: ReferenceSoftPanel below is a copy of AppLookAndFeel::drawModulePanel as it was before the
// Depth setting reached cards, and Soft must match it pixel for pixel in every built-in theme. Flat only drops light
// and shade; Rich adds a deeper inner shade, the accent seam and a stronger shadow, and no light line along the top.
//
// Images use SoftwareImageType(): the default native image type reads back zeros on a Windows runner.

#include "../../TestWait.h"
#include "../Layout/ChipSweepSupport.h"
#include "../SourceScan.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/CardDepth.h"
#include "UI/Theme/DepthLevel.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace {

using synth::theme::DepthLevel;
using synth::theme::Theme;

constexpr int kHeaderHeight = 24;
constexpr int kW = 200;
constexpr int kH = 120;

// The pre-change drawModulePanel (unselected, not bypassed), kept here as the golden for Soft.
void referenceSoftPanel(juce::Graphics& g, juce::Rectangle<float> bounds, const Theme& theme,
                        const juce::String& title) {
    const auto& c = theme.colors;
    const auto& m = theme.metrics;
    const auto& tr = theme.treatment;
    const float radius = m.cornerRadius;
    auto body = synth::ui::cardBodyRect(bounds);
    if (tr.shadow > 0.0f) {
        for (int i = 3; i >= 1; --i) {
            const float grow = (float)i * 1.5f;
            g.setColour(juce::Colours::black.withAlpha(tr.shadow * 0.13f / (float)i));
            g.fillRoundedRectangle(body.expanded(grow).translated(0.0f, 2.0f + (float)i), radius + grow);
        }
    }
    const auto surfaceCol = c.surface;
    const auto surfaceHiCol = c.surfaceHi;
    {
        juce::Path bodyPath;
        bodyPath.addRoundedRectangle(body, radius);
        g.saveState();
        g.reduceClipRegion(bodyPath);
        if (tr.style == synth::theme::ThemeStyle::Glass) {
            g.setColour(surfaceCol);
            g.fillRect(body);
            const float hAlpha = 0.05f * tr.blur + 0.05f;
            juce::ColourGradient grad(juce::Colours::white.withAlpha(hAlpha), body.getX(), body.getY(),
                                      juce::Colours::transparentWhite, body.getX(),
                                      body.getY() + body.getHeight() * 0.4f, false);
            g.setGradientFill(grad);
            g.fillRect(body);
        } else if (tr.style == synth::theme::ThemeStyle::Textured) {
            juce::ColourGradient grad(surfaceHiCol, body.getX(), body.getY(), surfaceCol.darker(0.1f), body.getX(),
                                      body.getBottom(), false);
            grad.addColour(0.5, surfaceCol);
            g.setGradientFill(grad);
            g.fillRect(body);
            if (tr.texture > 0.0f) {
                const int step = 3;
                for (int xi = (int)body.getX(); xi < (int)body.getRight(); xi += step) {
                    g.setColour(((xi / step) % 2 == 0) ? juce::Colours::white.withAlpha(tr.texture * 0.025f)
                                                       : juce::Colours::black.withAlpha(tr.texture * 0.03f));
                    g.drawVerticalLine(xi, body.getY(), body.getBottom());
                }
            }
        } else {
            juce::ColourGradient grad(surfaceHiCol, body.getX(), body.getY(), surfaceCol, body.getX(), body.getBottom(),
                                      false);
            g.setGradientFill(grad);
            g.fillRect(body);
        }
        g.restoreState();
    }
    {
        auto header = body.withHeight((float)kHeaderHeight);
        juce::Path headerPath;
        headerPath.addRoundedRectangle(header.getX(), header.getY(), header.getWidth(), header.getHeight(), radius,
                                       radius, true, true, false, false);
        if (tr.style == synth::theme::ThemeStyle::Glass)
            g.setColour(juce::Colours::white.withAlpha(0.05f));
        else
            g.setColour(surfaceHiCol);
        g.fillPath(headerPath);
        g.setColour(c.border);
        g.drawHorizontalLine((int)header.getBottom(), header.getX(), header.getRight());
        g.setColour(c.textPrimary);
        g.setFont(juce::Font(juce::FontOptions(theme.type.h2, juce::Font::bold)));
        g.drawText(title, header.withTrimmedLeft(22.0f).withTrimmedRight(10.0f).toNearestInt(),
                   juce::Justification::centredLeft, true);
    }
    g.setColour(c.border);
    g.drawRoundedRectangle(body, radius, m.borderWidth);
}

Theme themeAt(Theme theme, DepthLevel level) {
    theme.treatment.depth = level;
    return theme;
}

juce::Image paintCard(const Theme& theme, const juce::String& title = "Filter") {
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(theme);
    juce::Image image(juce::Image::ARGB, kW, kH, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    lf.drawModulePanel(g, {0.0f, 0.0f, (float)kW, (float)kH}, kHeaderHeight, title, false, false);
    return image;
}

juce::Image paintReference(const Theme& theme, const juce::String& title = "Filter") {
    juce::Image image(juce::Image::ARGB, kW, kH, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    referenceSoftPanel(g, {0.0f, 0.0f, (float)kW, (float)kH}, theme, title);
    return image;
}

int countDifferent(const juce::Image& a, const juce::Image& b) {
    int n = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            n += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return n;
}

float luma(juce::Colour c) { return 0.299f * c.getFloatRed() + 0.587f * c.getFloatGreen() + 0.114f * c.getFloatBlue(); }

double relativeLuminance(juce::Colour c) {
    auto channel = [](float v) { return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126 * channel(c.getFloatRed()) + 0.7152 * channel(c.getFloatGreen()) + 0.0722 * channel(c.getFloatBlue());
}

double contrast(juce::Colour a, juce::Colour b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

TEST(CardDepthTest, SoftIsTodaysCardPixelForPixelInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto soft = themeAt(theme, DepthLevel::Soft);
        EXPECT_EQ(countDifferent(paintCard(soft), paintReference(soft)), 0) << theme.id;
    }
}

TEST(CardDepthTest, FlatDropsLightAndShadeAndDiffersFromSoft) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto flat = paintCard(themeAt(theme, DepthLevel::Flat));
        const auto soft = paintCard(themeAt(theme, DepthLevel::Soft));
        EXPECT_GT(countDifferent(flat, soft), 0) << theme.id << ": Flat is a different look from Soft";

        // No drop shadow: the 2px margin outside the body below the card is untouched, unlike Soft's.
        const int below = kH - 1;
        EXPECT_EQ(flat.getPixelAt(kW / 2, below).getAlpha(), 0) << theme.id << ": no shadow under a Flat card";
        EXPECT_GT(soft.getPixelAt(kW / 2, below).getAlpha(), 0) << theme.id << ": Soft keeps its shadow";

        // A plain fill: the body below the header is one colour top to bottom (no gradient, sheen or striations).
        const int xs[] = {kW / 3, kW / 2, kW - 40};
        const auto top = flat.getPixelAt(xs[0], kHeaderHeight + 8);
        for (int y = kHeaderHeight + 8; y < kH - 6; y += 7)
            for (int x : xs)
                EXPECT_EQ(flat.getPixelAt(x, y), top) << theme.id << " at " << x << "," << y;
    }
}

// Rich adds no light line along a card's top: no row in the first three pixels inside the body's top edge (clear of
// the corners) is lighter than the same row at Soft, in every theme. Nor does the left or right edge get a rim.
TEST(CardDepthTest, RichAddsNoLightLineAlongTheTopOrSides) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto rich = paintCard(themeAt(theme, DepthLevel::Rich));
        const auto soft = paintCard(themeAt(theme, DepthLevel::Soft));
        for (int y = 2; y < 5; ++y)
            for (int x = 20; x < kW - 20; x += 5)
                EXPECT_LE(luma(rich.getPixelAt(x, y)), luma(soft.getPixelAt(x, y)) + 0.002f)
                    << theme.id << ": Rich is lighter than Soft at " << x << "," << y;
        // (A translucent glass body shows the stronger Rich shadow through it, so only an opaque body can be compared
        // pixel for pixel.)
        if (theme.colors.surface.isOpaque()) {
            EXPECT_EQ(rich.getPixelAt(3, kH / 2), soft.getPixelAt(3, kH / 2)) << theme.id;
            EXPECT_EQ(rich.getPixelAt(kW - 4, kH / 2), soft.getPixelAt(kW - 4, kH / 2)) << theme.id;
        }
    }
}

TEST(CardDepthTest, RichShadesTheBottomDeeperAndCastsAStrongerShadow) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto rich = paintCard(themeAt(theme, DepthLevel::Rich));
        const auto soft = paintCard(themeAt(theme, DepthLevel::Soft));
        EXPECT_LT(luma(rich.getPixelAt(kW / 2, kH - 5)), luma(soft.getPixelAt(kW / 2, kH - 5)))
            << theme.id << ": deeper inner shade";
        EXPECT_GT(rich.getPixelAt(kW / 2, kH - 1).getAlpha(), soft.getPixelAt(kW / 2, kH - 1).getAlpha())
            << theme.id << ": stronger drop shadow";
        // The shade leaves the middle of the card alone.
        if (theme.colors.surface.isOpaque())
            EXPECT_EQ(rich.getPixelAt(kW / 2, kH / 2 - 10), soft.getPixelAt(kW / 2, kH / 2 - 10)) << theme.id;
    }
}

TEST(CardDepthTest, RichAccentSeamUnderTheHeaderOnDarkThemesAndNoneOnLight) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto rich = paintCard(themeAt(theme, DepthLevel::Rich));
        const auto soft = paintCard(themeAt(theme, DepthLevel::Soft));
        const int seamY = 2 + kHeaderHeight + 1;
        const auto seam = rich.getPixelAt(kW / 2, seamY);
        const auto plain = soft.getPixelAt(kW / 2, seamY);
        if (theme.isDark) {
            EXPECT_NE(seam, plain) << theme.id;
            // It leans toward the accent: closer to it than the plain card is.
            const auto distance = [&](juce::Colour c) {
                return std::abs((int)c.getRed() - (int)theme.colors.accent.getRed()) +
                       std::abs((int)c.getGreen() - (int)theme.colors.accent.getGreen()) +
                       std::abs((int)c.getBlue() - (int)theme.colors.accent.getBlue());
            };
            EXPECT_LT(distance(seam), distance(plain)) << theme.id;
        } else {
            EXPECT_EQ(seam, plain) << theme.id << ": Daylight Rich stays neutral, no accent wash";
        }
    }
}

TEST(CardDepthTest, DaylightRichAddsNoColourCast) {
    const auto rich = paintCard(themeAt(synth::theme::makeDaylight(), DepthLevel::Rich));
    const auto soft = paintCard(themeAt(synth::theme::makeDaylight(), DepthLevel::Soft));
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            const auto a = rich.getPixelAt(x, y), b = soft.getPixelAt(x, y);
            if (a == b)
                continue;
            // Every changed pixel is a tint of grey/blue-grey: the red channel never exceeds blue (no orange).
            EXPECT_LE((int)a.getRed(), (int)a.getBlue() + 2) << x << "," << y;
        }
}

TEST(CardDepthTest, TheTitleStaysReadableAtEveryLevelInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (int i = 0; i < synth::theme::kDepthLevelCount; ++i) {
            const auto t = themeAt(theme, (DepthLevel)i);
            const auto image = paintCard(t);
            // The header band as painted (rim, seam and shade included) against the title colour, composited on the
            // page.
            for (int x : {10, 60, kW / 2, kW - 12})
                for (int y : {3, 4, 12, 22, 26}) {
                    const auto bg = t.colors.bg0.withAlpha(1.0f).overlaidWith(image.getPixelAt(x, y));
                    EXPECT_GE(contrast(t.colors.textPrimary, bg), 4.5)
                        << t.id << " level " << i << " at " << x << "," << y;
                }
        }
}

TEST(CardDepthTest, MacroAndMixerChromeUseTheSameInnerShadeAndNothingBelowRich) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        for (int i = 0; i < synth::theme::kDepthLevelCount; ++i) {
            const auto t = themeAt(theme, (DepthLevel)i);
            juce::Image image(juce::Image::ARGB, 80, 60, true, juce::SoftwareImageType());
            juce::Graphics g(image);
            g.fillAll(t.colors.surface);
            const auto before = image.createCopy();
            synth::theme::paintCardInnerShade(g, {0.0f, 0.0f, 80.0f, 60.0f}, 0.0f, t);
            if (t.treatment.depth == DepthLevel::Rich)
                EXPECT_GT(countDifferent(before, image), 0) << t.id;
            else
                EXPECT_EQ(countDifferent(before, image), 0) << t.id << ": only Rich paints the shade";
        }
    }
}

// The sibling-gap guard: a card that paints its own chrome must go through the Depth painter, so a new card kind (or a
// column) cannot ship with Soft only. Discovery is by class name; a class that is not a card chrome is exempt with a
// reason.
TEST(CardDepthTest, EveryCardAndColumnPainterUsesTheDepthPainter) {
    const std::map<std::string, std::string> exempt = {
        {"MixerColumnHeader", "the header strip inside a column, not a card"},
    };
    const std::regex painter(R"(\b(Mixer\w*Column\w*|\w*CardComponent)::paint\s*\(\s*juce::Graphics)");
    int found = 0;
    for (const auto& [path, text] : synth::test::source_scan::sourceTexts()) {
        std::smatch m;
        if (path.size() < 4 || path.substr(path.size() - 4) != ".cpp" || !std::regex_search(text, m, painter))
            continue;
        if (exempt.count(m[1].str()) != 0)
            continue;
        ++found;
        EXPECT_NE(text.find("paintCardInnerShade"), std::string::npos)
            << path << ": " << m[1].str() << "::paint draws card chrome without the Depth painter (CardDepth.h)";
    }
    EXPECT_GE(found, 4) << "the macro card and the three mixer columns";
}

// A card never moves under the pointer at any level (a card that shifts on hover also shifts its hit
// area, so the pointer at its bottom edge flickered between hovered and not). The scan covers the module card and the
// macro card, the two cards that were lifted; the next test hovers a real module card at every level.
TEST(CardDepthTest, NoCardMovesOnHoverAtAnyLevel) {
    int found = 0;
    for (const auto& [path, text] : synth::test::source_scan::sourceTexts()) {
        const bool module = path.find("ModuleComponent/ModuleComponent.cpp") != std::string::npos;
        const bool macro = path.find("MacroCardComponent/MacroCardComponent.cpp") != std::string::npos;
        const bool lift = path.find("CardHoverLift") != std::string::npos;
        EXPECT_FALSE(lift) << path << ": the hover lift was removed, do not bring it back";
        if (!module && !macro)
            continue;
        ++found;
        const auto code = synth::test::source_scan::stripComments(text);
        EXPECT_EQ(code.find("CardHoverLift"), std::string::npos) << path;
        EXPECT_EQ(code.find("setTransform"), std::string::npos) << path << ": a card never moves itself on hover";
    }
    EXPECT_EQ(found, 2);
}

TEST(CardDepthTest, AHoveredModuleCardKeepsItsTransformAndBoundsAtEveryLevel) {
    AudioEngine engine;
    GraphEditor editor(engine);
    auto processor = synth::AIStateMapper::createModule("Oscillator");
    ASSERT_NE(processor, nullptr);
    ModuleComponent card(processor.get(), juce::AudioProcessorGraph::NodeID(1), editor);
    card.setBounds(10, 10, 260, 180);
    for (const auto level : {DepthLevel::Flat, DepthLevel::Soft, DepthLevel::Rich}) {
        synth::theme::AppLookAndFeel lf;
        auto theme = synth::theme::makeObsidian();
        theme.treatment.depth = level;
        lf.applyTheme(theme);
        card.setLookAndFeel(&lf);
        const auto before = card.getBounds();
        const auto transformBefore = card.getTransform();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const juce::Point<float> pos(130.0f, 178.0f);
        const juce::MouseEvent event(source, pos, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &card, &card,
                                     juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 0, false);
        card.mouseEnter(event);
        card.mouseMove(event);
        synth::test::flushMessageQueue();
        EXPECT_EQ(card.getBounds(), before) << (int)level;
        EXPECT_TRUE(card.getTransform() == transformBefore) << (int)level << ": hovering moves no card";
        card.mouseExit(event);
        card.setLookAndFeel(nullptr);
    }
}

// A selected card's glow stays inside the card's bounds and the Glass highlight line is not drawn under the outline.
// Regression test for FRO2365: the glow was stroked past the bounds and cut off square at the rounded corner, and the
// white line under the top edge showed as a grey stripe beneath the accent outline.
TEST(CardDepthTest, ASelectedCardPaintsNothingOnTheOuterPixelOfItsBoundsAndNoHighlightLine) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        for (const auto level : {DepthLevel::Flat, DepthLevel::Soft, DepthLevel::Rich}) {
            const auto t = themeAt(theme, level);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(t);
            const auto render = [&lf](bool selected) {
                juce::Image image(juce::Image::ARGB, kW, kH, true, juce::SoftwareImageType());
                juce::Graphics g(image);
                lf.drawModulePanel(g, {0.0f, 0.0f, (float)kW, (float)kH}, kHeaderHeight, "Filter", selected, false);
                return image;
            };
            const auto plain = render(false);
            const auto selected = render(true);
            // Selecting adds the accent outline inside the body and a halo, never anything on the bounds' own edge
            // pixels (that is where a halo wider than the 2 px inset is cut off).
            for (int i = 0; i < kW; ++i) {
                EXPECT_EQ(selected.getPixelAt(i, 0), plain.getPixelAt(i, 0)) << theme.id << " top " << i;
                EXPECT_EQ(selected.getPixelAt(i, kH - 1), plain.getPixelAt(i, kH - 1)) << theme.id << " bottom " << i;
            }
            for (int j = 0; j < kH; ++j) {
                EXPECT_EQ(selected.getPixelAt(0, j), plain.getPixelAt(0, j)) << theme.id << " left " << j;
                EXPECT_EQ(selected.getPixelAt(kW - 1, j), plain.getPixelAt(kW - 1, j)) << theme.id << " right " << j;
            }
        }
    }
}

// ---- Card header chip sweep (bug kinds painted-ignores-own-shape, sibling-gap, focus-ring-box) ----
//
// Every header chip (Dual I/O, Show Scope, Mute, Bypass, Delete), in the four themes at Soft and Rich, unlit, lit,
// hovered, focused by a real click and focused by key: one painted square centred on the header, its glyph centred and
// clear of its border and of the card's top edge, a lit fill that is the same box with and without focus, and no light
// row along the card's top at Rich.

namespace {
// A real card for `type` on a real editor, at a size that holds its header.
struct ChipCard {
    explicit ChipCard(const juce::String& type)
        : processor(synth::AIStateMapper::createModule(type))
        , card(processor.get(), juce::AudioProcessorGraph::NodeID(1), editor) {
        card.setBounds(0, 0, 440, 300);
    }
    AudioEngine engine;
    GraphEditor editor{engine};
    std::unique_ptr<juce::AudioProcessor> processor;
    ModuleComponent card;
};

struct ChipRef {
    juce::Button* button;
    const char* label;
    bool clickable; // a click is harmless (Delete would delete the module)
};

std::vector<ChipRef> headerChips(ModuleComponent& card) {
    std::vector<ChipRef> chips;
    const auto add = [&](juce::Component* c, const char* label, bool clickable) {
        if (auto* b = dynamic_cast<juce::Button*>(c))
            chips.push_back({b, label, clickable});
    };
    for (auto* child : card.getChildren()) {
        const auto id = child->getComponentID();
        if (id == "scopeToggle")
            add(child, "Show Scope", true);
        else if (dynamic_cast<juce::DrawableButton*>(child) != nullptr && child->isVisible()) {
            const auto n = child->getName();
            if (n == "Delete")
                add(child, "Delete", false);
            else if (n == "Bypass" || n == "Mute" || n == "Dual I/O")
                add(child, n == "Bypass" ? "Bypass" : (n == "Mute" ? "Mute" : "Dual I/O"), true);
        }
    }
    return chips;
}

} // namespace

using namespace chipsweep;

namespace {
// A lit chip's accent fill in `image`, inside `chip`: it reaches the chip's edge while unfocused, and while focused the
// ring is the edge and the fill steps in from it by the ring's stroke plus kCardChipFillGap, the same on every side.
void expectLitFillSteps(const juce::Image& image, juce::Rectangle<int> chip, const synth::theme::Theme& theme,
                        bool focused) {
    const float ring = synth::ui::focusRingThickness(theme);
    const auto accent = theme.colors.accent;
    // The ring's own band is left out of the measure, so only the fill (the accent again) is found.
    const int edge = (int)std::ceil(ring); // where the search starts: the fill reaches at least that far in
    const auto inside = chip.reduced(edge);
    const auto fill =
        boxOf(image, inside, [&](int x, int y) { return channelDiff(image.getPixelAt(x, y), accent) <= 6; });
    ASSERT_FALSE(fill.isEmpty()) << "a lit chip shows its fill";
    const int left = fill.getX() - chip.getX();
    const int top = fill.getY() - chip.getY();
    const int right = chip.getRight() - fill.getRight();
    const int bottom = chip.getBottom() - fill.getBottom();
    if (focused) {
        const int step = (int)(ring + synth::ui::kCardChipFillGap);
        for (const int side : {left, top, right, bottom}) {
            EXPECT_GE(side, step) << "the lit fill steps in from the ring";
            EXPECT_LE(side, (int)std::ceil(ring + synth::ui::kCardChipFillGap))
                << "the lit fill stays large: only a thin band separates it from the ring";
        }
        EXPECT_LE(std::abs(left - right), 1) << "the stepped fill stays centred";
        EXPECT_LE(std::abs(top - bottom), 1);
        // The ring itself is the chip's edge, in the accent.
        EXPECT_LE(channelDiff(image.getPixelAt(chip.getX(), chip.getCentreY()), accent), 6)
            << "the ring on the left edge";
        EXPECT_LE(channelDiff(image.getPixelAt(chip.getCentreX(), chip.getY()), accent), 6)
            << "the ring on the top edge";
    } else {
        EXPECT_LE(left, edge) << "an unfocused lit fill reaches the edge";
        EXPECT_LE(top, edge);
        EXPECT_LE(right, edge);
        EXPECT_LE(bottom, edge);
    }
}
} // namespace

// Rich adds no light row along the top of a card (the stray white line), in any theme, as the card itself paints it.
TEST(CardHeaderChipSweepTest, RichAddsNoLightRowAlongACardsTop) {
    const AnimationsOff animationsOff;
    for (const auto& base : synth::theme::builtInThemes()) {
        const auto rows = [&](DepthLevel level) {
            const auto theme = themeAt(base, level);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            ChipCard chipCard("Oscillator");
            auto* card = &chipCard.card;
            card->setLookAndFeel(&lf);
            const auto image = render(*card);
            std::vector<float> lumas;
            for (int y = kBodyTop; y < kBodyTop + 3; ++y)
                for (int x = 30; x < card->getWidth() - 140; x += 6)
                    lumas.push_back(luma(image.getPixelAt(x, y)));
            card->setLookAndFeel(nullptr);
            return lumas;
        };
        const auto rich = rows(DepthLevel::Rich);
        const auto soft = rows(DepthLevel::Soft);
        ASSERT_EQ(rich.size(), soft.size());
        for (size_t i = 0; i < rich.size(); ++i)
            ASSERT_LE(rich[i], soft[i] + 0.002f)
                << base.id << ": Rich paints a lighter pixel along the top (" << i << ")";
    }
}

// Every header chip is the same painted square centred on the header (focused or not: the ring is its own edge), its
// glyph centred and clear of its border, and a lit fill that reaches the edge, stepping in from the ring while focused.
TEST(CardHeaderChipSweepTest, EveryHeaderChipIsOneCentredSquareInEveryStateAndTheme) {
    const AnimationsOff animationsOff;
    int checked = 0;
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto level : {DepthLevel::Soft, DepthLevel::Rich}) {
            const auto theme = themeAt(base, level);
            for (const juce::String type : {"Oscillator", "Noise"}) {
                SCOPED_TRACE(base.id.toStdString() + " " + (level == DepthLevel::Rich ? "Rich " : "Soft ") +
                             type.toStdString());
                synth::theme::AppLookAndFeel lf;
                lf.applyTheme(theme);
                ChipCard chipCard(type);
                auto* card = &chipCard.card;
                card->setLookAndFeel(&lf);
                Window window(*card);
                const auto chips = headerChips(*card);
                ASSERT_GE(chips.size(), 3u) << "delete, bypass and at least one more";
                // The sweep measures painting. A click would run the chip's action (Show Scope grows the card on a fade
                // that outlives the render), so each state is measured on a card that stays as it was built.
                for (const auto& chip : chips)
                    chip.button->onClick = nullptr;

                std::optional<juce::Point<float>> squareSize;
                for (const auto& chip : chips) {
                    SCOPED_TRACE(chip.label);
                    rest(*chip.button);
                    chip.button->setVisible(false);
                    const auto baseline = render(*card);
                    chip.button->setVisible(true);
                    const auto area = chip.button->getBounds();
                    for (const auto state :
                         {State::Unlit, State::Lit, State::Hover, State::ClickFocused, State::KeyFocused}) {
                        SCOPED_TRACE(name(state));
                        if (state == State::Lit && !chip.button->getClickingTogglesState())
                            continue; // Delete is not a toggle
                        rest(*chip.button);
                        drive(*chip.button, state, window, chip.clickable);
                        const auto image = render(*card);
                        const bool focused = state == State::ClickFocused || state == State::KeyFocused;
                        const auto changed = [&](int x, int y) {
                            return channelDiff(image.getPixelAt(x, y), baseline.getPixelAt(x, y)) > 3;
                        };
                        // The painted chip: everything it changes. The ring is the chip's own edge, so a focused chip
                        // is the same 18 px square as an unfocused one.
                        // (a click that runs the chip's action, Bypass, repaints the card around it, so only the chip's
                        // own square and its edge are read)
                        const auto reach =
                            area.withSizeKeepingCentre(synth::ui::kCardChipSide + 2, synth::ui::kCardChipSide + 2);
                        const auto box = boxOf(image, reach, changed);
                        ASSERT_FALSE(box.isEmpty());
                        {
                            EXPECT_GE(box.getWidth(), synth::ui::kCardChipSide - 1);
                            EXPECT_LE(box.getWidth(), synth::ui::kCardChipSide + 2) << "the chip is one 18 px square";
                            EXPECT_GE(box.getHeight(), synth::ui::kCardChipSide - 1);
                            EXPECT_LE(box.getHeight(), synth::ui::kCardChipSide + 2);
                            EXPECT_NEAR(centreOf(box).y, (float)kHeaderCentreY, 1.0f) << "centred on the header";
                            EXPECT_NEAR(centreOf(box).x, centreOf(area).x, 1.0f);
                            EXPECT_GT(box.getY(), kBodyTop) << "the chip stays off the card's top edge";
                            if (!squareSize)
                                squareSize = juce::Point<float>((float)box.getWidth(), (float)box.getHeight());
                            EXPECT_NEAR((float)box.getWidth(), squareSize->x, 2.0f) << "every chip is the same shape";
                            EXPECT_NEAR((float)box.getHeight(), squareSize->y, 2.0f);
                        }
                        // The glyph: what differs from the chip's own fill inside the chip, less its border.
                        if (state == State::Unlit || state == State::Lit) {
                            const auto inner = box.reduced(2);
                            const auto fill = dominantColour(image, inner);
                            const auto glyph = boxOf(image, inner, [&](int x, int y) {
                                return channelDiff(image.getPixelAt(x, y), fill) > 40;
                            });
                            ASSERT_FALSE(glyph.isEmpty()) << "a glyph is drawn";
                            EXPECT_NEAR(centreOf(glyph).x, centreOf(box).x, 1.0f) << "glyph centred in the chip";
                            EXPECT_NEAR(centreOf(glyph).y, centreOf(box).y, 1.0f);
                            EXPECT_GE(glyph.getX(), box.getX() + 2) << "glyph clear of the chip border";
                            EXPECT_GE(glyph.getY(), box.getY() + 2);
                            EXPECT_LE(glyph.getRight(), box.getRight() - 2);
                            EXPECT_LE(glyph.getBottom(), box.getBottom() - 2);
                            EXPECT_GT(glyph.getY(), kBodyTop + 1) << "glyph clear of the card's top edge";
                        }
                        // A lit fill reaches the chip's edge; with the ring it steps in from it (the ring is the edge).
                        if (chip.button->getClickingTogglesState() &&
                            (state == State::Lit || state == State::ClickFocused || state == State::KeyFocused)) {
                            expectLitFillSteps(image, synth::ui::cardChipIn(area).toNearestInt(), theme, focused);
                            if (focused)
                                EXPECT_TRUE(chip.button->hasKeyboardFocus(false) ||
                                            synth::ui::showsFocusRing(*chip.button));
                        }
                        // Focused and lit (the last state), the glyph stays inside the stepped fill. The glyph is what
                        // changes when the button's images are swapped for an empty one.
                        auto* drawn = dynamic_cast<juce::DrawableButton*>(chip.button);
                        if (state == State::KeyFocused && drawn != nullptr && drawn->getToggleState()) {
                            juce::DrawableComposite noGlyph;
                            drawn->setImages(&noGlyph, &noGlyph, &noGlyph, &noGlyph, &noGlyph, &noGlyph, &noGlyph,
                                             &noGlyph);
                            const auto bare = render(*card);
                            const auto square = synth::ui::cardChipIn(area).toNearestInt();
                            const auto glyph = boxOf(image, square, [&](int x, int y) {
                                return channelDiff(image.getPixelAt(x, y), bare.getPixelAt(x, y)) > 40;
                            });
                            const int step =
                                (int)std::ceil(synth::ui::focusRingThickness(theme) + synth::ui::kCardChipFillGap);
                            ASSERT_FALSE(glyph.isEmpty());
                            EXPECT_TRUE(square.reduced(step).contains(glyph))
                                << "the glyph overhangs the stepped fill: " << glyph.toString().toStdString();
                        }
                        ++checked;
                    }
                    rest(*chip.button);
                }
                card->setLookAndFeel(nullptr);
            }
        }
    EXPECT_GT(checked, 100);
}

// The Dual I/O glyph reports its SVG viewBox as its bounds (so it is centred by its design box, not by its dots), and
// the button fits it into the chip's glyph area, centred.
TEST(CardHeaderChipSweepTest, TheDualIOGlyphReportsItsViewBox) {
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeObsidian());
    const auto icon = lf.getIcon(synth::theme::Icon::ModuleDualIO);
    ASSERT_NE(icon, nullptr);
    const auto viewBox = synth::ui::withViewBoxBounds(*icon);
    const auto bounds = viewBox->getDrawableBounds();
    EXPECT_NEAR(bounds.getX(), 0.0f, 0.01f);
    EXPECT_NEAR(bounds.getY(), 0.0f, 0.01f);
    EXPECT_NEAR(bounds.getWidth(), 24.0f, 0.01f);
    EXPECT_NEAR(bounds.getHeight(), 24.0f, 0.01f);
}

// Regression test for FRO3010: a drawn chip glyph stayed larger than the header's other glyphs on a light theme.
TEST(CardHeaderChipSweepTest, ADrawnGlyphIsNoWiderThanTheSteppedFillAtRest) {
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeDaylight());
    synth::ui::CardIconToggle toggle(synth::ui::CardIconToggle::Glyph::scope, "Show Scope", "scope");
    toggle.setLookAndFeel(&lf);
    toggle.setSize(synth::ui::kCardChipSide, synth::ui::kCardChipSide);
    constexpr float kScale = 8.0f;
    const auto image = toggle.createComponentSnapshot(toggle.getLocalBounds(), true, kScale);
    // The trace starts at the glyph area's left edge, on the mid line: find its first inked column past the 1px edge.
    int x = (int)(2.0f * kScale);
    while (x < image.getWidth() / 2 &&
           image.getPixelAt(x, image.getHeight() / 2) == image.getPixelAt(x, image.getHeight() / 4))
        ++x;
    // The stroke reaches 0.65px past the area's edge, which is the ring and gap in from the chip.
    const float inset = synth::ui::focusRingThickness(synth::theme::makeDaylight()) + synth::ui::kCardChipFillGap;
    EXPECT_GE((float)x / kScale, inset - 1.0f);
    toggle.setLookAndFeel(nullptr);
}

// The chips laid over a picture's row (the Filter's Show Response and Show Spectrum, the Parametric EQ's Show Spectrum
// and Open EQ Window) are the same chip: the painted 18 px square, and a lit fill that steps in from the ring while
// focused, in every theme.
TEST(CardHeaderChipSweepTest, APictureChipsLitFillStepsInFromItsRingWhileFocused) {
    const AnimationsOff animationsOff;
    int checked = 0;
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto level : {DepthLevel::Soft, DepthLevel::Rich}) {
            const auto theme = themeAt(base, level);
            for (const juce::String type : {"Filter", "Parametric EQ"}) {
                SCOPED_TRACE(base.id.toStdString() + " " + (level == DepthLevel::Rich ? "Rich " : "Soft ") +
                             type.toStdString());
                synth::theme::AppLookAndFeel lf;
                lf.applyTheme(theme);
                ChipCard chipCard(type);
                auto* card = &chipCard.card;
                card->setLookAndFeel(&lf);
                Window window(*card);
                int chips = 0;
                for (auto* child : card->getChildren()) {
                    auto* toggle = dynamic_cast<synth::ui::CardIconToggle*>(child);
                    if (toggle == nullptr || toggle->getComponentID() == "scopeToggle" || !toggle->isVisible())
                        continue;
                    ++chips;
                    toggle->onClick =
                        nullptr; // a click would fold the picture or open a window; only painting is measured
                    SCOPED_TRACE(toggle->getTitle());
                    const auto area = toggle->getBounds();
                    EXPECT_EQ(area.getWidth(), synth::ui::kCardChipComponentSide);
                    for (const auto state : {State::Lit, State::ClickFocused, State::KeyFocused}) {
                        SCOPED_TRACE(name(state));
                        rest(*toggle);
                        drive(*toggle, state, window, toggle->getClickingTogglesState());
                        toggle->setToggleState(true, juce::dontSendNotification);
                        render(*card); // the first paint registers the easers; the next reads them settled
                        synth::ui::ButtonStateEase::stepAllForTest(1.0f);
                        expectLitFillSteps(render(*card), synth::ui::cardChipIn(area).toNearestInt(), theme,
                                           state != State::Lit);
                        ++checked;
                    }
                    rest(*toggle);
                }
                EXPECT_GE(chips, 2) << "a picture card has two chips over its picture";
                card->setLookAndFeel(nullptr);
            }
        }
    EXPECT_GT(checked, 30);
}

// ---- Clear space inside the card's border (bug kinds focus-ring-box, container-clip-cuts-child) ----
//
// Regression test for FRO2738: the Delete chip overlapped the card's rounded corner, the header chips touched the
// selected card's inner ring and the jacks nearly did.

namespace {
// How far inside the card body's edge the point `p` is, following the rounded corners.
float depthInsideBody(juce::Point<float> p, juce::Rectangle<float> body, float radius) {
    const float dx = std::min(p.x - body.getX(), body.getRight() - p.x);
    const float dy = std::min(p.y - body.getY(), body.getBottom() - p.y);
    if (dx < radius && dy < radius)
        return radius - std::hypot(radius - dx, radius - dy);
    return std::min(dx, dy);
}

// The least depth inside the body over the outline of the rounded square `chip`.
float shallowestDepth(juce::Rectangle<float> chip, float corner, juce::Rectangle<float> body, float radius) {
    float least = 1.0e9f;
    for (int i = 0; i < 360; ++i) {
        const float a = juce::MathConstants<float>::twoPi * (float)i / 360.0f;
        const juce::Point<float> dir{std::cos(a), std::sin(a)};
        const auto corners = chip.reduced(corner);
        const juce::Point<float> p{(dir.x >= 0 ? corners.getRight() : corners.getX()) + dir.x * corner,
                                   (dir.y >= 0 ? corners.getBottom() : corners.getY()) + dir.y * corner};
        least = std::min(least, depthInsideBody(p, body, radius));
    }
    return least;
}
} // namespace

// Every header chip, in every theme and depth, stands at least kFocusFillGap clear of the card's outline (stroke
// included), the Delete chip's rounded corner too; so does the outer edge of every jack dot.
TEST(CardHeaderChipSweepTest, ChipsTrashAndJacksStandClearOfTheCardOutline) {
    const AnimationsOff animationsOff;
    constexpr float kStrokeHalf = 0.75f; // the selected card's 1.5 px outline, the widest
    int checked = 0;
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto level : {DepthLevel::Soft, DepthLevel::Rich}) {
            const auto theme = themeAt(base, level);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            ChipCard chipCard("Oscillator");
            auto* card = &chipCard.card;
            card->setLookAndFeel(&lf);
            const auto body = synth::ui::cardBodyRect(card->getLocalBounds().toFloat());
            const auto chips = headerChips(*card);
            ASSERT_GE(chips.size(), 4u) << "delete, bypass, mute and one more at least";
            for (const auto& chip : chips) {
                const auto rect = synth::ui::cardChipIn(chip.button->getBounds());
                EXPECT_GE(shallowestDepth(rect, synth::ui::kCardChipCorner, body, theme.metrics.cornerRadius) -
                              kStrokeHalf,
                          synth::ui::kFocusFillGap)
                    << base.id << " " << chip.label << " is too close to the card's outline";
                ++checked;
            }
            for (const bool isInput : {true, false}) {
                const float centreX = (float)synth::ui::jackCentreX(card->getWidth(), isInput);
                const float edge = isInput ? centreX - 5.0f - body.getX() : body.getRight() - (centreX + 5.0f);
                EXPECT_GE(edge - kStrokeHalf, synth::ui::kFocusFillGap) << base.id << " jack dot too close";
            }
            card->setLookAndFeel(nullptr);
        }
    EXPECT_GE(checked, 40);
}

// The focused chip's painted ring (measured in the rendered card, not computed) stands at least 1 px clear of the
// card's border on all four sides and is the chip's own edge: no gap outside the chip, in every built-in theme, Soft
// and Rich, selected and not, unlit and lit, focused by click and by key. Regression test for FRO2856: the ring
// stood 3.5 px outside the chip and ran into the selected card's border.
TEST(CardHeaderChipSweepTest, AFocusedChipsRingIsItsOwnEdgeAndClearOfTheCardBorderInEveryThemeAndSelection) {
    const AnimationsOff animationsOff;
    int checked = 0;
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto level : {DepthLevel::Soft, DepthLevel::Rich})
            for (const bool selected : {false, true}) {
                const auto theme = themeAt(base, level);
                SCOPED_TRACE(base.id.toStdString() + (level == DepthLevel::Rich ? " Rich" : " Soft") +
                             (selected ? " selected" : " unselected"));
                synth::theme::AppLookAndFeel lf;
                lf.applyTheme(theme);
                ChipCard chipCard("Oscillator");
                auto* card = &chipCard.card;
                card->setLookAndFeel(&lf);
                if (selected)
                    chipCard.editor.setSelectedNodes({juce::AudioProcessorGraph::NodeID(1)});
                Window window(*card);
                const auto body = synth::ui::cardBodyRect(card->getLocalBounds().toFloat());
                const auto chips = headerChips(*card);
                for (const auto& chip : chips)
                    chip.button->onClick = nullptr;
                for (const auto& chip : chips) {
                    SCOPED_TRACE(chip.label);
                    rest(*chip.button);
                    chip.button->setVisible(false);
                    const auto baseline = render(*card);
                    chip.button->setVisible(true);
                    const auto area = chip.button->getBounds();
                    for (const auto state : {State::ClickFocused, State::KeyFocused}) {
                        SCOPED_TRACE(name(state));
                        rest(*chip.button);
                        drive(*chip.button, state, window, chip.clickable);
                        const auto image = render(*card);
                        const auto reach =
                            area.withSizeKeepingCentre(synth::ui::kCardChipSide + 2, synth::ui::kCardChipSide + 2);
                        const auto box = boxOf(image, reach, [&](int x, int y) {
                            return channelDiff(image.getPixelAt(x, y), baseline.getPixelAt(x, y)) > 3;
                        });
                        ASSERT_FALSE(box.isEmpty());
                        const auto chipBox = synth::ui::cardChipIn(area).toNearestInt();
                        // The ring is the chip's edge: nothing is painted outside the chip's square.
                        EXPECT_GE(box.getX(), chipBox.getX() - 1);
                        EXPECT_GE(box.getY(), chipBox.getY() - 1);
                        EXPECT_LE(box.getRight(), chipBox.getRight() + 1);
                        EXPECT_LE(box.getBottom(), chipBox.getBottom() + 1);
                        EXPECT_LE(
                            channelDiff(image.getPixelAt(chipBox.getX(), chipBox.getCentreY()), theme.colors.accent), 6)
                            << "the ring stands on the chip's own edge";
                        // The painted ring is within the chip's square (above), which stands at least 1 px clear of the
                        // card's 1.5 px border on every side, the Delete corner included.
                        EXPECT_GE(shallowestDepth(chipBox.toFloat(), synth::ui::kCardChipCorner, body,
                                                  theme.metrics.cornerRadius) -
                                      0.75f,
                                  1.0f)
                            << "the ring runs into the card's border";
                        ++checked;
                    }
                    rest(*chip.button);
                }
                card->setLookAndFeel(nullptr);
            }
    EXPECT_GE(checked, 150);
}

// A selected card draws one outline: just inside it (where an inner ring once ran) the pixels are the unselected
// card's, in every theme and depth.
TEST(CardDepthTest, ASelectedCardPaintsOneBorderOnly) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto level : {DepthLevel::Flat, DepthLevel::Soft, DepthLevel::Rich}) {
            const auto t = themeAt(theme, level);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(t);
            const auto render = [&lf](bool selected) {
                juce::Image image(juce::Image::ARGB, kW, kH, true, juce::SoftwareImageType());
                juce::Graphics g(image);
                lf.drawModulePanel(g, {0.0f, 0.0f, (float)kW, (float)kH}, kHeaderHeight, "Filter", selected, false);
                return image;
            };
            const auto plain = render(false);
            const auto selected = render(true);
            // The outline is 1.5 px on the body edge (kCardBodyInset), so x 1..2 hold it; the next columns are the
            // card's own surface, left and right, in the body below the header.
            for (int j = kHeaderHeight + 6; j < kH - 24; ++j)
                for (const int i : {3, 4, kW - 5, kW - 4})
                    EXPECT_EQ(selected.getPixelAt(i, j), plain.getPixelAt(i, j))
                        << theme.id << " a second ring at " << i << "," << j;
        }
}
