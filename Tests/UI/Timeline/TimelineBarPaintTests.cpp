// TimelineBarPaintTests.cpp: the look of the bar above the timeline (docs/layout/chrome.md#neutral-chips), measured in
// painted pixels: every control and its focus ring stay inside the bar, chips share one size and even gaps, and in the
// joined tool strip no fill, ring or glyph ever touches a divider or the next cell.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../Layout/PaintedBounds.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/DetachablePanelHost/DockBackButton.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/EditToolStrip.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>
#include <vector>

namespace {

using synth::ui::EditTool;
using synth::ui::EditToolStrip;
using synth::ui::ToolbarButton;

struct Bar {
    BottomDockActiveTabResetGuardMDT resetGuard;
    synth::theme::AppLookAndFeel lf;
    synth::TimelineDoc doc; // before the panel: the panel removes its listener in its destructor
    synth::ui::TimelinePanelComponent panel;

    explicit Bar(const synth::theme::Theme& theme, bool captions = true) {
        lf.applyTheme(theme);
        juce::LookAndFeel::setDefaultLookAndFeel(&lf); // text is measured in the app's own font
        panel.setLookAndFeel(&lf);
        panel.setVisible(true);
        panel.setTimelineDoc(&doc);
        panel.setToolbarLabelsShown(captions);
        panel.setSize(1600, 400);
    }
    ~Bar() {
        panel.setLookAndFeel(nullptr);
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    synth::ui::KeyRing& keys() { return panel.getTopBarKeysForTest(); }
    // A control's visible shape in the panel: a chip for the buttons, the whole box for a readout or menu.
    juce::Rectangle<int> shapeOf(juce::Component& c) {
        if (auto* chip = dynamic_cast<ToolbarButton*>(&c))
            return panel.getLocalArea(&c, synth::theme::toolbarChipBounds(*chip).getSmallestIntegerContainer());
        return panel.getLocalArea(&c, c.getLocalBounds());
    }
};

juce::String nameOf(const juce::Component& c) { return c.getTitle().isNotEmpty() ? c.getTitle() : c.getName(); }

} // namespace

// Regression test for FRO2989: the ring stood 1 px outside a 35 px button in a 35 px bar, so its top and bottom were
// cut off, and it lay over the next tool.
TEST(TimelineBarPaintTest, EveryControlAndItsRingStayInsideTheBarAndOffTheNeighbours) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto& [captions, width] : {std::pair(true, 1600), std::pair(false, 1600), std::pair(true, 560)}) {
            Bar f(theme, captions);
            f.panel.setSize(width, 400); // the narrow one shows the More button
            const auto row = f.panel.getTransportBarBounds();
            const auto stops = f.keys().getStops();
            ASSERT_GE(stops.size(), width == 1600 ? 20u : 5u);
            for (size_t i = 0; i < stops.size(); ++i) {
                auto& stop = *stops[i];
                const auto painted = synth::test::paintedBounds(f.panel, stop, row.getBottom() + 4, [&](bool ringed) {
                    ringed ? (void)f.keys().enterAt(stop) : f.keys().leave();
                });
                const auto what =
                    theme.name + (captions ? " captions " : " icons ") + nameOf(stop) + " paints " + painted.toString();
                EXPECT_FALSE(painted.isEmpty()) << what;
                EXPECT_TRUE(row.reduced(1).contains(painted)) << what << " in the bar " << row.toString();
                if (i > 0)
                    EXPECT_FALSE(painted.intersects(f.shapeOf(*stops[i - 1]))) << what << ", over the one before";
                if (i + 1 < stops.size())
                    EXPECT_FALSE(painted.intersects(f.shapeOf(*stops[i + 1]))) << what << ", over the one after";
            }
        }
}

