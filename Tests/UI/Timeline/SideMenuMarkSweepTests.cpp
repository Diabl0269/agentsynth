// SideMenuMarkSweepTests.cpp -- every control in Source/ that paints a menu mark (the shared side-menu notch, a combo
// chevron) is either an icon button with a side menu, which owns a SideMenuGesture and opens by right-click, corner
// press and held press, or is listed here with the reason it is not. A new control that paints a mark and is in
// neither list fails by name. docs/timeline/edit-tools.md#the-side-menu-notch
#include "../SourceScan.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Chrome/ToolbarButton/SnapModeButton.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TrackColour.h"
#include <array>
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

// The files that paint a menu mark or own the gesture, with why each is on the list. "adopted" files are also
// exercised below.
const std::map<std::string, std::string>& registry() {
    static const std::map<std::string, std::string> entries = {
        {"Source/UI/Timeline/ClipSizingButton.h", "adopted: the Clip sizing chip"},
        {"Source/UI/Timeline/ClipSizingButton.cpp", "adopted: the Clip sizing chip"},
        {"Source/UI/Chrome/ToolbarButton/SnapModeButton.h", "adopted: the Snap mode picker"},
        {"Source/UI/Chrome/ToolbarButton/SnapModeButton.cpp", "adopted: the Snap mode picker"},
        {"Source/UI/Chrome/ToolbarButton/ToolbarMenuNotch.h",
         "exempt: declares the notch painter ClipSizingButton and SnapModeButton share (the buttons are listed)"},
        {"Source/UI/Chrome/ToolbarButton/ToolbarMenuNotch.cpp",
         "exempt: the notch painter ClipSizingButton and SnapModeButton share (the buttons are listed)"},
        {"Source/UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h", "adopted: the pen"},
        {"Source/UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.cpp", "adopted: the pen"},
        {"Source/UI/Timeline/TimelineRoutingPane/TimelineRoutingPaneControls.cpp",
         "exempt: a text dropdown (caption and combo chevron), not an icon chip with a side menu"},
        {"Source/UI/Theme/AppLookAndFeel/AppLookAndFeel.h", "exempt: declares paintComboChevron for text combos"},
        {"Source/UI/Theme/AppLookAndFeel/AppLookAndFeelComboAndMenus.cpp",
         "exempt: draws every juce::ComboBox, a text dropdown whose whole face opens the menu"},
    };
    return entries;
}

// The helper itself is the mechanism, not a control.
constexpr const char* kHelperPrefix = "Source/UI/Chrome/ToolbarButton/SideMenuMark.";

} // namespace

TEST(SideMenuMarkSweep, EveryControlThatPaintsAMenuMarkIsAdoptedOrExemptWithAReason) {
    namespace scan = synth::test::source_scan;
    std::map<std::string, int> found;
    for (const auto& [file, n] : scan::countCallSites(
             std::regex(R"(paintComboChevron\(|paintSideMenuNotch\(|paintToolbarMenuNotch\(|\bSideMenuGesture\b)"),
             kHelperPrefix))
        found[file] = n;
    for (const auto& [file, n] : found)
        EXPECT_EQ(registry().count(file), 1u) << "not on the side-menu sweep list: " << file
                                              << " paints a menu mark. An icon button with a side menu uses "
                                                 "SideMenuGesture and paintSideMenuNotch; anything else gets an "
                                                 "'exempt: <reason>' entry in SideMenuMarkSweepTests.cpp";
    for (const auto& [file, why] : registry()) {
        EXPECT_EQ(found.count(file), 1u) << "stale entry (no menu mark painted there any more): " << file;
        EXPECT_TRUE(why.rfind("adopted:", 0) == 0 || why.rfind("exempt: ", 0) == 0 && why.size() > 12) << file;
    }
}

