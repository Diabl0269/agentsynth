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
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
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

// The notch's two legs lie on the chip's edge, so it is judged against the toolbar just outside them first: a
// notch inked as a tone of a lit chip merged with the dark bar and read as a cut corner. It must also stay apart
// from the chip beside it, which on a bright lit chip is a hue step more than a light step.
constexpr float kGroundFloor = 4.5f;
constexpr float kChipFloor = 1.3f;
constexpr int kMargin = 4; // the bar painted round the control, so the pixels outside the chip's edge exist

enum class State { Rest, Hover, Pressed };
const char* name(State s) { return s == State::Rest ? "rest" : (s == State::Hover ? "hover" : "pressed"); }

void drive(juce::Button& b, State s) {
    b.setState(s == State::Rest ? juce::Button::buttonNormal
                                : (s == State::Hover ? juce::Button::buttonOver : juce::Button::buttonDown));
}

} // namespace

using synth::ui::colourContrast;

namespace {

// `component` painted over the toolbar colour `bar`, with kMargin px of bar round it.
juce::Image renderOnBar(juce::Component& component, juce::Colour bar, float scale = 1.0f) {
    const int w = juce::roundToInt((float)(component.getWidth() + 2 * kMargin) * scale);
    const int h = juce::roundToInt((float)(component.getHeight() + 2 * kMargin) * scale);
    juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(bar);
    g.addTransform(juce::AffineTransform::translation((float)kMargin, (float)kMargin).scaled(scale));
    component.paintEntireComponent(g, false);
    return img;
}

// Where the notch of a chip `chip` (component coordinates) with corner `radius` and press `squash` is, in a renderOnBar
// image.
struct NotchGeometry {
    juce::Rectangle<float> chip;
    float radius;
    juce::Point<float> squash;

    juce::Point<float> toImage(juce::Point<float> p) const {
        return p.transformedBy(juce::AffineTransform::scale(squash.x, squash.y, chip.getCentreX(), chip.getCentreY())) +
               juce::Point<float>((float)kMargin, (float)kMargin);
    }
    juce::Colour at(const juce::Image& img, juce::Point<float> p) const {
        const auto q = toImage(p);
        return img.getPixelAt((int)std::floor(q.x), (int)std::floor(q.y));
    }
    // The toolbar just outside the notch's right and bottom legs.
    juce::Colour outsideRight(const juce::Image& img) const {
        const float leg = synth::ui::sideMenuNotchLegFor(radius);
        const auto q = toImage({chip.getRight(), chip.getBottom() - leg * 0.6f}) + juce::Point<float>(1.5f, 0.0f);
        return img.getPixelAt((int)std::floor(q.x), (int)std::floor(q.y));
    }
    juce::Colour outsideBelow(const juce::Image& img) const {
        const float leg = synth::ui::sideMenuNotchLegFor(radius);
        const auto q = toImage({chip.getRight() - leg * 0.6f, chip.getBottom()}) + juce::Point<float>(0.0f, 1.5f);
        return img.getPixelAt((int)std::floor(q.x), (int)std::floor(q.y));
    }
    // The chip just left of the notch's slanted edge.
    juce::Colour beside(const juce::Image& img) const {
        return at(img, {chip.getRight() - synth::ui::sideMenuNotchLegFor(radius) + 1.0f, chip.getBottom() - 3.5f});
    }
};

// The notch is a shape, so most of its painted AREA must read: at least 85% of the points inside the triangle (and
// inside the chip's rounded corner) hold kGroundFloor against the toolbar outside both legs and kChipFloor against the
// chip beside it.
void expectNotchReadsOnTheBar(const juce::Image& img, const NotchGeometry& n, const juce::String& what) {
    const float leg = synth::ui::sideMenuNotchLegFor(n.radius);
    const auto right = n.outsideRight(img);
    const auto below = n.outsideBelow(img);
    const auto beside = n.beside(img);
    int total = 0, onBar = 0, onChip = 0;
    for (float a = 1.5f; a < leg; a += 1.0f)
        for (float b = 1.5f; a + b < leg - 1.5f; b += 1.0f) {
            const float dx = (n.chip.getRight() - a) - (n.chip.getRight() - n.radius);
            const float dy = (n.chip.getBottom() - b) - (n.chip.getBottom() - n.radius);
            if (dx > 0.0f && dy > 0.0f && dx * dx + dy * dy > (n.radius - 1.5f) * (n.radius - 1.5f))
                continue; // outside the chip's rounded corner (or on its antialiased border)
            ++total;
            const auto ink = n.at(img, {n.chip.getRight() - a, n.chip.getBottom() - b});
            if (std::min(colourContrast(ink, right), colourContrast(ink, below)) >= kGroundFloor)
                ++onBar;
            if (colourContrast(ink, beside) >= kChipFloor)
                ++onChip;
        }
    ASSERT_GT(total, 10) << what;
    EXPECT_GE(onBar * 100, total * 85) << what << ": only " << onBar << " of " << total << " notch points hold "
                                       << kGroundFloor << ":1 against the bar " << right.toDisplayString(false) << " / "
                                       << below.toDisplayString(false);
    EXPECT_GE(onChip * 100, total * 85) << what << ": only " << onChip << " of " << total << " notch points hold "
                                        << kChipFloor << ":1 against the chip " << beside.toDisplayString(false);
}

synth::theme::Theme atDepth(synth::theme::Theme theme, synth::theme::DepthLevel depth) {
    theme.treatment.depth = depth;
    return theme;
}

std::unique_ptr<synth::ui::DrawPenButton> makePenAt(int height) {
    auto pen = std::make_unique<synth::ui::DrawPenButton>("pen");
    pen->setSize(24, height);
    return pen;
}

NotchGeometry penGeometry(const synth::ui::DrawPenButton& pen, const synth::theme::Theme& theme) {
    return {pen.getLocalBounds().toFloat().reduced(0.5f), theme.metrics.pillRadius, {1.0f, 1.0f}};
}

NotchGeometry toolbarGeometry(const synth::ui::ToolbarButton& b) {
    return {synth::theme::toolbarChipBounds(b), synth::ui::toolbarChipSpec(b.getLayout()).chipRadius,
            b.getChipSquash()};
}

} // namespace

