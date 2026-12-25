// PanelEdgeContrastTests.cpp -- bug kind panel-blends-into-canvas (docs/layout/chrome.md#mod-matrix-panel).
//
// Every panel that floats over the canvas, and every side panel docked beside it, draws an edge that stands out from
// it: the painted edge pixels reach 2:1 against the canvas ground in every built-in theme and Depth level. A new canvas
// overlay or side panel fails its listing test until it is listed here and swept.
//
// Images use SoftwareImageType(): the default native image type reads back zeros on a Windows runner.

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
#include "UI/Layout/FocusRing.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/ModuleViews/MorphMap/MorphPlot.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"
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
        inEveryLook(mc.getAiChatComponent(),
                    [](const juce::Image& image, juce::Colour canvas) { expectEdgeColumn(image, 0, canvas); });
    }
    {
        SCOPED_TRACE("Undo History");
        inEveryLook(*history,
                    [](const juce::Image& image, juce::Colour canvas) { expectEdgeColumn(image, 0, canvas); });
    }
    {
        SCOPED_TRACE("Library");
        inEveryLook(mc.getLibrarySidebarForTest(), [](const juce::Image& image, juce::Colour canvas) {
            expectEdgeColumn(image, image.getWidth() - 1, canvas);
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

// The chip style's border: 3:1 against bg0 by default, and against the button's own backdrop when it is named.
TEST(ButtonStylesTests, ChipBorderDefaultsToContrastWithTheWindowBackground) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        juce::TextButton button;
        synth::theme::applyChipStyle(button, theme.colors);
        EXPECT_EQ(button.findColour(juce::ComboBox::outlineColourId),
                  synth::theme::nudgeToContrast(theme.colors.border, {theme.colors.bg0}, 3.0))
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