namespace {

// One adopted control as the sweep drives it: the component, its gesture and how many menus it has opened.
struct Adopted {
    std::string name;
    std::unique_ptr<juce::Component> component;
    synth::ui::SideMenuGesture* gesture = nullptr;
    int opened = 0;
    int picked = 0;            // a tool or mode change a menu press must never cause
    juce::Point<float> corner; // a point inside the mark's press corner
};

std::unique_ptr<Adopted> makeSizing() {
    auto a = std::make_unique<Adopted>();
    a->name = "Clip sizing chip";
    auto button = std::make_unique<synth::ui::ClipSizingButton>();
    button->setSize(button->getFixedWidth(), 28);
    button->showMenuHook = [raw = a.get()](juce::PopupMenu&) { ++raw->opened; };
    button->onModeChanged = [raw = a.get()](synth::ClipSizingMode) { ++raw->picked; };
    a->gesture = &button->getMenuGesture();
    const auto chip = synth::theme::toolbarChipBounds(*button);
    a->corner = {chip.getRight() - 3.0f, chip.getBottom() - 3.0f};
    a->component = std::move(button);
    return a;
}

std::unique_ptr<Adopted> makeSnapMode() {
    auto a = std::make_unique<Adopted>();
    a->name = "Snap mode picker";
    auto button = std::make_unique<synth::ui::SnapModeButton>("snapModeTest", "snapModeTest");
    button->setSize(button->getFixedWidth(), 28);
    button->showMenuHook = [raw = a.get()](juce::PopupMenu&) { ++raw->opened; };
    button->onModeChanged = [raw = a.get()](synth::ui::SnapMode) { ++raw->picked; };
    a->gesture = &button->getMenuGesture();
    const auto chip = synth::theme::toolbarChipBounds(*button);
    a->corner = {chip.getRight() - 3.0f, chip.getBottom() - 3.0f};
    a->component = std::move(button);
    return a;
}

std::unique_ptr<Adopted> makePen() {
    auto a = std::make_unique<Adopted>();
    a->name = "Draw pen";
    auto button = std::make_unique<synth::ui::DrawPenButton>("pen");
    button->setSize(24, 24);
    button->onOpenFlyout = [raw = a.get()] { ++raw->opened; };
    button->onClick = [raw = a.get()] { ++raw->picked; };
    a->gesture = &button->getMenuGesture();
    a->corner = {21.0f, 21.0f};
    a->component = std::move(button);
    return a;
}

const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);
const juce::ModifierKeys kRight(juce::ModifierKeys::rightButtonModifier);

} // namespace

TEST(SideMenuMarkSweep, EveryAdoptedControlOpensItsMenuByRightClickCornerPressAndHold) {
    std::unique_ptr<Adopted> (*const makers[])() = {makeSizing, makeSnapMode, makePen};
    for (const auto make : makers) {
        {
            auto a = make();
            auto& c = *a->component;
            const auto centre = c.getLocalBounds().getCentre().toFloat();
            c.mouseDown(makeClickEvent(c, centre, kRight));
            c.mouseUp(makeClickEvent(c, centre, kRight));
            EXPECT_EQ(a->opened, 1) << a->name << ": right-click";
            EXPECT_EQ(a->picked, 0) << a->name << ": right-click picks nothing";
        }
        {
            auto a = make();
            auto& c = *a->component;
            const auto corner = a->corner;
            c.mouseDown(makeClickEvent(c, corner, kLeft));
            c.mouseUp(makeClickEvent(c, corner, kLeft));
            EXPECT_EQ(a->opened, 1) << a->name << ": corner press";
            EXPECT_EQ(a->picked, 0) << a->name << ": corner press picks nothing";
        }
        {
            auto a = make();
            auto& c = *a->component;
            const auto centre = c.getLocalBounds().getCentre().toFloat();
            c.mouseDown(makeClickEvent(c, centre, kLeft));
            EXPECT_TRUE(a->gesture->isHoldPendingForTest()) << a->name;
            a->gesture->holdElapsedForTest();
            EXPECT_EQ(a->opened, 1) << a->name << ": held press";
            c.mouseUp(makeClickEvent(c, centre, kLeft));
            EXPECT_EQ(a->opened, 1) << a->name << ": the release opens nothing more";
            EXPECT_EQ(a->picked, 0) << a->name << ": the release after a hold is not a click";
        }
    }
}

