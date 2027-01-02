// EQDotSizeTests.cpp -- bug kind window-smaller-than-card: the EQ window's dots, grab area and text are never smaller
// than the card looks on screen, grow with the window without a jump, and every window the app opens is accounted for.
// Bug kind uneven-scale-in-window: the hint line, band chips and key list under the curve grow in step with the dots,
// are their own size up to the opening size, and never overlap.

#include "../SourceScan.h"
#include "UI/ModuleViews/EQDotMetrics.h"
#include "UI/ModuleViews/EQHintLine.h"
#include "UI/ModuleViews/EQKeyList.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>

namespace {

// The card curve's size (ModuleComponentEQCard.cpp) and the EQ window's smallest and opening content sizes.
constexpr int kCardCurveW = 384, kCardCurveH = 150;
constexpr int kOpenW = 820, kOpenH = 494;

// How far from a dot's centre a press still grabs it, in the curve's own pixels.
float grabRadius(EQCurveComponent& curve) {
    const auto centre = curve.bandPosition(curve.getBands()[0]);
    float radius = 0.0f;
    while (radius < 200.0f && curve.hitTestBand(centre.translated(radius + 0.5f, 0.0f)) == 0)
        radius += 0.5f;
    return radius;
}

struct CardAtZoom {
    explicit CardAtZoom(ParametricEQModule& eq, float zoom)
        : curve(eq) {
        canvas.setBounds(0, 0, 1000, 600);
        canvas.addAndMakeVisible(curve);
        canvas.setTransform(juce::AffineTransform::scale(zoom));
        curve.setBounds(0, 0, kCardCurveW, kCardCurveH);
    }
    juce::Component canvas;
    EQCurveComponent curve;
};

} // namespace

TEST(EQDotSize, TheWindowScaleNeverFallsBelowTheCardAndGrowsWithoutAJump) {
    using synth::ui::eqWindowDotScale;
    for (const float zoom : {0.1f, 0.5f, 1.0f, 1.5f, 2.0f}) {
        float previous = eqWindowDotScale({0, 0, 100, 60}, zoom);
        for (int w = 100; w <= 2600; ++w) {
            const float now = eqWindowDotScale({0, 0, w, w * 9 / 16}, zoom);
            ASSERT_GE(now, juce::jmax(1.0f, zoom)) << "width " << w << " zoom " << zoom;
            ASSERT_GE(now, previous) << "never shrinks as the window grows";
            ASSERT_LT(now - previous, 0.01f) << "no jump at width " << w;
            previous = now;
        }
        EXPECT_FLOAT_EQ(previous, juce::jmax(1.0f, zoom) + synth::ui::kEqDotMaxGrowth);
    }
}

// Regression test for FRO1901: the window's dots stayed a fixed size, so they looked smaller than a zoomed-in card's.
TEST(EQDotSize, TheWindowsDotIsAtLeastAsLargeAsTheCardLooks) {
    juce::MessageManager::getInstance();
    ParametricEQModule eq;
    eq.setBandEnabled(0, true);
    for (const float zoom : {0.5f, 1.0f, 1.5f, 2.0f}) {
        CardAtZoom card(eq, zoom);
        EQWindow window(eq);
        for (const auto size : {juce::Point<int>(EQWindow::kMinWidth, EQWindow::kMinHeight), {kOpenW, kOpenH}}) {
            window.setSize(size.x, size.y);
            EXPECT_GE(grabRadius(window.getCurve()), grabRadius(card.curve) * zoom)
                << "zoom " << zoom << " window " << size.x << "x" << size.y;
            EXPECT_GE(window.getCurve().dotScale(), card.curve.dotScale() * zoom) << "the text and dots use it too";
        }
        EXPECT_FLOAT_EQ(card.curve.dotScale(), 1.0f) << "the card draws as it always did";
    }
}

