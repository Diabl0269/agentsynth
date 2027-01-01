// PanelEdgeContrastTests.cpp -- bug kind panel-blends-into-canvas (docs/layout/chrome.md#mod-matrix-panel).
//
// Every panel that floats over the canvas, and every side panel docked beside it, draws an edge that stands out from
// it: the painted edge pixels reach 2:1 against the canvas ground in every built-in theme and Depth level. A new canvas
// overlay or side panel fails its listing test until it is listed here and swept.
//
// Images use SoftwareImageType(): the default native image type reads back zeros on a Windows runner.

#include "../Timeline/AutomationLanes/AutomationLanesModulatorHost.h"
#include "../Timeline/TimelinePanel/TimelinePanelTestFixture.h" // MockProviderTL, the panel keys
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentUndoHistory.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MinimapComponent.h"
#include "UI/Graph/ModMatrixComponent.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/IconButton.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Mixer/MixerStripText.h"
#include "UI/ModuleViews/MorphMap/MorphPlot.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControlChip.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

using synth::theme::DepthLevel;
using synth::ui::MinimapComponent;

constexpr float kMinEdgeContrast = 2.0f;

float luminance(juce::Colour c) {
    const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear(c.getFloatRed()) + 0.7152f * linear(c.getFloatGreen()) + 0.0722f * linear(c.getFloatBlue());
}

float contrast(juce::Colour a, juce::Colour b) {
    const auto x = luminance(a), y = luminance(b);
    return (juce::jmax(x, y) + 0.05f) / (juce::jmin(x, y) + 0.05f);
}

juce::Image paint(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
    return image;
}

template <typename Check>
void inEveryLook(juce::Component& panel, Check check) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {DepthLevel::Flat, DepthLevel::Soft, DepthLevel::Rich}) {
            theme.treatment.depth = depth;
            synth::theme::AppLookAndFeel lnf;
            lnf.applyTheme(theme);
            panel.setLookAndFeel(&lnf);
            SCOPED_TRACE((theme.name + " depth " + juce::String((int)depth)).toStdString());
            check(paint(panel), theme.colors.bg1);
            panel.setLookAndFeel(nullptr);
        }
}

TEST(PanelEdgeContrast, EveryComponentOverTheCanvasIsListedAndSwept) {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor(engine, &undo);
    int panels = 0;
    juce::StringArray others;
    for (auto* child : editor.getChildren()) {
        if (dynamic_cast<ModMatrixComponent*>(child) != nullptr || dynamic_cast<MinimapComponent*>(child) != nullptr)
            ++panels;
        else
            others.add(child->getComponentID());
    }
    EXPECT_EQ(panels, 2);
    others.sort(false);
    // Not panels: the canvas content (no id), a drag's edge marker, the mod-ring pump and the frame probe. A new child
    // that is a panel joins the sweep below and uses panelEdgeColour.
    EXPECT_EQ(others.joinIntoString(","), ",canvasEdgeLimitMarker,canvasFrameState,modRingPump");
}

TEST(PanelEdgeContrast, ModMatrixLeftEdgeStandsOutOverItsFullHeight) {
    AudioEngine engine;
    ModMatrixComponent matrix(engine);
    matrix.setBounds(0, 0, 600, 400);
    inEveryLook(matrix, [](const juce::Image& image, juce::Colour ground) {
        for (int y = 0; y < image.getHeight(); ++y)
            ASSERT_GE(contrast(image.getPixelAt(0, y), ground), kMinEdgeContrast) << "y " << y;
        for (int x = 0; x < image.getWidth(); ++x)
            ASSERT_GE(contrast(image.getPixelAt(x, 0), ground), kMinEdgeContrast) << "x " << x;
    });
}

TEST(PanelEdgeContrast, MinimapFrameStandsOut) {
    MinimapComponent minimap;
    minimap.setBounds(0, 0, 200, 140);
    inEveryLook(minimap, [](const juce::Image& image, juce::Colour ground) {
        const int midX = image.getWidth() / 2, midY = image.getHeight() / 2;
        for (const auto p : {juce::Point<int>(0, midY), juce::Point<int>(image.getWidth() - 1, midY),
                             juce::Point<int>(midX, 0), juce::Point<int>(midX, image.getHeight() - 1)})
            EXPECT_GE(contrast(image.getPixelAt(p.x, p.y), ground), kMinEdgeContrast) << p.toString();
    });
}

// ---- the side panels docked beside the canvas ----