// The Draw pen sits on the timeline toolbar at 24 x 30; its notch reads against that bar (both bar colours)
// and against its own fill, lit or not, rest, hover and pressed, in every theme at Soft and Rich depth.
TEST(SideMenuNotchInkSweep, TheDrawPensNotchReadsAgainstTheToolbarLitUnlitHoveredAndPressedInEveryTheme) {
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich}) {
            const auto theme = atDepth(base, depth);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            for (const auto bar : {theme.colors.bg0, theme.colors.bg1})
                for (const bool lit : {false, true})
                    for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                        auto pen = makePenAt(30);
                        pen->setLookAndFeel(&lf);
                        pen->setVisible(true);
                        pen->setToggleState(lit, juce::dontSendNotification);
                        drive(*pen, state);
                        expectNotchReadsOnTheBar(renderOnBar(*pen, bar), penGeometry(*pen, theme),
                                                 theme.name + " pen " + (lit ? "lit " : "unlit ") + name(state) +
                                                     " on " + bar.toDisplayString(false));
                        pen->setLookAndFeel(nullptr);
                    }
        }
}

namespace {
// The Sizing chip and the Snap picker are never lit (their icon is the state), so they are swept unlit only.
template <class Button>
void sweepToolbarNotch(const char* label, const std::function<std::unique_ptr<Button>()>& make) {
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich}) {
            const auto theme = atDepth(base, depth);
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            for (const auto bar : {theme.colors.bg0, theme.colors.bg1})
                for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                    auto b = make();
                    b->setLookAndFeel(&lf);
                    b->setSize(b->getFixedWidth(), 28);
                    b->setVisible(true);
                    drive(*b, state);
                    expectNotchReadsOnTheBar(renderOnBar(*b, bar), toolbarGeometry(*b),
                                             theme.name + " " + label + " " + name(state) + " on " +
                                                 bar.toDisplayString(false));
                    b->setLookAndFeel(nullptr);
                }
        }
}
} // namespace

TEST(SideMenuNotchInkSweep, TheSizingChipsNotchReadsAgainstTheToolbarInEveryStateAndTheme) {
    sweepToolbarNotch<synth::ui::ClipSizingButton>("sizing chip",
                                                   [] { return std::make_unique<synth::ui::ClipSizingButton>(); });
}

TEST(SideMenuNotchInkSweep, TheSnapPickersNotchReadsAgainstTheToolbarInEveryStateAndTheme) {
    sweepToolbarNotch<synth::ui::SnapModeButton>("snap picker", [] {
        return std::make_unique<synth::ui::SnapModeButton>("litInkSweepSnapMode", "litInkSweepSnapMode");
    });
}