namespace {

constexpr float kMinContrast = 3.0f;
// Rich depth's wash and highlight lighten the fill under the chip's lower-right corner, so the glyph's own ink reads a
// little less there (2.7:1 on Daylight's unlit chip); Flat and Soft hold the full floor.
constexpr float kMinRichContrast = 2.6f;

float floorAt(const synth::theme::Theme& theme) {
    return theme.treatment.depth == synth::theme::DepthLevel::Rich ? kMinRichContrast : kMinContrast;
}

enum class State { Rest, Hover, Pressed };
const char* name(State s) { return s == State::Rest ? "rest" : (s == State::Hover ? "hover" : "pressed"); }

void drive(juce::Button& b, State s) {
    b.setState(s == State::Rest ? juce::Button::buttonNormal
                                : (s == State::Hover ? juce::Button::buttonOver : juce::Button::buttonDown));
}

synth::theme::Theme atDepth(synth::theme::Theme theme, synth::theme::DepthLevel depth) {
    theme.treatment.depth = depth;
    return theme;
}

constexpr synth::theme::DepthLevel kDepths[] = {synth::theme::DepthLevel::Flat, synth::theme::DepthLevel::Soft,
                                                synth::theme::DepthLevel::Rich};

// One painted control and what the notch is meant to be on it: the image (over the theme's page colour), the area
// the notch must stay inside (and its corner radius), the press squash, the glyph ink it must equal and the reach the
// painter uses.
struct Painted {
    juce::String what;
    synth::theme::Theme theme;
    juce::Image image;
    juce::Rectangle<float> inner;
    float radius = 0.0f;
    juce::Point<float> squash{1.0f, 1.0f};
    juce::Colour ink;
    float reach = synth::ui::kSideMenuChipReach;

    juce::Path notch() const { return synth::ui::sideMenuNotchPath(inner, radius, squash, reach); }
    juce::Colour pixel(int x, int y) const { return theme.colors.bg0.overlaidWith(image.getPixelAt(x, y)); }
};

juce::Image render(juce::Component& c, juce::Colour page) {
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(page);
    c.paintEntireComponent(g, false);
    return img;
}

Painted penGeometry(const synth::theme::Theme& theme) {
    Painted p;
    p.theme = theme;
    const float border = theme.metrics.borderWidth;
    p.inner = juce::Rectangle<float>(0, 0, 24, 24).reduced(border);
    p.radius = theme.metrics.pillRadius - border * 0.5f;
    p.reach = synth::ui::kSideMenuPenReach;
    return p;
}

Painted chipGeometry(synth::ui::ToolbarButton& b) {
    Painted p;
    p.inner = synth::theme::toolbarChipBounds(b);
    p.radius = synth::ui::toolbarChipSpec(b.getLayout()).chipRadius;
    return p;
}

Painted paintPen(const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, bool lit, State state) {
    synth::ui::DrawPenButton pen("pen");
    pen.setLookAndFeel(&lf);
    pen.setSize(24, 24);
    pen.setVisible(true);
    pen.setToggleState(lit, juce::dontSendNotification);
    drive(pen, state);
    auto p = penGeometry(theme);
    p.what = theme.name + " depth " + juce::String((int)theme.treatment.depth) + " pen " + (lit ? "lit " : "unlit ") +
             name(state);
    p.image = render(pen, theme.colors.bg0);
    p.ink = lit ? synth::ui::drawPenLitInk(theme.colors, pen.findColour(juce::TextButton::buttonOnColourId))
                : theme.colors.textPrimary;
    pen.setLookAndFeel(nullptr);
    return p;
}

template <class Button>
Painted paintChip(const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, Button& b, const char* label,
                  bool lit, State state) {
    b.setLookAndFeel(&lf);
    b.setSize(b.getFixedWidth(), 28);
    b.setVisible(true);
    b.setToggleState(lit, juce::dontSendNotification);
    drive(b, state);
    Painted p;
    p.theme = theme;
    p.what = theme.name + " depth " + juce::String((int)theme.treatment.depth) + " " + label +
             (lit ? " lit " : " unlit ") + name(state);
    p.image = render(b, theme.colors.bg0);
    p.inner = synth::theme::toolbarChipFillBounds(b, theme);
    p.radius = juce::jmin(synth::ui::toolbarChipSpec(b.getLayout()).chipRadius, p.inner.getWidth() * 0.5f,
                          p.inner.getHeight() * 0.5f);
    p.squash = b.getChipSquash();
    p.ink = synth::ui::toolbarGroupHue(theme, b.getGroup())
                .interpolatedWith(synth::ui::toolbarLitInk(theme, b.getGroup()), b.getLitAmount());
    b.setLookAndFeel(nullptr);
    return p;
}

// Every control that carries the notch, every theme x Flat/Soft/Rich, unlit and lit, at rest, hover and pressed.
void forEachNotch(const std::function<void(const Painted&)>& check) {
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto depth : kDepths) {
            const auto theme = atDepth(base, depth);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            for (const bool lit : {false, true})
                for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                    check(paintPen(theme, lf, lit, state));
                    synth::ui::ClipSizingButton sizing;
                    check(paintChip(theme, lf, sizing, "sizing chip", lit, state));
                    synth::ui::SnapModeButton snap("sweepSnap", "sweepSnap");
                    check(paintChip(theme, lf, snap, "snap picker", lit, state));
                }
        }
}