TEST(TimelineBarPaintTest, ChipsShareOneHeightAndRowWithFourPixelsInAGroupAndTwelveBetweenGroups) {
    synth::ui::DockBackButton dockBack;
    for (const bool captions : {true, false}) {
        Bar f(synth::theme::makeObsidian(), captions);
        f.panel.setDockBackButton(&dockBack);
        auto& bar = f.panel.getTransportBar();
        const std::vector<std::vector<juce::Component*>> groups = {
            {&bar.getReturnToStartButton(), &bar.getPlayStopButton(), &bar.getRecordButton(), &bar.getLoopButton(),
             &bar.getPunchButton(), &bar.getMetronomeButton(), &f.panel.getFollowPlayheadButtonForTest()},
            {&f.panel.getClipSizingButton(), &f.panel.getSnapToggleButton(), &f.panel.getSnapCombo()},
        };
        const int top = f.shapeOf(bar.getPlayStopButton()).getY();
        for (const auto& group : groups)
            for (size_t i = 0; i < group.size(); ++i) {
                const auto shape = f.shapeOf(*group[i]);
                EXPECT_EQ(shape.getHeight(), 24) << nameOf(*group[i]);
                EXPECT_EQ(shape.getY(), top) << nameOf(*group[i]);
                if (i > 0)
                    EXPECT_EQ(shape.getX() - f.shapeOf(*group[i - 1]).getRight(), 4) << nameOf(*group[i]);
            }
        auto& strip = f.panel.getToolStrip();
        const auto ground = f.panel.getLocalArea(&strip, strip.getGroundBounds());
        EXPECT_EQ(ground.getHeight(), 24);
        EXPECT_EQ(ground.getY(), top);
        EXPECT_EQ(f.shapeOf(*groups[1].front()).getX() - ground.getRight(), 12);
        EXPECT_EQ(f.shapeOf(dockBack).getX() - f.shapeOf(*groups[1].back()).getRight(), 12);
        EXPECT_EQ(f.shapeOf(*groups[0].front()).getX() - f.shapeOf(f.panel.getSidePaneButton()).getRight(), 12);
        f.panel.setDockBackButton(nullptr);
    }
}

// Regression test for FRO2989: the narrowed snap field cut 1/128D to "1/1...".
TEST(TimelineBarPaintTest, ANarrowBarNeverCutsTheSnapValue) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        Bar f(theme);
        auto& combo = f.panel.getSnapCombo();
        const int whole = synth::theme::AppLookAndFeel::comboBoxWidthToFitItems(combo);
        for (int width = 460; width < 1200; width += 7) {
            f.panel.setSize(width, 400);
            if (combo.isVisible()) // else it is folded into More, whole in its menu
                EXPECT_GE(combo.getWidth(), whole) << theme.name << " at " << width << " px";
        }
    }
}

// The neutral look: a lit control is the accent whatever its group, and only a recording Record is red.
TEST(TimelineBarPaintTest, ALitControlIsTheAccentAndRecordIsRed) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        Bar f(theme, false);
        auto& bar = f.panel.getTransportBar();
        const std::vector<std::pair<juce::Button*, juce::Colour>> lit = {
            {&f.panel.getSnapToggleButton(), theme.colors.accent},
            {&f.panel.getFollowPlayheadButtonForTest(), theme.colors.accent},
            {&bar.getLoopButton(), theme.colors.accent},
            {&bar.getPunchButton(), theme.colors.accent},
            {&bar.getMetronomeButton(), theme.colors.accent},
            {f.panel.getToolButton(EditTool::Erase), theme.colors.accent},
            {&bar.getRecordButton(), juce::Colour(synth::ui::TimelineTransportBar::kRecordRedArgb)}};
        for (const auto& [button, colour] : lit) {
            button->setToggleState(true, juce::dontSendNotification);
            const auto shape = f.shapeOf(*button);
            const auto img = synth::test::paintedTop(f.panel, 40);
            EXPECT_EQ(img.getPixelAt(shape.getX() + 3, shape.getCentreY()).toDisplayString(false),
                      colour.toDisplayString(false))
                << theme.name << " " << nameOf(*button);
        }
    }
}