class DockedPanelEdge : public TimelinePanelIntegrationTest {
protected:
    // A window with every side panel open: the library on the left, the Undo History and the AI panel on the right.
    static void openSidePanels(MainComponent& mc) {
        mc.setSize(1600, 1200);
        mc.simulateToggleAiPanelClick();
        MainComponentUndoHistory::toggle(mc);
    }
};

TEST_F(DockedPanelEdge, EverySidePanelOfTheWindowIsListedAndSwept) {
    MainComponent mc(std::make_unique<MockProviderTL>());
    openSidePanels(mc);
    mc.simulateToggleBottomPanelClick();
    int listed = 0;
    for (auto* child : mc.getChildren()) {
        // A side panel: showing, tall (the bottom strips are not) and narrow (the toolbar and overlays are not).
        if (!child->isVisible() || child->getHeight() <= mc.getHeight() / 2 || child->getWidth() >= mc.getWidth() / 2)
            continue;
        const bool known = dynamic_cast<synth::AIChatComponent*>(child) != nullptr ||
                           dynamic_cast<synth::ui::UndoHistoryPanel*>(child) != nullptr ||
                           dynamic_cast<synth::ui::LibrarySidebarViews*>(child) != nullptr;
        EXPECT_TRUE(known) << "a new side panel joins the sweep below and draws panelEdgeColour: "
                           << child->getComponentID() << " " << child->getBounds().toString();
        listed += known ? 1 : 0;
    }
    EXPECT_EQ(listed, 3);
}

// The top row stands out too: without it a panel reads as part of the toolbar above it.
void expectTopEdge(const juce::Image& image, juce::Colour canvas) {
    for (int x = 0; x < image.getWidth(); ++x)
        ASSERT_GE(contrast(image.getPixelAt(x, 0), canvas), kMinEdgeContrast) << "x " << x;
}

// The column of `image` at `x` stands out from the canvas and from the window ground the bottom panel sits on.
void expectEdgeColumn(const juce::Image& image, int x, juce::Colour canvas) {
    for (int y = 0; y < image.getHeight(); ++y)
        ASSERT_GE(contrast(image.getPixelAt(x, y), canvas), kMinEdgeContrast) << "y " << y;
}

TEST_F(DockedPanelEdge, TheAiPanelAndUndoHistoryLeftEdgesAndTheLibraryRightEdgeStandOut) {
    MainComponent mc(std::make_unique<MockProviderTL>());
    openSidePanels(mc);
    auto* history = MainComponentUndoHistory::panelOf(mc);
    ASSERT_NE(history, nullptr);
    {
        SCOPED_TRACE("AI panel");
        inEveryLook(mc.getAiChatComponent(), [](const juce::Image& image, juce::Colour canvas) {
            expectEdgeColumn(image, 0, canvas);
            expectTopEdge(image, canvas);
        });
    }
    {
        SCOPED_TRACE("Undo History");
        inEveryLook(*history, [](const juce::Image& image, juce::Colour canvas) {
            expectEdgeColumn(image, 0, canvas);
            expectTopEdge(image, canvas);
        });
    }
    {
        SCOPED_TRACE("Library");
        inEveryLook(mc.getLibrarySidebarForTest(), [](const juce::Image& image, juce::Colour canvas) {
            expectEdgeColumn(image, image.getWidth() - 1, canvas);
            expectTopEdge(image, canvas);
        });
    }
}

// ---- the XY pad cursor stays clear of its focus ring ----

constexpr float kMinClear = 1.0f;

// The cursor at an edge or corner reached into the focus ring's band and hid under it.
TEST(XYPadFocusRingClear, TheCursorStaysClearOfTheRingAtEveryEdgeAndCornerInEveryTheme) {
    const float kPi = 3.14159265f;
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        synth::ui::CardXYPad pad;
        pad.setLookAndFeel(&lnf);
        // The ring's band is the plate less the rounded rectangle its inner edge draws.
        const float thickness = synth::ui::focusRingThickness(theme);
        const auto plate = pad.plateArea();
        const auto inner = plate.reduced(thickness);
        const float innerRadius = std::max(0.0f, synth::ui::morphplot::kCornerRadius - thickness);
        juce::Path clear;
        clear.addRoundedRectangle(inner.getX() + kMinClear, inner.getY() + kMinClear, inner.getWidth() - 2 * kMinClear,
                                  inner.getHeight() - 2 * kMinClear, innerRadius);
        for (const float x : {0.0f, 0.5f, 1.0f})
            for (const float y : {0.0f, 0.5f, 1.0f}) {
                const auto centre = pad.pixelsFor(x, y);
                const float reach = synth::ui::morphplot::kCursorReach - 0.01f; // the clear band's own edge is exact
                for (int i = 0; i < 64; ++i) {
                    const float angle = 2.0f * kPi * (float)i / 64.0f;
                    const juce::Point<float> edge(centre.x + std::cos(angle) * reach,
                                                  centre.y + std::sin(angle) * reach);
                    ASSERT_TRUE(clear.contains(edge.x, edge.y))
                        << theme.name << " at " << x << "," << y << " angle " << i << " of 64";
                }
            }
        pad.setLookAndFeel(nullptr);
    }
}