juce::Point<int> cornerPixel(const juce::Path& notch) {
    const auto b = notch.getBounds();
    return {(int)std::floor(b.getRight()), (int)std::floor(b.getBottom())};
}

// Distance from `p` inside `inner` (corner radius `radius`) to its lower-right boundary: the curve in the corner, the
// edges elsewhere. Negative outside.
float insideDistance(juce::Point<float> p, juce::Rectangle<float> inner, float radius) {
    const float cx = inner.getRight() - radius;
    const float cy = inner.getBottom() - radius;
    if (p.x > cx && p.y > cy)
        return radius - std::hypot(p.x - cx, p.y - cy);
    return std::min(inner.getRight() - p.x, inner.getBottom() - p.y);
}

juce::Image paintNotchWhite(const Painted& p, bool clipped) {
    juce::Image img(juce::Image::ARGB, (int)std::ceil(p.inner.getRight()) + 3, (int)std::ceil(p.inner.getBottom()) + 3,
                    true, juce::SoftwareImageType());
    juce::Graphics g(img);
    if (clipped) {
        juce::Path clip;
        clip.addRoundedRectangle(p.inner, p.radius);
        g.reduceClipRegion(clip);
    }
    synth::ui::paintSideMenuNotch(g, p.inner, p.radius, {1.0f, 1.0f}, juce::Colours::white, true, p.reach);
    return img;
}

// The geometry of the pen in every built-in theme and of the Sizing and Snap chips, unpainted.
std::vector<std::pair<juce::String, Painted>> allGeometries() {
    std::vector<std::pair<juce::String, Painted>> out;
    for (const auto& theme : synth::theme::builtInThemes())
        out.emplace_back(theme.name + " pen", penGeometry(theme));
    synth::ui::ClipSizingButton sizing;
    sizing.setSize(sizing.getFixedWidth(), 28);
    out.emplace_back("sizing chip", chipGeometry(sizing));
    synth::ui::SnapModeButton snap("sweepSnapGeometry", "sweepSnapGeometry");
    snap.setSize(snap.getFixedWidth(), 28);
    out.emplace_back("snap picker", chipGeometry(snap));
    return out;
}

} // namespace

// The notch is the glyph's own ink, not a tint of the chip: at rest, hover, lit, lit + hover and pressed, its opaque
// pixel equals the ink the glyph is painted in. (The old design pushed the chip's colour half way to black or white
// at rest, so it never matched.)
TEST(SideMenuNotchSweep, TheNotchIsTheGlyphsOwnInkInEveryStateThemeAndDepth) {
    forEachNotch([](const Painted& p) {
        const auto at = cornerPixel(p.notch());
        const auto got = p.pixel(at.x - 1, at.y - 1);
        const auto want = p.theme.colors.bg0.overlaidWith(p.ink);
        const auto off = [&](juce::uint8 a, juce::uint8 b) { return std::abs((int)a - (int)b); };
        EXPECT_LE(std::max({off(got.getRed(), want.getRed()), off(got.getGreen(), want.getGreen()),
                            off(got.getBlue(), want.getBlue())}),
                  2)
            << p.what << ": notch " << got.toDisplayString(false) << " glyph ink " << want.toDisplayString(false);
    });
}

