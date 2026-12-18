// FocusRegionOutlineFadeTests.cpp -- a focus-region root that fades its outline: the outline eases in and out
// instead of popping when the keys go elsewhere (a popover opening over the panel takes them).
#include "UI/Layout/FocusRegionOutlineFade.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::FocusRegionOutlineFade;
using synth::ui::ShownFade;

struct Root : juce::Component {
    Root() { setSize(60, 40); }
    void paintOverChildren(juce::Graphics& g) override { outline.paint(g); }
    FocusRegionOutlineFade outline{*this};
};

// The outline's alpha as drawn on the root's left edge.
float edgeAlpha(Root& root) {
    juce::Image image(juce::Image::ARGB, 60, 40, true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        root.paintEntireComponent(g, false);
    }
    return image.getPixelAt(0, 20).getFloatAlpha();
}

class FocusRegionOutlineFadeTest : public ::testing::Test {
protected:
    void SetUp() override { ShownFade::setAnimateOffScreenForTest(true); }
    void TearDown() override {
        ShownFade::setAnimateOffScreenForTest(false);
        synth::ui::regionOutlinesShownForTest() = false;
    }
};

} // namespace

// Regression test for FRO2951: the AI panel's outline vanished in one frame when a popover took the keys.
TEST_F(FocusRegionOutlineFadeTest, TheOutlineEasesOutInsteadOfVanishingInOneFrame) {
    Root root;
    synth::ui::regionOutlinesShownForTest() = true;
    edgeAlpha(root); // the paint that sees the keys arrive starts the outline
    const float lit = edgeAlpha(root);
    EXPECT_GT(lit, 0.2f);

    synth::ui::regionOutlinesShownForTest() = false; // the keys leave
    EXPECT_NEAR(edgeAlpha(root), lit, 0.01f);        // the paint that sees it still shows the whole outline
    root.outline.fadeForTest().stepForTest(55.0);
    const float half = edgeAlpha(root);
    EXPECT_GT(half, 0.05f);
    EXPECT_LT(half, lit - 0.05f);
    root.outline.fadeForTest().stepForTest(1000.0);
    EXPECT_NEAR(edgeAlpha(root), 0.0f, 0.01f);
}

TEST_F(FocusRegionOutlineFadeTest, TheOutlineAppearsAtOnce) {
    Root root;
    synth::ui::regionOutlinesShownForTest() = true;
    EXPECT_GT(edgeAlpha(root), 0.2f); // the first paint after the keys arrive already shows it whole
}
