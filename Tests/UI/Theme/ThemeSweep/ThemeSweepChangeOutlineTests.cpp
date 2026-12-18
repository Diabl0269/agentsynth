// ThemeSweepChangeOutlineTests.cpp -- the drum machine's changed-cell outline (undo, redo, ideas) in every sweep theme,
// read from painted pixels: it is the theme's `changeOutline` token, it reads on the canvas and the cell surface (3:1),
// it is not the accent (the focus ring's colour), and over a filled cell a line in the canvas colour parts it from the
// lane colour. The outer band of a changed cell (its rounded corners included) is the same whatever lane colour the hit
// has, at render scales 1 to 3: the fill never peeks out past the outline. The keyboard focus ring (on a cell and on a
// velocity-lane bar) is solid accent over its whole band, corners included, and an accented hit's white tick spans the
// cell's full width from its top edge, with and without the changed outline. Bug kind theme-sweep (a colour fixed in
// code that only suits some themes) and painted-ignores-own-shape (a border drawn on a different shape than the fill).
#include "../../DrumMachine/DrumMachineGrooveFixture.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../PianoRoll/PianoRollTestHelpers.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/DrumMachine/DrumCellBorder.h"
#include "UI/DrumMachine/DrumHitLane.h"
#include "UI/DrumMachine/DrumLanes.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include <gtest/gtest.h>

using namespace synth::test::theme_sweep;

namespace {

constexpr double kMinOutlineContrast = 3.0;    // a graphic mark, not text
constexpr double kMinContrastWithAccent = 1.2; // a visibly different tone from the focus ring and playhead
constexpr double kMinLaneBarContrast =
    1.5; // the lowest row colour (Snare yellow) reads 1.67 on Daylight, as its hits do on the grid

// A grid with one full kick on the first step, whose cell is marked as just changed and held at full strength (or, with
// `outlined` false, a plain full kick that nothing changed).
struct ChangedCellFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::DrumMachineComponent grid;

    int pitch;

    explicit ChangedCellFixture(juce::LookAndFeel& lookAndFeel, int hitPitch = 36, bool outlined = true)
        : pitch(hitPitch) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
        const auto track = doc.addTrack(TrackKind::Midi, "Drums");
        const auto clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        grid.setLookAndFeel(&lookAndFeel);
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 360);
        grid.openClip(clip);
        if (outlined)
            grid.holdChangedOutlineForTest();
        auto note = makeNote(0.0, hitPitch, 0.25);
        note.velocity = outlined ? 100 : 127;
        const auto first = doc.addNote(clip, note);
        grid.refreshFromDoc();
        grid.finishMotionsForTest(); // the hit is at full size and unmarked
        if (!outlined)
            return;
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
    juce::Rectangle<int> kickCell() { return grid.cellBounds(grid.rowOfPitch(pitch), 0); }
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

// The grid painted at `scale` device pixels per logical pixel, as a retina or zoomed display does.
juce::Image renderScaled(juce::Component& root, int scale) {
    juce::Image image(juce::Image::ARGB, root.getWidth() * scale, root.getHeight() * scale, true,
                      juce::SoftwareImageType());
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale((float)scale));
    root.paintEntireComponent(g, false);
    return image;
}

// Distance (logical px, negative inside) from a point to the edge of a rounded rectangle.
float signedDistanceToRoundedRect(juce::Point<float> p, juce::Rectangle<float> r, float radius) {
    const float qx = std::abs(p.x - r.getCentreX()) - (r.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - r.getCentreY()) - (r.getHeight() * 0.5f - radius);
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f));
    return outside + std::min(std::max(qx, qy), 0.0f) - radius;
}

// Largest per-channel difference between two renders over the cell's outer band: the pixels whose centres lie inside
// the cell's rounded rectangle but within kBandWidth logical px of its edge, corners included.
int outerBandDifference(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> cell, float radius, int scale,
                        int* bandPixels = nullptr) {
    constexpr float kBandWidth = 1.5f;
    int worst = 0;
    int counted = 0;
    const auto rect = cell.toFloat();
    for (int y = cell.getY() * scale; y < cell.getBottom() * scale; ++y) {
        for (int x = cell.getX() * scale; x < cell.getRight() * scale; ++x) {
            const juce::Point<float> centre(((float)x + 0.5f) / (float)scale, ((float)y + 0.5f) / (float)scale);
            const float d = signedDistanceToRoundedRect(centre, rect, radius);
            if (d > 0.0f || d < -kBandWidth)
                continue;
            ++counted;
            const auto pa = a.getPixelAt(x, y);
            const auto pb = b.getPixelAt(x, y);
            worst = std::max({worst, std::abs(pa.getRed() - pb.getRed()), std::abs(pa.getGreen() - pb.getGreen()),
                              std::abs(pa.getBlue() - pb.getBlue())});
        }
    }
    if (bandPixels != nullptr)
        *bandPixels = counted;
    return worst;
}