TEST(EQDotSize, ABiggerWindowGrowsTheDots) {
    juce::MessageManager::getInstance();
    ParametricEQModule eq;
    eq.setBandEnabled(0, true);
    EQWindow window(eq);
    window.setSize(EQWindow::kMinWidth, EQWindow::kMinHeight);
    const float smallest = grabRadius(window.getCurve());
    window.setSize(kOpenW, kOpenH);
    const float opening = grabRadius(window.getCurve());
    window.setSize(1500, 900);
    EXPECT_GT(opening, smallest);
    EXPECT_GT(grabRadius(window.getCurve()), opening);
}

namespace {

// Every Source file that opens a window of its own, and how its sizes compare with the card's. Add a new window here:
// a module's window is checked above (as the EQ's is) or, if it cannot be yet, named as a gap.
struct WindowSite {
    const char* file;
    const char* what;
    enum Kind { checked, knownGap, notAModuleWindow } kind;
};

constexpr WindowSite kWindowSites[] = {
    {"Source/UI/ModuleViews/AllEqs/AllEqsHost.cpp", "All EQs window, opened", WindowSite::checked},
    {"Source/UI/ModuleViews/AllEqs/AllEqsWindow.h", "All EQs window", WindowSite::checked},
    // Known gaps: these draw at fixed pixel sizes while their card is drawn at the canvas zoom. Only shrinks.
    {"Source/UI/Graph/ModuleComponent/SamplerChrome/SamplerMapWindow.cpp", "Sampler map window", WindowSite::knownGap},
    {"Source/UI/ModuleViews/ShapeEditor/ShapeEditorWindow.cpp", "LFO and Filter shape window", WindowSite::knownGap},
    {"Source/UI/ModuleViews/ModCurve/ModCurveWindow.cpp", "Modulation curve window", WindowSite::knownGap},
    {"Source/UI/Assistant/SignInDialog.cpp", "sign-in dialog", WindowSite::notAModuleWindow},
    {"Source/UI/Graph/GraphEditor/GraphEditorMacroPrompts.cpp", "macro prompts", WindowSite::notAModuleWindow},
    {"Source/UI/Layout/DetachablePanelHost/DetachedPanelWindow.h", "a detached panel", WindowSite::notAModuleWindow},
    {"Source/Main.cpp", "the main window", WindowSite::notAModuleWindow},
    {"Source/MainComponent/MainComponentCallbacks.cpp", "app dialogs", WindowSite::notAModuleWindow},
    {"Source/MainComponent/MainComponentRenderToAudio.cpp", "render dialogs", WindowSite::notAModuleWindow},
    {"Source/MainComponent/MainComponentSetupToolbar.cpp", "toolbar dialogs", WindowSite::notAModuleWindow},
    {"Source/Plugin/Hosting/HostedPluginEditorWindow.h", "a hosted plugin's own editor, drawn by the plugin",
     WindowSite::notAModuleWindow},
};

constexpr int kKnownGapCount = 3;

} // namespace

TEST(WindowNotSmallerThanCard, EveryWindowSiteIsCheckedOrNamedAsAGap) {
    using namespace synth::test::source_scan;
    const std::regex opens(R"(launch(NonModal)?Dialog\s*\(|public\s+juce::(Dialog|Document|Resizable)Window\b)");
    std::set<std::string> found;
    for (const auto& [file, n] : countCallSites(opens, "Source/UI/Layout/PopupMotion",
                                                {"launchDialog", "launchNonModalDialog", "juce::DialogWindow",
                                                 "juce::DocumentWindow", "juce::ResizableWindow"}))
        found.insert(file);

    std::set<std::string> listed;
    int gaps = 0;
    for (const auto& site : kWindowSites) {
        listed.insert(site.file);
        gaps += site.kind == WindowSite::knownGap ? 1 : 0;
    }
    for (const auto& file : found)
        EXPECT_TRUE(listed.count(file)) << file << " opens a window: add it to kWindowSites";
    for (const auto& file : listed)
        EXPECT_TRUE(found.count(file)) << file << " opens no window any more: remove it from kWindowSites";
    EXPECT_LE(gaps, kKnownGapCount) << "the known gaps only shrink";
}