// A take that waits for its range: the record red is the edge only, so it reads apart from off and from recording.
TEST(TimelineBarPaintTest, AWaitingRecordIsOutlinedInRedNotFilled) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        Bar f(theme, false);
        auto& bar = f.panel.getTransportBar();
        const juce::Colour red(synth::ui::TimelineTransportBar::kRecordRedArgb);
        bar.setRecordingWaiting();
        EXPECT_TRUE(bar.getRecordButton().getToggleState()) << "a press turns it off";
        const auto shape = f.shapeOf(bar.getRecordButton());
        const auto img = synth::test::paintedTop(f.panel, 40);
        const auto redness = [&](int x) {
            const auto pixel = img.getPixelAt(x, shape.getCentreY());
            return (int)pixel.getRed() - (int)pixel.getGreen();
        };
        const int full = (int)red.getRed() - (int)red.getGreen();
        EXPECT_GT(redness(shape.getX()), full / 2) << theme.name << ": the edge";
        EXPECT_LT(redness(shape.getX() + 4), full / 4) << theme.name << ": the middle stays open";
        bar.setRecordingState(true);
        const auto lit = synth::test::paintedTop(f.panel, 40);
        EXPECT_EQ(lit.getPixelAt(shape.getX() + 3, shape.getCentreY()).toDisplayString(false),
                  red.toDisplayString(false))
            << theme.name;
    }
}

// ---- The joined strip, alone ----
namespace {

enum class State { Lit, Hover, Press, Ring };
constexpr State kStates[] = {State::Lit, State::Hover, State::Press, State::Ring};
const char* name(State s) {
    return s == State::Lit ? "lit" : s == State::Hover ? "hovered" : s == State::Press ? "pressed" : "ringed";
}

struct Strip {
    static constexpr int kTop = (35 - 24) / 2;
    synth::theme::AppLookAndFeel lf;
    EditToolStrip strip;
    explicit Strip(synth::theme::Theme theme) {
        lf.applyTheme(theme);
        strip.setLookAndFeel(&lf);
        strip.setSize(EditToolStrip::kWidth, 35);
        strip.setVisible(true);
        strip.getButton(EditTool::Select).setToggleState(false, juce::dontSendNotification); // nothing lit
    }
    ~Strip() { strip.setLookAndFeel(nullptr); }
    ToolbarButton& cell(int i) { return strip.getButton(synth::ui::kAllEditTools[(size_t)i]); }
    void put(int i, State s) {
        if (s == State::Lit)
            cell(i).setToggleState(true, juce::dontSendNotification);
        else if (s == State::Ring)
            cell(i).setKeyRingMarked(true);
        else
            cell(i).setState(s == State::Hover ? juce::Button::buttonOver : juce::Button::buttonDown);
    }
    juce::Image image() { return synth::test::paintedTop(strip, 35); }
    // The whole column between cell i and the next is the strip's plain ground: no line, fill, ring or glyph in it.
    ::testing::AssertionResult gapIsPlainGround(const juce::Image& img, int i) {
        const int x = strip.getDividerBounds(i).getX();
        const auto ground = img.getPixelAt(x, kTop + 2); // above the divider's own top end
        for (int y = kTop + 1; y < kTop + 23; ++y)
            if (img.getPixelAt(x, y) != ground)
                return ::testing::AssertionFailure() << "paint at row " << y << " of the gap after cell " << i;
        return ::testing::AssertionSuccess();
    }
};

} // namespace

TEST(EditToolStripPaintTest, SevenFlushCellsStandOnOneGroundWithSixInsetDividers) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        Strip f(theme);
        EXPECT_EQ(f.strip.getGroundBounds(), juce::Rectangle<int>(0, Strip::kTop, 7 * 28 + 6, 24));
        const auto img = f.image();
        for (int i = 0; i < EditToolStrip::kNumCells; ++i) {
            const auto cell = f.cell(i).getBounds();
            EXPECT_EQ(cell.getX(), i * 29) << i;
            if (i == EditToolStrip::kNumCells - 1)
                break;
            const auto line = f.strip.getDividerBounds(i);
            EXPECT_EQ(line, juce::Rectangle<int>(cell.getX() + 28, Strip::kTop + 5, 1, 14)) << i;
            EXPECT_FLOAT_EQ(f.strip.getDividerAmount(i), 1.0f);
            EXPECT_FALSE(f.gapIsPlainGround(img, i)) << theme.name << ": no divider painted after cell " << i;
        }
    }
}