// Without a look and feel of its own the pad falls back to the default theme and still has a plot to move in.
TEST(XYPadFocusRingClear, ThePlotKeepsAPositiveSizeWithoutAnAppLookAndFeel) {
    synth::ui::CardXYPad pad;
    EXPECT_GT(pad.plotArea().getWidth(), 40.0f);
    EXPECT_EQ(pad.plotArea().getWidth(), pad.plotArea().getHeight());
}

} // namespace

// The chip style's border is the shared control edge, whatever the button sits on.
TEST(ButtonStylesTests, ChipBorderDefaultsToContrastWithTheWindowBackground) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        juce::TextButton button;
        synth::theme::applyChipStyle(button, theme.colors);
        EXPECT_EQ(button.findColour(juce::ComboBox::outlineColourId),
                  synth::theme::controlEdge(theme.colors, theme.colors.surfaceHi))
            << theme.name;
    }
}

TEST(ButtonStylesTests, ChipBorderReachesContrastOnASurfaceTile) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto& c = theme.colors;
        juce::TextButton button;
        synth::theme::applyChipStyle(button, c, {c.surface});
        const auto border = button.findColour(juce::ComboBox::outlineColourId);
        EXPECT_GE(synth::theme::contrastBetween(border, c.bg0), 3.0) << theme.name;
        EXPECT_GE(synth::theme::contrastBetween(border, c.bg0.overlaidWith(c.surface)), 3.0) << theme.name;
    }
}

// Regression test for FRO2960: an off toggle pill's outline was the raw hairline `border`, below the 3:1 floor a chip
// border reaches. A 2 px stroke makes the top-edge pixel the pure outline colour (no antialiased blend).
TEST(ButtonStylesTests, OffTogglePillBorderReachesContrastOnTheSurfaceAndTheWindowBackground) {
    for (auto theme : synth::theme::builtInThemes()) {
        theme.metrics.borderWidth = 2.0f;
        synth::theme::AppLookAndFeel lnf;
        lnf.applyTheme(theme);
        juce::ToggleButton pill("Pill");
        synth::ui::setTogglePillStyle(pill, true);
        pill.setLookAndFeel(&lnf);
        pill.setBounds(0, 0, 80, 22);
        const auto image = paint(pill);
        const auto edge = image.getPixelAt(40, 1);
        EXPECT_GE(contrast(edge, theme.colors.surface), 3.0f) << theme.name;
        EXPECT_GE(contrast(edge, theme.colors.bg0), 3.0f) << theme.name;
        pill.setLookAndFeel(nullptr);
    }
}

// ---- the 3:1 edge of controls ----
//
// Bug kind sibling-gap (docs/layout/theming.md#buttons). The sweep finds the widgets itself: every button, combo box
// and mixer strip in a real window, plus one of each shared button style. A widget is judged when its edge comes from
// the theme's border token, which the sweep learns by painting it twice with two different tokens: the pixels that
// change at the middle of a straight edge are that edge. There is no list of names to be left off.

namespace control_edge_test {

using synth::theme::AppLookAndFeel;
using synth::theme::Theme;

constexpr double kEdgeFloor = 3.0; // WCAG 1.4.11
constexpr int kShortestStraightSide = 12;
constexpr int kEdgeDepth = 3; // how far in from the outer pixel a border may be stroked

/** Every surface a control can sit on, opaque: the window, the canvas, a panel, a raised panel, a selected strip. */
inline std::vector<juce::Colour> grounds(const synth::theme::Colors& c) {
    const auto window = c.bg0.withAlpha(1.0f);
    const auto surface = window.overlaidWith(c.surface);
    return {window, window.overlaidWith(c.bg1), surface, window.overlaidWith(c.surfaceHi),
            surface.overlaidWith(c.accent.withAlpha(synth::ui::kSelectionWashAlpha))};
}

/** One theme and the same theme with another border token. */
struct Looks {
    explicit Looks(const Theme& theme)
        : theme(theme)
        , moved(theme) {
        moved.colors.border = juce::Colour(0xff00ff00);
        shipped.applyTheme(theme);
        shifted.applyTheme(moved);
    }
    Theme theme, moved;
    AppLookAndFeel shipped, shifted;
};

inline void collect(juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : root.getChildren()) {
        const bool widget = dynamic_cast<juce::Button*>(child) != nullptr ||
                            dynamic_cast<juce::ComboBox*>(child) != nullptr ||
                            dynamic_cast<synth::ui::StripBackdrop*>(child) != nullptr;
        if (widget && child->getWidth() >= 8 && child->getHeight() >= 8)
            out.push_back(child);
        collect(*child, out);
    }
}

