// SideMenuMarkSweepTests.cpp -- every control in Source/ that paints a menu mark (the shared side-menu notch, a combo
// chevron) is either an icon button with a side menu, which owns a SideMenuGesture and opens by right-click, corner
// press and held press, or is listed here with the reason it is not. A new control that paints a mark and is in
// neither list fails by name. docs/timeline/edit-tools.md#the-side-menu-notch
#include "../SourceScan.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Chrome/ToolbarButton/SnapModeButton.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/FollowPlayheadButton.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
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
        {"Source/UI/ModuleViews/ShapeEditor/ShapeDrawPenButton.h",
         "exempt: right-click and hold open the list through SideMenuGesture; no notch, a click opens it with no pen "
         "on"},
        {"Source/UI/ModuleViews/ShapeEditor/ShapeDrawPenButton.cpp",
         "exempt: right-click and hold open the list through SideMenuGesture; no notch, a click opens it with no pen "
         "on"},
        {"Source/UI/Timeline/TimelineTransportBar.h",
         "adopted: the metronome (declares its SideMenuGesture; corner press and hold open the options, a right-click "
         "is left to the transport buttons' one context menu: MetronomeCornerMenuTests)"},
        {"Source/UI/Timeline/TimelineTransportBarMetronomeButton.cpp",
         "adopted: the metronome's notch on its framed chip and its corner and hold gesture "
         "(MetronomeCornerMenuTests)"},
        {"Source/UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h", "adopted: the pen"},
        {"Source/UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.cpp", "adopted: the pen"},
        {"Source/UI/Timeline/TimelineRoutingPane/TimelineRoutingPaneControls.cpp",
         "exempt: a text dropdown (caption and combo chevron), not an icon chip with a side menu"},
        {"Source/UI/PianoRoll/ControllerLane/PianoRollControllerLane.cpp",
         "exempt: the strip's lane selector, a text dropdown (caption and combo chevron) whose whole face opens it"},
        {"Source/UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.cpp",
         "exempt: a modulator row's wave, a combo drawn as a picture whose whole face opens the shape menu"},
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
// 1.25: the mid ink agreed on the design board reads 1.4:1 on Obsidian's lit pen (1.33 lit and hovered, less on the
// shape's antialiased points), accepted there for the softer tone.
constexpr float kChipFloor = 1.25f;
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
            // Clear of the antialiased slant, the rounded corner and its border on every theme's radius (8-10 px).
            const auto far = n.at(img, {n.chip.getRight() - 8.5f, n.chip.getBottom() - 2.5f});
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