// Regression test for FRO2989: icon borders overlapped the dividers.
TEST(EditToolStripPaintTest, AnActiveCellFadesTheDividersBesideItAndPaintsInsideItself) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto state : kStates)
            for (int i = 0; i < EditToolStrip::kNumCells; ++i) {
                Strip f(theme);
                const auto rest = f.image();
                f.put(i, state);
                const auto active = f.image();
                const auto what = theme.name + " cell " + juce::String(i) + " " + name(state);
                for (int d = 0; d < EditToolStrip::kNumCells - 1; ++d) {
                    const bool beside = d == i || d == i - 1;
                    EXPECT_FLOAT_EQ(f.strip.getDividerAmount(d), beside ? 0.0f : 1.0f) << what << " divider " << d;
                    EXPECT_EQ((bool)f.gapIsPlainGround(active, d), beside) << what << " divider " << d;
                }
                const auto changed = synth::test::changedBounds(rest, active);
                EXPECT_FALSE(changed.isEmpty()) << what << " looks like a cell at rest";
                const juce::Rectangle<int> allowed(i * 29 - 1, Strip::kTop, 30, 24); // the cell and its two gaps
                EXPECT_TRUE(allowed.contains(changed)) << what << " paints " << changed.toString();
            }
}

TEST(EditToolStripPaintTest, TwoAdjacentActiveCellsNeverTouch) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto left : kStates)
            for (const auto right : kStates)
                for (const int i : {0, 3, EditToolStrip::kNumCells - 2}) {
                    if (left == State::Lit && right == State::Lit)
                        continue; // one tool at a time
                    Strip f(theme);
                    f.put(i, left);
                    f.put(i + 1, right);
                    EXPECT_FLOAT_EQ(f.strip.getDividerAmount(i), 0.0f);
                    EXPECT_TRUE(f.gapIsPlainGround(f.image(), i))
                        << theme.name << " cells " << i << " " << name(left) << " and " << name(right);
                }
}

// A ringed lit cell reads as both: the ring on the cell's edge, a band of ground, then the fill.
TEST(EditToolStripPaintTest, TheRingOfALitCellStandsOffItsFill) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const int i : {0, 3, EditToolStrip::kNumCells - 1}) {
            Strip f(theme);
            f.put(i, State::Lit);
            const auto lit = f.image();
            f.put(i, State::Ring);
            const auto ringed = f.image();
            const int x = i * 29, y = Strip::kTop + 12;
            const auto accent = theme.colors.accent.toDisplayString(false);
            EXPECT_EQ(lit.getPixelAt(x, y).toDisplayString(false), accent) << theme.name << i;
            EXPECT_EQ(ringed.getPixelAt(x, y).toDisplayString(false), accent) << theme.name << i << ": the ring";
            int band = 0;
            for (int at = x; at < x + 7; ++at)
                band += ringed.getPixelAt(at, y) != lit.getPixelAt(at, y) ? 1 : 0;
            EXPECT_GE(band, 1) << theme.name << i << ": no band between ring and fill";
            EXPECT_TRUE(i == 6 || f.gapIsPlainGround(ringed, i)) << theme.name << i;
        }
}

#ifdef HAS_FONT_ASSETS
TEST(EditToolStripPaintTest, EveryGlyphIsAtMostFifteenPixelsTallAndCentredInItsCell) {
    for (auto theme : synth::theme::builtInThemes()) {
        theme.colors.menuNotch = juce::Colours::transparentBlack; // the pen's corner mark is not its glyph
        Strip f(theme);
        const auto img = f.image();
        for (int i = 0; i < EditToolStrip::kNumCells; ++i) {
            const auto ground = img.getPixelAt(i * 29 + 14, Strip::kTop + 1);
            juce::Rectangle<int> ink;
            for (int y = Strip::kTop + 1; y < Strip::kTop + 23; ++y)
                for (int x = i * 29 + 1; x < i * 29 + 27; ++x)
                    if (std::abs((int)img.getPixelAt(x, y).getAlpha() - (int)ground.getAlpha()) > 60) {
                        const juce::Rectangle<int> px(x, y, 1, 1);
                        ink = ink.isEmpty() ? px : ink.getUnion(px);
                    }
            const auto what = theme.name + " cell " + juce::String(i) + " ink " + ink.toString();
            EXPECT_LE(ink.getHeight(), 15) << what;
            EXPECT_GE(std::max(ink.getWidth(), ink.getHeight()), 12) << what;
            EXPECT_NEAR(ink.toFloat().getCentreX(), i * 29 + 14.0f, 1.5f) << what;
            EXPECT_NEAR(ink.toFloat().getCentreY(), Strip::kTop + 12.0f, 1.5f) << what;
        }
    }
}
#endif