inline juce::Image render(juce::Component& c, juce::LookAndFeel& lf, juce::Colour ground) {
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    c.setLookAndFeel(&lf);
    {
        juce::Graphics g(img);
        g.fillAll(ground);
        c.paintEntireComponent(g, true);
    }
    c.setLookAndFeel(nullptr);
    return img;
}

inline juce::String describe(juce::Component& c) {
    auto name = c.getComponentID();
    if (auto* b = dynamic_cast<juce::Button*>(&c))
        name << " '" << b->getButtonText() << "'";
    name << " " << c.getTitle() << " " << c.getWidth() << "x" << c.getHeight();
    return name;
}

/** Judges `asShipped` (painted with the theme) against `asMoved` (the same widget, another border token), in its
 *  present state. Returns the number of edges found. */
inline int judge(juce::Component& asShipped, juce::Component& asMoved, Looks& looks, const juce::String& state) {
    const auto all = grounds(looks.theme.colors);
    const auto a = render(asShipped, looks.shipped, all[2]);
    const auto b = render(asMoved, looks.shifted, all[2]);
    const int w = a.getWidth(), h = a.getHeight();
    struct Side {
        const char* name;
        juce::Point<int> outer, inward;
    };
    const Side sides[] = {{"top", {w / 2, 0}, {0, 1}},
                          {"bottom", {w / 2, h - 1}, {0, -1}},
                          {"left", {0, h / 2}, {1, 0}},
                          {"right", {w - 1, h / 2}, {-1, 0}}};
    int edges = 0;
    for (const auto& side : sides) {
        // A side this short is all corner, with no straight edge to sample.
        if ((side.inward.x == 0 ? w : h) < kShortestStraightSide)
            continue;
        double best = 0.0;
        juce::Colour seen;
        juce::String samples; // what was read, for a failure seen only on another platform's fonts
        for (int depth = 0; depth < kEdgeDepth; ++depth) {
            const auto p = side.outer + side.inward * depth;
            const auto x = a.getPixelAt(p.x, p.y), y = b.getPixelAt(p.x, p.y);
            samples << " (" << p.x << "," << p.y << ") " << x.toDisplayString(true) << "/" << y.toDisplayString(true);
            if (std::abs(x.getRed() - y.getRed()) + std::abs(x.getGreen() - y.getGreen()) +
                    std::abs(x.getBlue() - y.getBlue()) <=
                8)
                continue;
            double worst = 100.0;
            for (const auto ground : all)
                worst = std::min(worst, synth::theme::contrastBetween(x, ground));
            if (worst > best) {
                best = worst;
                seen = x;
            }
        }
        if (best <= 0.0)
            continue; // no border edge on this side
        ++edges;
        EXPECT_GE(best, kEdgeFloor) << looks.theme.name << " " << state << " " << side.name << " edge "
                                    << seen.toDisplayString(false) << ": " << describe(asShipped) << " at "
                                    << asShipped.getBounds().toString() << " on ground "
                                    << all[2].toDisplayString(false) << ", shipped/moved pixels:" << samples;
    }
    return edges;
}

/** For an edge that is an accent, not derived from the border token (so a moved token finds none): the strongest pixel
 *  at the middle of the top and left sides holds the floor against every ground. */
