// PanelEdgeContrastTests.cpp -- bug kind panel-blends-into-canvas (docs/layout/chrome.md#mod-matrix-panel).
//
// Every panel that floats over the canvas draws an edge that stands out from it: the painted edge pixels reach 2:1
// against the canvas ground in every built-in theme and Depth level. A new canvas overlay fails the first test until it
// is listed here and swept.
//
// Images use SoftwareImageType(): the default native image type reads back zeros on a Windows runner.

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MinimapComponent.h"
#include "UI/Graph/ModMatrixComponent.h"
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