constexpr int kKickPitch = 36;
constexpr int kSnarePitch = 38;
constexpr int kBandTolerance = 24; // per channel of 255: anti-aliasing noise between two rows (15 measured)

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
        // The tick shows below the 1.5 px outline until the pulled-in fill's 2 px tick ends at 2.75: sample a 4x
        // render's device row that lies wholly inside it.
        const auto sharp = renderScaled(f.grid, 4);
        const auto tick = sharp.getPixelAt(cell.getCentreX() * 4, cell.getY() * 4 + 9);
        EXPECT_GT(std::min({tick.getRed(), tick.getGreen(), tick.getBlue()}), 230)
            << theme.id << ": accent tick hidden";
    }
}

// Regression test for FRO2778: the hit's lane colour peeked out past the changed outline at the rounded corners.
TEST_F(ThemeSweepChangeOutline, TheLaneColourNeverShowsPastTheOutline) {
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        const float radius = theme.metrics.cornerRadiusSmall;
        for (int scale = 1; scale <= 3; ++scale) {
            ChangedCellFixture kick(env.lookAndFeel(), kKickPitch);
            ChangedCellFixture snare(env.lookAndFeel(), kSnarePitch);
            ASSERT_TRUE(kick.grid.isChangedOutlineActive(kick.grid.rowOfPitch(kKickPitch), 0));
            ASSERT_TRUE(snare.grid.isChangedOutlineActive(snare.grid.rowOfPitch(kSnarePitch), 0));
            const auto kickImage = renderScaled(kick.grid, scale);
            const auto snareImage = renderScaled(snare.grid, scale);
            const auto kickCell = kick.kickCell();
            const auto snareCell = snare.kickCell();
            ASSERT_EQ(kickCell.getWidth(), snareCell.getWidth());
            ASSERT_EQ(kickCell.getHeight(), snareCell.getHeight());

            // The two hits really are different colours, or the comparison proves nothing.
            const auto kickMiddle = kickImage.getPixelAt(kickCell.getCentreX() * scale, kickCell.getCentreY() * scale);
            const auto snareMiddle =
                snareImage.getPixelAt(snareCell.getCentreX() * scale, snareCell.getCentreY() * scale);
            ASSERT_GT(std::abs(kickMiddle.getRed() - snareMiddle.getRed()) +
                          std::abs(kickMiddle.getGreen() - snareMiddle.getGreen()) +
                          std::abs(kickMiddle.getBlue() - snareMiddle.getBlue()),
                      40)
                << theme.id << ": the two lanes share a colour";

            // Compare the same cell-relative band: move the snare cell's pixels onto the kick cell's origin.
            juce::Image shifted(juce::Image::ARGB, kickImage.getWidth(), kickImage.getHeight(), true,
                                juce::SoftwareImageType());
            {
                juce::Graphics g(shifted);
                g.drawImageAt(snareImage, (kickCell.getX() - snareCell.getX()) * scale,
                              (kickCell.getY() - snareCell.getY()) * scale);
            }
            int pixels = 0;
            const int worst = outerBandDifference(kickImage, shifted, kickCell, radius, scale, &pixels);
            ASSERT_GT(pixels, 0);
            EXPECT_LE(worst, kBandTolerance)
                << theme.id << " at scale " << scale << ": the lane colour reaches the band";
        }
    }
}

//==============================================================================
// The focus ring and the accent tick on a drum cell. A device pixel whose whole footprint lies inside a mark's
// band must be that mark's colour: anything else (the canvas, the lane colour) is a sliver.

namespace {

struct ShownFocusRings {
    ShownFocusRings() { synth::ui::setFocusRingsShownForTest(true); }
    ~ShownFocusRings() { synth::ui::setFocusRingsShownForTest(false); }
};

int channelGap(juce::Colour a, juce::Colour b) {
    return std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()),
                     std::abs(a.getBlue() - b.getBlue())});
}