namespace notchborder {

juce::Image paintOnBar(juce::Component& c, juce::Colour bar) {
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(bar);
    c.paintEntireComponent(g, false);
    return img;
}

float distanceOutside(juce::Point<float> p, juce::Rectangle<float> box, float radius) {
    const float qx = std::abs(p.x - box.getCentreX()) - (box.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - box.getCentreY()) - (box.getHeight() * 0.5f - radius);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

enum class Kind { Pen, Sizing, Snap };

std::unique_ptr<juce::Button> make(Kind kind) {
    std::unique_ptr<juce::Button> b;
    if (kind == Kind::Pen) {
        b = std::make_unique<synth::ui::DrawPenButton>("pen");
        b->setSize(24, 28);
    } else if (kind == Kind::Sizing) {
        auto sizing = std::make_unique<synth::ui::ClipSizingButton>();
        sizing->setSize(sizing->getFixedWidth(), 28);
        b = std::move(sizing);
    } else {
        auto snap = std::make_unique<synth::ui::SnapModeButton>("borderSnap", "borderSnap");
        snap->setSize(snap->getFixedWidth(), 28);
        b = std::move(snap);
    }
    b->setVisible(true);
    return b;
}

const juce::Button::ButtonState kStates[] = {juce::Button::buttonNormal, juce::Button::buttonOver,
                                             juce::Button::buttonDown};

// The button painted with the notch in the theme's ink, or in a clear ink (everything but the notch). `squash`
// receives the press squash the chip was painted with.
juce::Image paint(Kind kind, synth::theme::Theme theme, bool notch, bool lit, juce::Button::ButtonState state,
                  juce::Point<float>* squash = nullptr) {
    if (!notch)
        theme.colors.menuNotch = juce::Colours::transparentBlack;
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(theme);
    auto b = make(kind);
    b->setLookAndFeel(&lf);
    b->setToggleState(lit, juce::dontSendNotification);
    b->setState(state);
    if (squash != nullptr && kind != Kind::Pen)
        *squash = static_cast<synth::ui::ToolbarButton&>(*b).getChipSquash();
    auto img = paintOnBar(*b, theme.colors.bg0);
    b->setLookAndFeel(nullptr);
    return img;
}

} // namespace notchborder

using notchborder::distanceOutside;
using notchborder::Kind;
using notchborder::kStates;
using notchborder::make;
using notchborder::paint;
using notchborder::paintOnBar;

// Bug kind painted-ignores-own-shape: a notch never paints on or past the button's border (the Draw pen's outline, a
// Rich chip's ring), and a captioned inline button's backdrop is exactly as tall as its icon square.
TEST(SideMenuNotchBorder, TheNotchStaysInsideTheBorderOfEveryNotchedButton) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const auto kind : {Kind::Pen, Kind::Sizing, Kind::Snap})
                for (const bool lit : {false, true})
                    for (const auto state : kStates) {
                        theme.treatment.depth = depth;
                        // A Soft or Flat chip has no border.
                        if (kind != Kind::Pen && depth != synth::theme::DepthLevel::Rich)
                            continue;
                        juce::Point<float> squash{1.0f, 1.0f};
                        const auto with = paint(kind, theme, true, lit, state, &squash);
                        const auto without = paint(kind, theme, false, lit, state);
                        juce::Rectangle<float> inner;
                        float radius = 0.0f;
                        {
                            auto b = make(kind);
                            if (kind == Kind::Pen) {
                                inner = b->getLocalBounds().toFloat().reduced(1.0f);
                                radius = theme.metrics.pillRadius - 0.5f;
                            } else {
                                auto& toolbar = static_cast<synth::ui::ToolbarButton&>(*b);
                                const auto chip = synth::theme::toolbarChipBounds(toolbar);
                                inner = chip.reduced(1.0f).transformedBy(juce::AffineTransform::scale(
                                    squash.x, squash.y, chip.getCentreX(), chip.getCentreY()));
                                radius = synth::ui::toolbarChipSpec(toolbar.getLayout()).chipRadius - 1.0f;
                            }
                        }
                        int inside = 0, outside = 0;
                        for (int y = 0; y < with.getHeight(); ++y)
                            for (int x = 0; x < with.getWidth(); ++x) {
                                if (with.getPixelAt(x, y) == without.getPixelAt(x, y))
                                    continue;
                                const float d = distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, inner, radius);
                                (d < 0.8f ? inside : outside) += 1;
                            }
                        const auto what = theme.name + " kind " + juce::String((int)kind) +
                                          (depth == synth::theme::DepthLevel::Rich ? " rich" : " soft") +
                                          (lit ? " lit" : " unlit") + " state " + juce::String((int)state);
                        EXPECT_GT(inside, 20) << what << ": no notch painted";
                        EXPECT_EQ(outside, 0) << what << ": the notch paints over or past the border";
                    }
}

// Every captioned inline button's hover, pressed and lit backdrop (the notched Sizing chip and a plain one) spans
// exactly its icon square's rows, and the square stays put.
TEST(SideMenuNotchBorder, ACaptionedInlineButtonsBackdropIsExactlyAsTallAsItsIconSquare) {
    const auto makeSizingChip = []() -> std::unique_ptr<synth::ui::ToolbarButton> {
        return std::make_unique<synth::ui::ClipSizingButton>();
    };
    const auto makeCaptioned = []() -> std::unique_ptr<synth::ui::ToolbarButton> {
        auto b = std::make_unique<synth::ui::ToolbarButton>("captioned");
        b->setLayout(synth::ui::ToolbarButtonLayout::Inline);
        b->setButtonText("Add");
        return b;
    };
    std::unique_ptr<synth::ui::ToolbarButton> (*const makers[])() = {makeSizingChip, makeCaptioned};
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const auto maker : makers)
                for (const bool lit : {false, true})
                    for (const auto state : kStates) {
                        if (!lit && state == juce::Button::buttonNormal)
                            continue; // no backdrop at rest
                        theme.treatment.depth = depth;
                        synth::theme::AppLookAndFeel lf;
                        lf.applyTheme(theme);
                        auto b = maker();
                        b->setLookAndFeel(&lf);
                        b->setSize(b->getPreferredWidth(), 35);
                        b->setVisible(true);
                        const auto chip = synth::theme::toolbarChipBounds(*b);
                        const auto rest = paintOnBar(*b, theme.colors.bg0);
                        b->setToggleState(lit, juce::dontSendNotification);
                        b->setState(state);
                        const auto what = theme.name + " " + b->getName() +
                                          (depth == synth::theme::DepthLevel::Rich ? " rich" : " soft") +
                                          (lit ? " lit" : " unlit") + " state " + juce::String((int)state);
                        EXPECT_EQ(synth::theme::toolbarChipBounds(*b), chip) << what;
                        const auto painted = paintOnBar(*b, theme.colors.bg0);
                        const int x = (int)chip.getRight() + 2; // between the square and the caption
                        int top = -1, bottom = -1;
                        for (int y = 0; y < painted.getHeight(); ++y)
                            if (rest.getPixelAt(x, y) != painted.getPixelAt(x, y)) {
                                top = top < 0 ? y : top;
                                bottom = y + 1;
                            }
                        EXPECT_EQ(top, (int)std::floor(chip.getY())) << what;
                        EXPECT_EQ(bottom, (int)std::ceil(chip.getBottom())) << what;
                        b->setLookAndFeel(nullptr);
                    }
}