inline void expectDrawnEdge(juce::Component& c, Looks& looks, const juce::String& state) {
    const auto all = grounds(looks.theme.colors);
    const bool wasEnabled = c.isEnabled(); // a disabled look is not held to the floor
    c.setEnabled(true);
    const auto image = render(c, looks.shipped, all[2]);
    c.setEnabled(wasEnabled);
    for (const bool top : {true, false}) {
        double best = 0.0;
        for (int depth = 0; depth < kEdgeDepth; ++depth) {
            const auto pixel =
                top ? image.getPixelAt(image.getWidth() / 2, depth) : image.getPixelAt(depth, image.getHeight() / 2);
            double worst = 100.0;
            for (const auto ground : all)
                worst = std::min(worst, synth::theme::contrastBetween(pixel, ground));
            best = std::max(best, worst);
        }
        EXPECT_GE(best, kEdgeFloor) << looks.theme.name << " " << state << (top ? " top: " : " left: ") << describe(c);
    }
}

/** Judges a widget off and, for a button, on; a disabled or dimmed look is not judged. Returns the edges found. */
inline int judgeStates(juce::Component& asShipped, juce::Component& asMoved, Looks& looks) {
    if (AppLookAndFeel::paintsDimmed(asShipped) && asShipped.isEnabled())
        return 0;
    const bool wasEnabled = asShipped.isEnabled();
    asShipped.setEnabled(true);
    asMoved.setEnabled(true);
    int edges = 0;
    auto* a = dynamic_cast<juce::Button*>(&asShipped);
    auto* b = dynamic_cast<juce::Button*>(&asMoved);
    if (a == nullptr) {
        edges = judge(asShipped, asMoved, looks, "at rest");
    } else {
        const bool was = a->getToggleState();
        for (const bool on : {false, true}) {
            a->setToggleState(on, juce::dontSendNotification);
            b->setToggleState(on, juce::dontSendNotification);
            edges += judge(asShipped, asMoved, looks, on ? "on" : "off");
        }
        a->setToggleState(was, juce::dontSendNotification);
        b->setToggleState(was, juce::dontSendNotification);
    }
    asShipped.setEnabled(wasEnabled);
    asMoved.setEnabled(wasEnabled);
    return edges;
}

/** Judges every widget under `root`. */
inline int sweep(juce::Component& root, Looks& looks) {
    std::vector<juce::Component*> widgets;
    collect(root, widgets);
    int edges = 0;
    for (auto* widget : widgets)
        edges += judgeStates(*widget, *widget, looks);
    return edges;
}

/** One of each shared button style, styled with `theme`. */
struct StyleGallery : juce::Component {
    explicit StyleGallery(const Theme& theme) {
        synth::theme::applyOutlinedStyle(outlined, theme.colors);
        synth::theme::applyChipStyle(chip, theme.colors, {theme.colors.surface});
        pill.getProperties().set(AppLookAndFeel::kTogglePillProperty, true);
        int y = 0;
        for (auto* c : {(juce::Component*)&plain, (juce::Component*)&outlined, (juce::Component*)&chip,
                        (juce::Component*)&pill, (juce::Component*)&framed, (juce::Component*)&combo}) {
            addAndMakeVisible(*c);
            c->setBounds(0, y, 64, 24);
            y += 30;
        }
        setSize(64, y);
    }
    juce::TextButton plain{"M"}, outlined{"Edit"}, chip{"Try"};
    juce::ToggleButton pill{"Loop"};
    synth::ui::IconButton framed{"framed", synth::theme::Glyph::PinOn, synth::ui::IconButton::Style::Framed};
    juce::ComboBox combo;
};

} // namespace control_edge_test

using namespace control_edge_test;

TEST(ControlEdgeContrast, EverySharedButtonStyleHasAThreeToOneEdgeOffAndOnInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        Looks looks(theme);
        StyleGallery shipped(looks.theme), moved(looks.moved);
        std::vector<juce::Component*> a, b;
        collect(shipped, a);
        collect(moved, b);
        ASSERT_EQ(a.size(), b.size());
        for (size_t i = 0; i < a.size(); ++i)
            EXPECT_GT(judgeStates(*a[i], *b[i], looks), 0) << theme.name << ": no edge on " << describe(*a[i]);
    }
}