// Counts the pixels whose footprint lies wholly within [from, to] logical px of the rounded rectangle's edge (negative
// inside) and, when `yRange` is set, whose centre lies within that many px of the top edge; `wrong` of them are not
// `wanted`.
struct BandCheck {
    int counted = 0;
    int wrong = 0;
    juce::String firstWrong;
};

BandCheck checkBand(const juce::Image& image, juce::Rectangle<float> cell, float radius, int scale, float from,
                    float to, juce::Colour wanted, float yFrom = -1.0e6f, float yTo = 1.0e6f, int tolerance = 8) {
    BandCheck result;
    const float margin = 0.72f / (float)scale; // half a device pixel's diagonal
    const auto box = cell.expanded(4.0f);
    for (int y = std::max(0, (int)(box.getY() * (float)scale));
         y < std::min(image.getHeight(), (int)(box.getBottom() * (float)scale) + 1); ++y) {
        for (int x = std::max(0, (int)(box.getX() * (float)scale));
             x < std::min(image.getWidth(), (int)(box.getRight() * (float)scale) + 1); ++x) {
            const juce::Point<float> centre(((float)x + 0.5f) / (float)scale, ((float)y + 0.5f) / (float)scale);
            const float d = signedDistanceToRoundedRect(centre, cell, radius);
            const float fromTop = centre.y - cell.getY();
            if (d < from + margin || d > to - margin || fromTop < yFrom + margin || fromTop > yTo - margin)
                continue;
            ++result.counted;
            const auto pixel = image.getPixelAt(x, y);
            if (channelGap(pixel, wanted) > tolerance) {
                ++result.wrong;
                if (result.firstWrong.isEmpty())
                    result.firstWrong = "device pixel " + juce::String(x) + "," + juce::String(y) + " is " +
                                        pixel.toDisplayString(false) + " at " + juce::String(d, 2) +
                                        " px from the edge";
            }
        }
    }
    return result;
}

} // namespace

TEST_F(ThemeSweepChangeOutline, TheFocusRingHugsTheCellInEveryThemeAtEveryScale) {
    ShownFocusRings shown;
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        const float radius = theme.metrics.cornerRadiusSmall;
        const float thickness = synth::ui::focusRingThickness(theme);
        for (const bool outlined : {false, true}) {
            for (int scale = 1; scale <= 3; ++scale) {
                ChangedCellFixture f(env.lookAndFeel(), kKickPitch, outlined);
                f.grid.setFocusCell({f.grid.rowOfPitch(kKickPitch), 0});
                const auto image = renderScaled(f.grid, scale);
                if (scale == 3)
                    writeSweepPng(outlined ? "drum-focus-ring-changed" : "drum-focus-ring", theme.id, image);
                const auto band =
                    checkBand(image, f.kickCell().toFloat(), radius, scale, -synth::ui::drumcell::kFocusRingOverlap,
                              thickness - synth::ui::drumcell::kFocusRingOverlap, theme.colors.accent);
                EXPECT_EQ(band.wrong, 0) << theme.id << " at scale " << scale << (outlined ? " (changed)" : "") << ": "
                                         << band.firstWrong;
                if (scale > 1)
                    EXPECT_GT(band.counted, 20) << theme.id << ": the ring band holds too few pixels to prove it";
            }
        }
    }
}

TEST_F(ThemeSweepChangeOutline, TheFocusRingHugsAVelocityLaneBar) {
    ShownFocusRings shown;
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        const float radius = theme.metrics.cornerRadiusSmall;
        const float thickness = synth::ui::focusRingThickness(theme);
        for (int scale = 1; scale <= 3; ++scale) {
            synth::ui::DrumHitLane lane(synth::ui::DrumLaneKind::Loudness);
            lane.setLookAndFeel(&env.lookAndFeel());
            synth::ui::DrumHitLane::Mapping mapping;
            mapping.gutterWidth = 40;
            mapping.stepRange = [](int step) { return juce::Range<int>(40 + step * 24, 40 + step * 24 + 24); };
            mapping.stepAt = [](int x) { return x < 40 ? -1 : (x - 40) / 24; };
            lane.setMapping(mapping);
            lane.setSize(400, 80);
            lane.setHits({{0, 100}, {1, 60}}, "Kick", theme.colors.accent);
            lane.setFocusedHit(0);
            const auto image = renderScaled(lane, scale);
            const auto band = checkBand(image, lane.drawnBarBounds(0).toFloat(), radius, scale,
                                        -synth::ui::drumcell::kFocusRingOverlap,
                                        thickness - synth::ui::drumcell::kFocusRingOverlap, theme.colors.accent);
            EXPECT_EQ(band.wrong, 0) << theme.id << " at scale " << scale << ": " << band.firstWrong;
            lane.setLookAndFeel(nullptr);
        }
    }
}

