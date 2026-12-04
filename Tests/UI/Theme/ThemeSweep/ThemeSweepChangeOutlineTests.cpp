// ThemeSweepChangeOutlineTests.cpp -- the drum machine's changed-cell outline (undo, redo, ideas) in every sweep theme,
// read from painted pixels: it is the theme's `changeOutline` token, it reads on the canvas and the cell surface (3:1),
// it is not the accent (the focus ring's colour), and over a filled cell a line in the canvas colour parts it from the
// lane colour. Bug kind theme-sweep (a colour fixed in code that only suits some themes).
#include "../../DrumMachine/DrumMachineGrooveFixture.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../PianoRoll/PianoRollTestHelpers.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include <gtest/gtest.h>

using namespace synth::test::theme_sweep;

namespace {

constexpr double kMinOutlineContrast = 3.0;    // a graphic mark, not text
constexpr double kMinContrastWithAccent = 1.2; // a visibly different tone from the focus ring and playhead

// A grid with one full kick on the first step, whose cell is marked as just changed and held at full strength.
struct ChangedCellFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::DrumMachineComponent grid;

    explicit ChangedCellFixture(juce::LookAndFeel& lookAndFeel) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
        const auto track = doc.addTrack(TrackKind::Midi, "Drums");
        const auto clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        grid.setLookAndFeel(&lookAndFeel);
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 360);
        grid.openClip(clip);
        grid.holdChangedOutlineForTest();
        auto note = makeNote(0.0, 36, 0.25);
        note.velocity = 100;
        const auto first = doc.addNote(clip, note);
        grid.refreshFromDoc();
        grid.finishMotionsForTest(); // the hit is at full size and unmarked
        // A change the grid did not make: the same cell, now at full velocity so its fill covers the whole cell.
        note.velocity = 127;
        doc.removeNote(first);
        doc.addNote(clip, note);
        grid.refreshFromDoc();
    }
    ~ChangedCellFixture() {
        grid.setLookAndFeel(nullptr);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
    juce::Rectangle<int> kickCell() { return grid.cellBounds(grid.rowOfPitch(36), 0); }
};

// The painted pixel nearest `wanted` along a short horizontal run from the cell's left edge, halfway down.
double nearestDistance(const juce::Image& image, juce::Rectangle<int> cell, int fromInset, int toInset,
                       juce::Colour wanted) {
    double best = 1.0e9;
    for (int dx = fromInset; dx <= toInset; ++dx) {
        const auto p = image.getPixelAt(cell.getX() + dx, cell.getCentreY());
        best = std::min(best,
                        (double)(std::abs(p.getRed() - wanted.getRed()) + std::abs(p.getGreen() - wanted.getGreen()) +
                                 std::abs(p.getBlue() - wanted.getBlue())));
    }
    return best;
}

} // namespace

class ThemeSweepChangeOutline : public NeedsDisplayTest {};

TEST_F(ThemeSweepChangeOutline, TheOutlinePaintsTheThemesTokenNotAColourFixedInCode) {
    auto theme = sweepThemes().front();
    theme.colors.changeOutline = juce::Colours::magenta;
    SweepEnvironment env(theme);
    ChangedCellFixture f(env.lookAndFeel());
    ASSERT_TRUE(f.grid.isChangedOutlineActive(f.grid.rowOfPitch(36), 0));
    const auto image = renderToImage(f.grid);
    EXPECT_LT(nearestDistance(image, f.kickCell(), 0, 2, juce::Colours::magenta), 120.0);
}

TEST_F(ThemeSweepChangeOutline, ItReadsInEveryThemeAndIsPartedFromTheHitsColour) {
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        ChangedCellFixture f(env.lookAndFeel());
        const auto& c = theme.colors;
        const auto canvas = c.bg1.withAlpha(1.0f);
        const auto surface = canvas.overlaidWith(c.surface);
        EXPECT_GE(contrastRatio(c.changeOutline, canvas), kMinOutlineContrast) << theme.id;
        EXPECT_GE(contrastRatio(c.changeOutline, surface), kMinOutlineContrast) << theme.id;
        EXPECT_GE(contrastRatio(c.changeOutline, c.accent), kMinContrastWithAccent) << theme.id;

        const auto image = renderToImage(f.grid);
        writeSweepPng("drum-change-outline", theme.id, image);
        const auto cell = f.kickCell();
        EXPECT_LT(nearestDistance(image, cell, 0, 2, c.changeOutline), 150.0) << theme.id << ": no outline painted";
        EXPECT_LT(nearestDistance(image, cell, 1, 3, canvas), 150.0) << theme.id << ": no canvas-colour line inside it";
        const auto tick = image.getPixelAt(cell.getCentreX(), cell.getY() + 2);
        EXPECT_GT(std::min({tick.getRed(), tick.getGreen(), tick.getBlue()}), 230)
            << theme.id << ": accent tick hidden";
    }
}