// The Scale Assist keys are narrow and their note names are drawn in the system font, which is wider on some platforms
// than others. Sweeping the width makes the name meet the edge on any font: it must never change the edge's pixels.
TEST(ControlEdgeContrast, APianoKeysNameNeverPaintsOverItsSideEdgesOrLosesItsSharp) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        for (int width = 9; width <= 24; ++width) {
            for (const bool black : {false, true}) {
                for (const bool on : {false, true}) {
                    const auto key = [&](const juce::String& name) {
                        juce::ToggleButton button(name);
                        button.setBounds(0, 0, width, 18);
                        button.setToggleState(on, juce::dontSendNotification);
                        juce::Image img(juce::Image::ARGB, width, 18, true, juce::SoftwareImageType());
                        juce::Graphics g(img);
                        synth::theme::paintKeyToggle(g, button, theme, black, false, false);
                        return img;
                    };
                    const auto blank = key({});
                    for (const auto* name : {"C#", "G#", "C"}) {
                        const auto named = key(name);
                        for (const int x : {0, width - 1})
                            for (int y = 6; y <= 11; ++y)
                                EXPECT_EQ(named.getPixelAt(x, y).toString(), blank.getPixelAt(x, y).toString())
                                    << theme.name << " " << name << " width " << width << " on " << on << " black "
                                    << black << " pixel " << x << "," << y;
                    }
                    if (width >= 13) { // the narrowest key the panel lays out
                        const auto sharp = key("C#"), natural = key("C");
                        int differing = 0;
                        for (int x = 0; x < width; ++x)
                            for (int y = 0; y < 18; ++y)
                                differing += sharp.getPixelAt(x, y) != natural.getPixelAt(x, y) ? 1 : 0;
                        EXPECT_GT(differing, 0) << theme.name << ": C# reads as C at width " << width;
                    }
                }
            }
        }
    }
}

class ControlEdgeContrastWindow : public TimelinePanelIntegrationTest {};

TEST_F(ControlEdgeContrastWindow, EveryButtonComboAndStripOfTheWindowHasAThreeToOneEdgeInEveryTheme) {
    MainComponent mc(std::make_unique<MockProviderTL>());
    mc.setSize(1400, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    mc.simulateAddAudioTrackClick();
    mc.simulateAddAudioTrackClick();
    mc.simulateToggleBottomPanelClick();
    mc.getBottomDock().setActiveTab(synth::ui::BottomDockComponent::Tab::Mixer);
    std::vector<juce::Component*> widgets;
    collect(mc, widgets);
    std::vector<juce::Component*> strips;
    for (auto* w : widgets)
        if (dynamic_cast<synth::ui::StripBackdrop*>(w) != nullptr)
            strips.push_back(w);
    ASSERT_GE(strips.size(), 2u);
    for (const auto& theme : synth::theme::builtInThemes()) {
        Looks looks(theme);
        EXPECT_GT(sweep(mc, looks), 40) << theme.name << ": the sweep found too few edges to mean anything";
        std::vector<juce::Component*> now;
        collect(mc, now);
        for (auto* w : now)
            if (dynamic_cast<synth::ui::StripBackdrop*>(w) != nullptr)
                EXPECT_GT(judge(*w, *w, looks, "strip"), 0) << theme.name << ": a strip draws no edge";
    }
}

// The chips of an automation lane and an LFO row exist only once a lane is unfolded, so the window above has none.
TEST(ControlEdgeContrast, EveryLaneChipAndShapeButtonHasAThreeToOneEdgeInEveryTheme) {
    modulator_rows_test::HostedLanes h;
    h.host.modulators = {modulator_rows_test::lfoInfo("1")};
    const auto bass = h.f.doc.addTrack(synth::TrackKind::Midi, "Bass");
    h.f.addLane(bass, "cutoff");
    h.f.panel.setTrackAutomationExpanded(bass, true);
    for (const auto& theme : synth::theme::builtInThemes()) {
        Looks looks(theme);
        std::vector<juce::Component*> widgets;
        collect(h.f.panel, widgets);
        int laneChips = 0, shapeButtons = 0;
        for (auto* w : widgets) {
            const int edges = judgeStates(*w, *w, looks);
            if (auto* chip = dynamic_cast<synth::ui::LaneControlChip*>(w); chip != nullptr && edges > 0) {
                ++laneChips;
                // A hidden chip is still pressable, so its edge holds the same floor.
                chip->setDimmed(true);
                EXPECT_GT(judgeStates(*chip, *chip, looks), 0) << theme.name << ": dimmed " << describe(*chip);
                chip->setDimmed(false);
                // Lit (a mode is on) and pencil are painter flags of their own, not the toggle state.
                chip->setLit(true);
                expectDrawnEdge(*chip, looks, "lit");
                chip->setLit(false);
                chip->setPencil(true);
                expectDrawnEdge(*chip, looks, "pencil");
                chip->setPencil(false);
            }
            if (dynamic_cast<synth::ui::ModulatorShapeBox*>(w) != nullptr && edges > 0)
                ++shapeButtons;
        }
        EXPECT_GT(laneChips, 0) << theme.name;
        EXPECT_EQ(shapeButtons, 1) << theme.name;
    }
}