// The notch is the theme's notch ink in every state, so lighting, hovering or pressing a chip never changes
// it, and its leg reaches at least 12 px (`sideMenuNotchLegFor`; a point 8.5 px along the bottom edge is notch ink) on
// all three controls. Guards against a notch near the chip's own colour on Daylight and a lit
// notch inked from the chip that merged with the bar.
TEST(SideMenuNotchInkSweep, TheNotchIsTheThemesNotchInkAtTwelvePixelsInEveryStateOnAllThreeControls) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        const auto token = theme.colors.menuNotch;
        const auto check = [&](juce::Component& b, const NotchGeometry& n, const juce::String& what) {
            const auto img = renderOnBar(b, theme.colors.bg0);
            EXPECT_GE(synth::ui::sideMenuNotchLegFor(n.radius), 12.0f) << what;
            // Clear of the antialiased slant and the rounded corner on every theme's radius (8-10 px).
            const auto far = n.at(img, {n.chip.getRight() - 8.5f, n.chip.getBottom() - 1.5f});
            const auto inner = n.at(img, {n.chip.getRight() - 6.0f, n.chip.getBottom() - 3.0f});
            for (const auto px : {far, inner})
                EXPECT_LE(std::abs(px.getRed() - token.getRed()) + std::abs(px.getGreen() - token.getGreen()) +
                              std::abs(px.getBlue() - token.getBlue()),
                          12)
                    << what << ": notch " << px.toDisplayString(false) << ", token " << token.toDisplayString(false);
        };
        for (const bool lit : {false, true})
            for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                const juce::String suffix = theme.name + juce::String(lit ? " lit " : " unlit ") + name(state);
                {
                    auto pen = makePenAt(28);
                    pen->setLookAndFeel(&lf);
                    pen->setVisible(true);
                    pen->setToggleState(lit, juce::dontSendNotification);
                    drive(*pen, state);
                    check(*pen, penGeometry(*pen, theme), "pen " + suffix);
                    pen->setLookAndFeel(nullptr);
                }
                {
                    synth::ui::SnapModeButton snap("notchTokenSnap", "notchTokenSnap");
                    snap.setLookAndFeel(&lf);
                    snap.setSize(snap.getFixedWidth(), 28);
                    snap.setVisible(true);
                    snap.setToggleState(lit, juce::dontSendNotification);
                    drive(snap, state);
                    check(snap, toolbarGeometry(snap), "snap picker " + suffix);
                    snap.setLookAndFeel(nullptr);
                }
                {
                    synth::ui::ClipSizingButton sizing;
                    sizing.setLookAndFeel(&lf);
                    sizing.setSize(sizing.getFixedWidth(), 28);
                    sizing.setVisible(true);
                    sizing.setToggleState(lit, juce::dontSendNotification);
                    drive(sizing, state);
                    check(sizing, toolbarGeometry(sizing), "sizing chip " + suffix);
                    sizing.setLookAndFeel(nullptr);
                }
            }
    }
}

// The notch colour design board: with AGENTSYNTH_WRITE_NOTCH_BOARD set to a folder, paints the pen (rest, hover, lit,
// lit hover) and the Sizing chip (rest, hover) on the toolbar colour in every theme, once per candidate notch colour,
// at 1x and 2x, through the real paint path with the theme's menuNotch set to the candidate. Writes nothing otherwise.
TEST(SideMenuNotchBoard, WritesTheCandidateStripsWhenAskedTo) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_WRITE_NOTCH_BOARD", {});
    if (dir.isEmpty())
        GTEST_SKIP() << "set AGENTSYNTH_WRITE_NOTCH_BOARD to write the board strips";
    // Per theme, in builtInThemes() order (Obsidian, Neon, Warm, Daylight). "light-ink": the shipped token. "balanced":
    // the grey between bar and text with the most contrast against the weaker of the lit pen and the bar.
    const std::vector<std::pair<juce::String, std::vector<juce::Colour>>> candidates = {
        {"light-ink", {}},
        {"balanced",
         {juce::Colour(0xff5F6165), juce::Colour(0xffFBF7FF), juce::Colour(0xff68635A), juce::Colour(0xff212529)}},
    };
    const auto themes = synth::theme::builtInThemes();
    for (const auto& [option, inks] : candidates)
        for (size_t t = 0; t < themes.size(); ++t) {
            auto theme = themes[t];
            if (!inks.empty())
                theme.colors.menuNotch = inks[t % inks.size()];
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            for (const float scale : {1.0f, 2.0f}) {
                std::vector<juce::Image> tiles;
                for (const auto& [lit, state] : std::vector<std::pair<bool, State>>{
                         {false, State::Rest}, {false, State::Hover}, {true, State::Rest}, {true, State::Hover}}) {
                    auto pen = makePenAt(30);
                    pen->setLookAndFeel(&lf);
                    pen->setVisible(true);
                    pen->setToggleState(lit, juce::dontSendNotification);
                    drive(*pen, state);
                    tiles.push_back(renderOnBar(*pen, theme.colors.bg0, scale));
                    pen->setLookAndFeel(nullptr);
                }
                for (const auto state : {State::Rest, State::Hover}) {
                    synth::ui::ClipSizingButton sizing;
                    sizing.setLookAndFeel(&lf);
                    sizing.setSize(sizing.getFixedWidth(), 30);
                    sizing.setVisible(true);
                    drive(sizing, state);
                    tiles.push_back(renderOnBar(sizing, theme.colors.bg0, scale));
                    sizing.setLookAndFeel(nullptr);
                }
                int width = 0, height = 0;
                for (const auto& tile : tiles) {
                    width += tile.getWidth();
                    height = std::max(height, tile.getHeight());
                }
                juce::Image strip(juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
                {
                    juce::Graphics g(strip);
                    g.fillAll(theme.colors.bg0);
                    int x = 0;
                    for (const auto& tile : tiles) {
                        g.drawImageAt(tile, x, 0);
                        x += tile.getWidth();
                    }
                }
                const auto file =
                    juce::File(dir).getChildFile(option + "-" + theme.name.toLowerCase().replace(" ", "-") + "-" +
                                                 juce::String((int)scale) + "x.png");
                file.getParentDirectory().createDirectory();
                juce::FileOutputStream out(file);
                out.setPosition(0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream(strip, out);
            }
        }
}