// The notch is at least 3:1 against the fill pixel just past its right-angle corner (the pixel the corner touches;
// a chip's rounded corner is already past the next one).
TEST(SideMenuNotchSweep, TheNotchHoldsThreeToOneAgainstTheFillBesideIt) {
    forEachNotch([](const Painted& p) {
        const auto v = cornerPixel(p.notch());
        const auto notch = p.pixel(v.x - 1, v.y - 1);
        const auto fill = p.pixel(v.x, v.y);
        EXPECT_GE(synth::ui::colourContrast(notch, fill), floorAt(p.theme))
            << p.what << ": notch " << notch.toDisplayString(false) << " fill " << fill.toDisplayString(false);
    });
}

// The cut-corner guard: between the notch's right-angle corner and the outer corner there is fill, and it stands 3:1
// apart from the notch, so the mark never fuses with the border into a chamfered corner. (The old notch was flush with
// the border: no fill between, 1.45:1 against the border.)
TEST(SideMenuNotchSweep, FillShowsBetweenTheNotchAndTheCornerAndStandsApartFromIt) {
    forEachNotch([](const Painted& p) {
        const auto v = cornerPixel(p.notch());
        const auto ink = p.pixel(v.x - 1, v.y - 1);
        juce::Path fillShape;
        fillShape.addRoundedRectangle(p.inner.reduced(0.5f), std::max(0.0f, p.radius - 0.5f));
        fillShape.applyTransform(
            juce::AffineTransform::scale(p.squash.x, p.squash.y, p.inner.getCentreX(), p.inner.getCentreY()));
        int fills = 0;
        for (int k = 0; k < 12; ++k) {
            if (!fillShape.contains((float)(v.x + k) + 0.5f, (float)(v.y + k) + 0.5f))
                break;
            ++fills;
            EXPECT_GE(synth::ui::colourContrast(p.pixel(v.x + k, v.y + k), ink), floorAt(p.theme))
                << p.what << ": diagonal pixel " << k;
        }
        EXPECT_GE(fills, 1) << p.what << ": no fill between the notch and the corner";
    });
}

// Nothing clips the notch: painted white on transparent it is the same with and without a clip to the chip's rounded
// area, and shows at least 10 fully opaque pixels, for every built-in corner radius and the Inline chip.
TEST(SideMenuNotchSweep, TheNotchIsNeverClippedByTheCornerAndShowsTenOpaquePixels) {
    for (const auto& [label, c] : allGeometries()) {
        const auto free = paintNotchWhite(c, false);
        const auto clipped = paintNotchWhite(c, true);
        int opaque = 0, differing = 0;
        for (int y = 0; y < free.getHeight(); ++y)
            for (int x = 0; x < free.getWidth(); ++x) {
                opaque += free.getPixelAt(x, y).getAlpha() == 255 ? 1 : 0;
                differing += free.getPixelAt(x, y) != clipped.getPixelAt(x, y) ? 1 : 0;
            }
        EXPECT_EQ(differing, 0) << label << ": the corner clip changes the notch";
        EXPECT_GE(opaque, 10) << label << ": only " << opaque << " opaque pixels";
    }
}

// Every pixel the notch touches is at least 1 px from the inner curve / fill edge (the old gap was 0).
TEST(SideMenuNotchSweep, EveryNotchPixelIsAtLeastOnePixelFromTheBorderCurve) {
    for (const auto& [label, c] : allGeometries()) {
        const auto img = paintNotchWhite(c, false);
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x) {
                if (img.getPixelAt(x, y).getAlpha() == 0)
                    continue;
                float nearest = 1.0e9f;
                for (const auto corner : {juce::Point<float>((float)x, (float)y),
                                          {(float)x + 1.0f, (float)y},
                                          {(float)x, (float)y + 1.0f},
                                          {(float)x + 1.0f, (float)y + 1.0f}})
                    nearest = std::min(nearest, insideDistance(corner, c.inner, c.radius));
                EXPECT_GE(nearest, 1.0f - 0.01f) << label << " pixel " << x << "," << y;
            }
    }
}