TEST(SideMenuNotchBorder, ACentredCaptionedButtonsHoverBackdropStandsInEquallyOnBothSides) {
    const auto theme = synth::theme::makeObsidian();
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(theme);
    synth::ui::ToolbarButton add("centredAdd");
    add.setLookAndFeel(&lf);
    add.setLayout(synth::ui::ToolbarButtonLayout::Inline);
    add.setButtonText("Add");
    add.setContentCentred(true);
    add.setSize(add.getPreferredWidth() + 80, 35);
    add.setVisible(true);
    const auto chip = synth::theme::toolbarChipBounds(add);
    const auto rest = paintOnBar(add, theme.colors.bg0);
    add.setState(juce::Button::buttonOver);
    const auto hovered = paintOnBar(add, theme.colors.bg0);
    const int y = (int)chip.getCentreY();
    int right = -1;
    for (int x = 0; x < hovered.getWidth(); ++x)
        if (rest.getPixelAt(x, y) != hovered.getPixelAt(x, y))
            right = x + 1;
    EXPECT_NEAR(right, add.getWidth() - 1.0f - synth::ui::kChipRingRoom - add.getInlineContentOffset(), 1.0f);
    add.setLookAndFeel(nullptr);
}

// The timeline bar's Follow button is the Snap chip's size and rows with ONE outline of its own, and the panel paints
// nothing behind it (kind painted-ignores-own-shape). Every theme, look level and state: nothing is painted outside the
// chip's own rounded shape, and the chip stands in Snap's rows, so both keep the same gap to the panel's top edge.
namespace {
struct BarFixture {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    BarFixture() {
        panel.setSize(1600, 400);
        panel.setTimelineDoc(&doc);
    }
};
const float kFollowChipRadius = synth::ui::toolbarChipSpec(synth::ui::ToolbarButtonLayout::Inline).chipRadius;
} // namespace

// Alone (no icon asset, so only the button's own painter can show it): visible at rest, and every pixel it paints is
// inside its chip.
TEST(FollowChip, PaintsOneVisibleOutlineAndNothingOutsideItsChipInEveryThemeAndState) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const bool lit : {false, true})
                for (const auto state :
                     {juce::Button::buttonNormal, juce::Button::buttonOver, juce::Button::buttonDown}) {
                    theme.treatment.depth = depth;
                    synth::theme::AppLookAndFeel lf;
                    lf.applyTheme(theme);
                    synth::ui::FollowPlayheadButton button("Follow Playhead");
                    button.setLookAndFeel(&lf);
                    button.setSize(41, 35);
                    button.setToggleState(lit, juce::dontSendNotification);
                    button.setState(state);
                    const auto what = theme.name + (depth == synth::theme::DepthLevel::Rich ? " rich" : " soft") +
                                      (lit ? " lit" : " unlit") + " state " + juce::String((int)state);
                    const auto chip = synth::theme::toolbarIconChipIn(button.getLocalBounds().toFloat());
                    const auto img = notchborder::paintOnBar(button, theme.colors.bg0);
                    juce::Image bare(juce::Image::ARGB, 41, 35, true, juce::SoftwareImageType());
                    {
                        juce::Graphics g(bare);
                        g.fillAll(theme.colors.bg0);
                    }
                    const auto bg = bare.getPixelAt(0, 0);
                    int outside = 0;
                    for (int y = 0; y < img.getHeight(); ++y)
                        for (int x = 0; x < img.getWidth(); ++x)
                            if (img.getPixelAt(x, y) != bg &&
                                notchborder::distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, chip,
                                                             kFollowChipRadius) > 0.8f)
                                ++outside;
                    EXPECT_EQ(outside, 0) << what << ": paint outside the chip's own shape";
                    // The border's top edge is drawn at rest: the chip does not vanish with no icon.
                    EXPECT_NE(img.getPixelAt((int)chip.getCentreX(), (int)chip.getY()), bg)
                        << what << ": no outline at the chip's top edge";
                    // One outline: just inside the border (2 and 4 px in) a resting chip shows its fill, not a second
                    // border line, so the row of pixels 1 and 2 px in from the top are the same colour.
                    if (!lit && state == juce::Button::buttonNormal)
                        EXPECT_EQ(img.getPixelAt((int)chip.getCentreX(), (int)chip.getY() + 2),
                                  img.getPixelAt((int)chip.getCentreX(), (int)chip.getY() + 4))
                            << what << ": a second border inside the first";
                    button.setLookAndFeel(nullptr);
                }
}