TEST_F(ThemeSweepChangeOutline, TheAccentTickSpansTheCellsFullWidthFromItsTopEdge) {
    constexpr float kTickHeight = 2.0f;
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        const float radius = theme.metrics.cornerRadiusSmall;
        for (const bool outlined : {false, true}) {
            for (int scale = 1; scale <= 3; ++scale) {
                ChangedCellFixture f(env.lookAndFeel(), kKickPitch, outlined);
                ASSERT_GT(f.grid.accentTickForTest(f.grid.rowOfPitch(kKickPitch), 0), 0.5f);
                const auto image = renderScaled(f.grid, scale);
                if (scale == 3)
                    writeSweepPng(outlined ? "drum-accent-tick-changed" : "drum-accent-tick", theme.id, image);
                // Under the changed outline the fill (and its tick) pull in by changeFillInset(1); the outline covers
                // the outer kChangeOutlineWidth, the tick shows below it.
                const float edge = outlined ? synth::ui::drumcell::kChangeOutlineWidth : 0.0f;
                const float top = outlined ? synth::ui::drumcell::changeFillInset(1.0f) : 0.0f;
                const auto band = checkBand(image, f.kickCell().toFloat(), radius, scale, -1.0e3f, -edge,
                                            juce::Colours::white, std::max(top, edge), top + kTickHeight);
                EXPECT_EQ(band.wrong, 0) << theme.id << " at scale " << scale << (outlined ? " (changed)" : "") << ": "
                                         << band.firstWrong;
                if (scale > 1) // at 1x a 2 px tick holds no pixel whose whole footprint is inside it
                    EXPECT_GT(band.counted, 10) << theme.id << ": the tick band holds too few pixels to prove it";
            }
        }
    }
}

//==============================================================================
// A lane bar is painted in its drum row's colour, so every row colour must read on the lane's own background
// in every theme (Daylight included). Bug kinds theme-sweep and lane-ignores-row-colour.

TEST_F(ThemeSweepChangeOutline, ALaneBarInEveryRowColourReadsOnTheLaneInEveryTheme) {
    std::vector<synth::ui::DrumLane> rows = synth::ui::defaultDrumLanes();
    rows.insert(rows.end(), synth::ui::extraDrumLanes().begin(), synth::ui::extraDrumLanes().end());
    rows.push_back(synth::ui::drumLaneForPitch(70)); // a pitch the table lacks: the grey "unknown" colour
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const auto& row : rows) {
            synth::ui::DrumHitLane lane(synth::ui::DrumLaneKind::Loudness);
            lane.setLookAndFeel(&env.lookAndFeel());
            synth::ui::DrumHitLane::Mapping mapping;
            mapping.gutterWidth = 40;
            mapping.stepRange = [](int step) { return juce::Range<int>(40 + step * 24, 40 + step * 24 + 24); };
            mapping.stepAt = [](int x) { return x < 40 ? -1 : (x - 40) / 24; };
            lane.setMapping(mapping);
            lane.setSize(400, 80);
            lane.setHits({{0, 127}}, row.name, row.colour);
            const auto image = renderScaled(lane, 1);
            const auto bar = lane.drawnBarBounds(0);
            const auto painted = image.getPixelAt(bar.getCentreX(), bar.getBottom() - 6);
            const auto background = image.getPixelAt(bar.getCentreX(), bar.getY() - 1 < 1 ? 1 : bar.getY() - 1);
            EXPECT_LT(channelGap(painted, row.colour), 4) << theme.id << ": " << row.name << " bar is not its colour";
            EXPECT_GE(contrastRatio(painted, background), kMinLaneBarContrast)
                << theme.id << ": the " << row.name << " bar blends into the lane";
            lane.setLookAndFeel(nullptr);
        }
    }
}