namespace {

struct TextRig {
    explicit TextRig(int bands = 3) {
        juce::MessageManager::getInstance();
        for (int b = 0; b < bands; ++b)
            eq.setBandEnabled(b, true);
        window = std::make_unique<EQWindow>(eq);
    }
    juce::Rectangle<int> onScreen(juce::Component& part) const {
        return window->getLocalArea(&part, part.getLocalBounds());
    }
    juce::Rectangle<int> chip() { return onScreen(*window->getStrip().getAddChip()); }
    juce::Rectangle<int> hint() { return onScreen(window->getHintForTest()); }
    float dots() { return window->getCurve().dotScale(); }
    ParametricEQModule eq;
    std::unique_ptr<EQWindow> window;
};

constexpr int kChipHeight = 22;

void expectPartsApart(TextRig& rig) {
    auto& curve = rig.window->getCurve();
    EXPECT_LE(curve.getBottom(), rig.hint().getY());
    for (const int band : rig.window->getStrip().getChipBands()) {
        const auto chip = rig.onScreen(*rig.window->getStrip().getChip(band));
        EXPECT_GE(chip.getY(), rig.hint().getBottom()) << "band " << band;
        EXPECT_TRUE(rig.window->getLocalBounds().contains(chip)) << "band " << band << " " << chip.toString();
    }
}

} // namespace

TEST(EQWindowTextScale, TheTextIsItsOwnSizeUpToTheOpeningSize) {
    TextRig rig;
    for (const auto size : {juce::Point<int>{EQWindow::kMinWidth, EQWindow::kMinHeight},
                            juce::Point<int>{EQWindow::kDefaultWidth, EQWindow::kDefaultHeight}}) {
        rig.window->setSize(size.x, size.y);
        EXPECT_EQ(rig.chip().getHeight(), kChipHeight) << size.toString();
        EXPECT_EQ(rig.hint().getHeight(), synth::ui::EQHintLine::kHeight) << size.toString();
        EXPECT_TRUE(rig.window->getStrip().getTransform().isIdentity()) << size.toString();
    }
}

// Regression test for FRO2780: a large window grew its dots and grid labels but left the text under the curve small.
TEST(EQWindowTextScale, TheTextGrowsInStepWithTheDots) {
    TextRig rig;
    const float chipPerDot = (float)rig.chip().getHeight() / rig.dots();
    const float hintPerDot = (float)rig.hint().getHeight() / rig.dots();
    for (const auto size : {juce::Point<int>{1100, 640}, juce::Point<int>{1800, 1100}, juce::Point<int>{2600, 1500},
                            juce::Point<int>{820, 1000}, juce::Point<int>{1900, 460}}) {
        rig.window->setSize(size.x, size.y);
        EXPECT_GT(rig.chip().getHeight(), kChipHeight) << size.toString();
        EXPECT_NEAR((float)rig.chip().getHeight() / rig.dots(), chipPerDot, chipPerDot * 0.05f) << size.toString();
        EXPECT_NEAR((float)rig.hint().getHeight() / rig.dots(), hintPerDot, hintPerDot * 0.05f) << size.toString();
        expectPartsApart(rig);
    }
}

TEST(EQWindowTextScale, ManyBandsWrapWithoutOverlapAndShrinkBack) {
    TextRig rig(ParametricEQModule::kMaxBands);
    for (const auto size : {juce::Point<int>{1800, 1100}, juce::Point<int>{900, 900},
                            juce::Point<int>{EQWindow::kDefaultWidth, EQWindow::kDefaultHeight}}) {
        rig.window->setSize(size.x, size.y);
        expectPartsApart(rig);
    }
    EXPECT_EQ(rig.chip().getHeight(), kChipHeight) << "back at the opening size the chips are their own size again";
}

TEST(EQWindowTextScale, TheKeyListIsMagnifiedWhole) {
    juce::MessageManager::getInstance();
    const synth::ui::EQKeyList plain(nullptr);
    const synth::ui::EQKeyList large(nullptr, 1.5f);
    EXPECT_EQ(large.getWidth(), juce::roundToInt((float)plain.getWidth() * 1.5f));
    EXPECT_EQ(large.getHeight(), juce::roundToInt((float)plain.getHeight() * 1.5f));
}