// In the panel: the Follow chip and the Snap chip share their rows (so the same height and the same gap to the panel's
// top edge), and the panel paints nothing of its own behind the button: hiding it changes only pixels inside the chip.
TEST(FollowChip, StandsInSnapsRowsAndThePanelPaintsNothingBehindIt) {
    for (auto theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        BarFixture f;
        f.panel.setLookAndFeel(&lf);
        f.panel.setSize(1600, 401); // lay out again under the theme
        f.panel.setSize(1600, 400);
        auto& follow = f.panel.getFollowPlayheadButtonForTest();
        auto& snap = f.panel.getSnapToggleButton();
        const auto followChip =
            f.panel.getLocalArea(&follow, synth::theme::toolbarIconChipIn(follow.getLocalBounds().toFloat()));
        const auto snapChip = f.panel.getLocalArea(&snap, synth::theme::toolbarChipBounds(snap));
        EXPECT_FLOAT_EQ(followChip.getY(), snapChip.getY()) << theme.name << ": the chips start in different rows";
        EXPECT_FLOAT_EQ(followChip.getHeight(), snapChip.getHeight()) << theme.name;
        EXPECT_EQ(follow.getY(), snap.getY()) << theme.name << ": the buttons' boxes differ in top";
        EXPECT_EQ(follow.getHeight(), snap.getHeight()) << theme.name << ": the buttons' boxes differ in height";

        const auto bar = f.panel.getBounds().withHeight(40);
        juce::Image with(juce::Image::ARGB, bar.getWidth(), bar.getHeight(), true, juce::SoftwareImageType());
        juce::Image without = with.createCopy();
        {
            juce::Graphics g(with);
            f.panel.paintEntireComponent(g, false);
        }
        const auto home = follow.getBounds();
        follow.setBounds(-200, -200, home.getWidth(), home.getHeight()); // off the bar: nothing of it paints
        {
            juce::Graphics g(without);
            f.panel.paintEntireComponent(g, false);
        }
        int outside = 0, inside = 0;
        for (int y = 0; y < with.getHeight(); ++y)
            for (int x = 0; x < with.getWidth(); ++x)
                if (with.getPixelAt(x, y) != without.getPixelAt(x, y))
                    (notchborder::distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, followChip, kFollowChipRadius) >
                             0.8f
                         ? outside
                         : inside) += 1;
        EXPECT_GT(inside, 20) << theme.name << ": the Follow chip paints nothing";
        EXPECT_EQ(outside, 0) << theme.name << ": something outside the chip's own shape changes with the button";
        f.panel.setLookAndFeel(nullptr);
    }
}

// ---- The metronome: a framed transport button (IconButton Framed) with the same notch, inside its 1 px inset chip.
namespace {

struct MetronomeRig {
    explicit MetronomeRig(const synth::theme::Theme& theme) {
        lf.applyTheme(theme);
        bar.setSize(700, 34);
        button().setLookAndFeel(&lf);
        bar.setVisible(true);
    }
    ~MetronomeRig() { button().setLookAndFeel(nullptr); }
    juce::Button& button() { return bar.getMetronomeButton(); }
    NotchGeometry geometry(const synth::theme::Theme& theme) {
        return {button().getLocalBounds().toFloat().reduced(1.0f), theme.metrics.cornerRadiusSmall, {1.0f, 1.0f}};
    }
    synth::theme::AppLookAndFeel lf;
    synth::ui::TimelineTransportBar bar;
};

} // namespace