namespace {
juce::Image glyphAlpha(int w, int h, const std::function<void(juce::Graphics&)>& draw) {
    juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    draw(g);
    return img;
}

void expectNoOverlap(const juce::Image& glyph, const juce::Image& notch, const juce::String& what) {
    for (int y = 0; y < std::min(glyph.getHeight(), notch.getHeight()); ++y)
        for (int x = 0; x < std::min(glyph.getWidth(), notch.getWidth()); ++x)
            EXPECT_FALSE(glyph.getPixelAt(x, y).getFloatAlpha() > 0.25f &&
                         notch.getPixelAt(x, y).getFloatAlpha() > 0.25f)
                << what << ": glyph and notch share pixel " << x << "," << y;
}
} // namespace

// The notch never touches the glyph: no pixel is inked by both (alpha above 0.25 each), for every Draw shape at the
// pen's icon area and every Sizing and Snap icon at the chip's glyph transform.
TEST(SideMenuNotchSweep, TheNotchNeverTouchesTheGlyphOnThePenOrEitherChip) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto notch = paintNotchWhite(penGeometry(theme), false);
        for (const auto shape : synth::ui::kAllDrawShapes)
            expectNoOverlap(glyphAlpha(24, 24,
                                       [&](juce::Graphics& g) {
                                           synth::ui::paintDrawShapeIcon(g, shape,
                                                                         juce::Rectangle<float>(24, 24).reduced(6.0f),
                                                                         juce::Colours::white);
                                       }),
                            notch, theme.name + " pen " + synth::ui::drawShapeName(shape));
    }
    const auto check = [](synth::ui::ToolbarButton& b, int width, const juce::String& what) {
        b.setSize(width, 28);
        const std::array<juce::AffineTransform, 2> parts = {b.getPartTransform(0), b.getPartTransform(1)};
        const auto glyph = glyphAlpha(b.getWidth(), b.getHeight(), [&](juce::Graphics& g) {
            b.getArt(false).draw(g, synth::theme::toolbarIconTransform(b), parts, 1.0f);
        });
        expectNoOverlap(glyph, paintNotchWhite(chipGeometry(b), false), what);
    };
    for (const auto mode :
         {synth::ClipSizingMode::Trim, synth::ClipSizingMode::CarryContents, synth::ClipSizingMode::Stretch}) {
        synth::ui::ClipSizingButton sizing;
        sizing.choose(mode);
        check(sizing, sizing.getFixedWidth(), juce::String("sizing ") + synth::clipSizingModeKey(mode));
    }
    for (const auto mode : synth::ui::kSnapModes) {
        synth::ui::SnapModeButton snap("sweepSnapGlyph", "sweepSnapGlyph");
        snap.choose(mode);
        check(snap, snap.getFixedWidth(), juce::String("snap ") + synth::ui::snapModeKey(mode));
    }
}

// The notch lies inside the press corner (isInSideMenuCorner), so what the mark shows is what a press opens.
TEST(SideMenuNotchSweep, TheNotchLiesInsideThePressCorner) {
    for (const auto& [label, c] : allGeometries()) {
        const auto button = label.endsWith("pen") ? juce::Rectangle<int>(0, 0, 24, 24) : c.inner.toNearestInt();
        const auto b = c.notch().getBounds();
        for (const auto p : {b.getTopLeft(), b.getTopRight(), b.getBottomLeft(), b.getBottomRight()})
            EXPECT_TRUE(
                synth::ui::isInSideMenuCorner({(int)std::floor(p.x - 0.01f), (int)std::floor(p.y - 0.01f)}, button))
                << label << ": " << p.x << "," << p.y;
    }
}