// The metronome sits on the transport strip (the panel's bg0) at 26 x 26; its notch reads against the strip, both bar
// colours, and its own fill, lit or not, rest, hover and pressed, in every theme at Soft and Rich depth.
TEST(SideMenuNotchInkSweep, TheMetronomesNotchReadsAgainstTheTransportStripLitUnlitHoveredAndPressedInEveryTheme) {
    for (const auto& base : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich}) {
            const auto theme = atDepth(base, depth);
            for (const auto bar : {theme.colors.bg0, theme.colors.bg1})
                for (const bool lit : {false, true})
                    for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                        MetronomeRig rig(theme);
                        rig.button().setToggleState(lit, juce::dontSendNotification);
                        drive(rig.button(), state);
                        expectNotchReadsOnTheBar(renderOnBar(rig.button(), bar), rig.geometry(theme),
                                                 theme.name + " metronome " + (lit ? "lit " : "unlit ") + name(state) +
                                                     " on " + bar.toDisplayString(false));
                    }
        }
}

// The metronome's notch is the theme's notch ink in every state, with the same 12 px leg as the other three.
TEST(SideMenuNotchInkSweep, TheMetronomesNotchIsTheThemesNotchInkAtTwelvePixelsInEveryState) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto token = theme.colors.menuNotch;
        for (const bool lit : {false, true})
            for (const auto state : {State::Rest, State::Hover, State::Pressed}) {
                MetronomeRig rig(theme);
                rig.button().setToggleState(lit, juce::dontSendNotification);
                drive(rig.button(), state);
                const auto n = rig.geometry(theme);
                const auto img = renderOnBar(rig.button(), theme.colors.bg0);
                const juce::String what = theme.name + juce::String(lit ? " lit " : " unlit ") + name(state);
                EXPECT_GE(synth::ui::sideMenuNotchLegFor(n.radius), 12.0f) << what;
                for (const auto px : {n.at(img, {n.chip.getRight() - 8.5f, n.chip.getBottom() - 2.5f}),
                                      n.at(img, {n.chip.getRight() - 4.0f, n.chip.getBottom() - 3.0f})})
                    EXPECT_LE(std::abs(px.getRed() - token.getRed()) + std::abs(px.getGreen() - token.getGreen()) +
                                  std::abs(px.getBlue() - token.getBlue()),
                              12)
                        << what << ": notch " << px.toDisplayString(false) << ", token "
                        << token.toDisplayString(false);
            }
    }
}

// Kind painted-ignores-own-shape: the metronome's notch paints only inside its framed border, never on or past it.
TEST(SideMenuNotchBorder, TheMetronomesNotchStaysInsideItsFramedBorder) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const bool lit : {false, true})
                for (const auto state : kStates) {
                    theme.treatment.depth = depth;
                    const auto render = [&](bool notch) {
                        auto t = theme;
                        if (!notch)
                            t.colors.menuNotch = juce::Colours::transparentBlack;
                        MetronomeRig rig(t);
                        rig.button().setToggleState(lit, juce::dontSendNotification);
                        rig.button().setState(state);
                        return paintOnBar(rig.button(), t.colors.bg0);
                    };
                    const auto with = render(true);
                    const auto without = render(false);
                    const auto inner =
                        juce::Rectangle<float>(0.0f, 0.0f, (float)with.getWidth(), (float)with.getHeight())
                            .reduced(1.0f + theme.metrics.borderWidth * 0.5f);
                    const float radius = theme.metrics.cornerRadiusSmall - theme.metrics.borderWidth * 0.5f;
                    int inside = 0, outside = 0;
                    for (int y = 0; y < with.getHeight(); ++y)
                        for (int x = 0; x < with.getWidth(); ++x) {
                            if (with.getPixelAt(x, y) == without.getPixelAt(x, y))
                                continue;
                            const float d = distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, inner, radius);
                            (d < 0.8f ? inside : outside) += 1;
                        }
                    const auto what = theme.name + (depth == synth::theme::DepthLevel::Rich ? " rich" : " soft") +
                                      (lit ? " lit" : " unlit") + " state " + juce::String((int)state);
                    EXPECT_GT(inside, 20) << what << ": no notch painted";
                    EXPECT_EQ(outside, 0) << what << ": the notch paints over or past the border";
                }
}
