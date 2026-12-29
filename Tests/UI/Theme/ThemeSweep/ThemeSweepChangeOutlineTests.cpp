// ThemeSweepChangeOutlineTests.cpp -- the drum machine's changed-cell outline (undo, redo, ideas) in every sweep theme,
// read from painted pixels: it is the theme's `changeOutline` token, it reads on the canvas and the cell surface (3:1),
// it is not the accent (the focus ring's colour), and over a filled cell a line in the canvas colour parts it from the
// lane colour. The outer band of a changed cell (its rounded corners included) is the same whatever lane colour the hit
// has, at render scales 1 to 3: the fill never peeks out past the outline. The keyboard focus ring (on a cell and on a
// velocity-lane bar) is solid accent over its whole band, corners included, and an accented hit's white tick spans the
// cell's full width from its top edge, with and without the changed outline. A focused hit stands clear of the ring
// (3:1 against what the ring touches, every row colour). Bug kinds control-contrast, theme-sweep (a colour fixed in
// code that only suits some themes) and painted-ignores-own-shape (a border drawn on a different shape than the fill).
#include "../../DrumMachine/DrumMachineGrooveFixture.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../PianoRoll/PianoRollTestHelpers.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/DrumMachine/DrumCellBorder.h"
#include "UI/DrumMachine/DrumHitLane.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include <gtest/gtest.h>

using namespace synth::test::theme_sweep;

namespace {

constexpr double kMinOutlineContrast = 3.0;    // a graphic mark, not text
constexpr double kMinContrastWithAccent = 1.2; // a visibly different tone from the focus ring and playhead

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
// The focused hit stands clear of the ring: what the ring touches is never the hit, whatever colour the hit has.

namespace {

constexpr double kMinRingContrast = 3.0;
constexpr float kStepIn = 2.5f; // the focused hit stands in this far from the cell's edge
constexpr int kContrastScale = 2;

std::vector<juce::Colour> rowColoursToTry(const synth::theme::Theme& theme) {
    std::vector<juce::Colour> colours{juce::Colours::white, juce::Colours::black, theme.colors.accent};
    for (int pad = 0; pad < 16; ++pad) {
        const auto colour = synth::ui::defaultPadColour(pad);
        if (std::find(colours.begin(), colours.end(), colour) == colours.end())
            colours.push_back(colour);
    }
    return colours;
}

// The worst contrast with `ring` among the pixels lying wholly within [from, to] of the rounded rectangle's edge.
struct WorstContrast {
    double ratio = 21.0;
    int counted = 0;
};

WorstContrast worstContrastInBand(const juce::Image& image, juce::Rectangle<float> rect, float radius, int scale,
                                  float from, float to, juce::Colour ring, juce::Range<float> skipX) {
    WorstContrast result;
    const float margin = 0.72f / (float)scale;
    const auto box = rect.expanded(4.0f);
    for (int y = std::max(0, (int)(box.getY() * (float)scale));
         y < std::min(image.getHeight(), (int)(box.getBottom() * (float)scale) + 1); ++y) {
        for (int x = std::max(0, (int)(box.getX() * (float)scale));
             x < std::min(image.getWidth(), (int)(box.getRight() * (float)scale) + 1); ++x) {
            const juce::Point<float> centre(((float)x + 0.5f) / (float)scale, ((float)y + 0.5f) / (float)scale);
            const float d = signedDistanceToRoundedRect(centre, rect, radius);
            if (d < from + margin || d > to - margin || skipX.contains(centre.x))
                continue;
            ++result.counted;
            result.ratio = std::min(result.ratio, contrastRatio(ring, image.getPixelAt(x, y).withAlpha(1.0f)));
        }
    }
    return result;
}

// The ring is solid accent where it should stand, the gap inside it and (for a ring on the cell's own edge) the pixels
// just outside it read against it.
void expectRingStandsClear(const juce::Image& image, juce::Rectangle<float> cell, const synth::theme::Theme& theme,
                           bool gapOutside, const juce::String& what, juce::Range<float> playhead = {},
                           juce::Rectangle<float> within = {}) {
    const float thickness = synth::ui::focusRingThickness(theme);
    const float overlap = synth::ui::drumcell::kFocusRingOverlap;
    auto anchor = gapOutside ? cell.expanded(kStepIn) : cell;
    if (gapOutside && !within.isEmpty()) // the ring never leaves the lane, so a bar near its edge has less gap there
        anchor = anchor.getIntersection(within.reduced(thickness - overlap));
    const float radius = std::min(theme.metrics.cornerRadiusSmall + (gapOutside ? kStepIn : 0.0f),
                                  std::min(anchor.getWidth(), anchor.getHeight()) * 0.5f);
    const auto band =
        checkBand(image, anchor, radius, kContrastScale, -overlap, thickness - overlap, theme.colors.accent);
    EXPECT_EQ(band.wrong, 0) << what << ": " << band.firstWrong;
    const auto inside =
        worstContrastInBand(image, anchor, radius, kContrastScale, -kStepIn, -overlap, theme.colors.accent, playhead);
    ASSERT_GT(inside.counted, 0) << what;
    EXPECT_GE(inside.ratio, kMinRingContrast) << what << ": the ring touches the hit";
    if (!gapOutside) {
        const auto outside = worstContrastInBand(image, anchor, radius, kContrastScale, thickness - overlap,
                                                 thickness + 1.0f, theme.colors.accent, playhead);
        EXPECT_GE(outside.ratio, kMinRingContrast) << what << ": outside the ring";
    }
}

struct RingCase {
    const char* name;
    std::vector<double> hitBeats; ///< one hit per entry, all the same drum
    int velocity = 100;
    int focusStep = 0;
    bool playing = false;
    bool narrow = false;
};

} // namespace

// Regression test for FRO2990: the ring ran along the hit's edge, so a hit of the ring's colour swallowed it.
TEST_F(ThemeSweepChangeOutline, TheFocusRingStandsClearOfAHitOfAnyRowColour) {
    ShownFocusRings shown;
    const RingCase cases[] = {
        {"plain", {0.0}},
        {"accented", {0.0}, 127},
        {"stacked", {0.0, 0.125}},
        {"playing", {0.0}, 100, 0, true},
        {"narrow", {0.0}, 100, 0, false, true},
        {"narrow-between-hits", {0.0, 0.25, 0.5}, 127, 1, false, true},
    };
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const auto colour : rowColoursToTry(theme)) {
            for (const auto& test : cases) {
                synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
                TimelineDoc doc;
                AppUndoManager undo;
                synth::ui::DrumMachineComponent grid;
                const auto track = doc.addTrack(TrackKind::Midi, "Drums");
                const auto clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
                grid.setLookAndFeel(&env.lookAndFeel());
                grid.kitRowsProvider = [colour](synth::ui::KitRows& rows) {
                    rows.lanes = {{kKickPitch, "Kick", colour}};
                    rows.total = 1;
                    return true;
                };
                grid.setTimelineDoc(&doc);
                grid.setUndoManager(&undo);
                grid.setSize(600, 200);
                for (const double beat : test.hitBeats) {
                    auto note = makeNote(beat, kKickPitch, 0.1);
                    note.velocity = test.velocity;
                    doc.addNote(clip, note);
                }
                grid.openClip(clip);
                if (test.narrow)
                    for (int i = 0; i < 20 && grid.cellBounds(0, 0).getWidth() >= 8; ++i)
                        grid.zoomHorizontal(0.8);
                grid.finishMotionsForTest();
                if (test.playing)
                    grid.setPlayheadBeat(0.05);
                grid.setFocusCell({0, test.focusStep});
                const auto cell = grid.cellBounds(0, test.focusStep);
                const bool narrow = std::min(cell.getWidth(), cell.getHeight()) < 8;
                ASSERT_EQ(narrow, test.narrow) << cell.toString();
                const auto image = renderScaled(grid, kContrastScale);
                juce::Range<float> playhead; // its accent line crosses the gap for as long as it passes
                if (test.playing) {
                    const auto x = static_cast<float>(grid.beatToX(0.05));
                    playhead = {x - 2.0f, x + 3.0f};
                }
                expectRingStandsClear(image, cell.toFloat(), theme, narrow,
                                      juce::String(theme.id) + " " + colour.toDisplayString(false) + " " + test.name,
                                      playhead);
                grid.setLookAndFeel(nullptr);
                if (::testing::Test::HasFailure())
                    return;
            }
        }
    }
}

TEST_F(ThemeSweepChangeOutline, TheFocusRingStandsClearOfAVelocityLaneBar) {
    ShownFocusRings shown;
    struct LaneCase {
        const char* name;
        std::vector<int> velocities; ///< the hits of the focused step
        int stepWidth;
        bool gapOutside;
    };
    const LaneCase cases[] = {
        {"tall", {127}, 24, false},
        {"split", {127, 90}, 48, false},
        {"short", {1}, 24, true},
    };
    for (const auto& theme : sweepThemes()) {
        SweepEnvironment env(theme);
        for (const auto colour : rowColoursToTry(theme)) {
            for (const auto& test : cases) {
                synth::ui::DrumHitLane lane(synth::ui::DrumLaneKind::Loudness);
                lane.setLookAndFeel(&env.lookAndFeel());
                synth::ui::DrumHitLane::Mapping mapping;
                mapping.gutterWidth = 40;
                const int width = test.stepWidth;
                mapping.stepRange = [width](int step) {
                    return juce::Range<int>(40 + step * width, 40 + (step + 1) * width);
                };
                mapping.stepAt = [width](int x) { return x < 40 ? -1 : (x - 40) / width; };
                lane.setMapping(mapping);
                lane.setSize(400, 80);
                if (test.velocities.size() == 1) {
                    lane.setHits({{0, test.velocities[0]}}, "Kick", colour);
                } else {
                    synth::ui::DrumHitLane::Hit hit{0, test.velocities[0]};
                    for (size_t i = 0; i < test.velocities.size(); ++i) {
                        const synth::NoteId id{static_cast<juce::int64>(i + 1)};
                        hit.cell.ids.push_back(id);
                        hit.cell.blocks.push_back({id, (double)i * 0.5, test.velocities[i]});
                    }
                    lane.setHits({hit}, "Kick", colour);
                }
                lane.setFocusedHit(0);
                const auto image = renderScaled(lane, kContrastScale);
                expectRingStandsClear(image, lane.drawnBarBounds(0).toFloat(), theme, test.gapOutside,
                                      juce::String(theme.id) + " " + colour.toDisplayString(false) + " " + test.name,
                                      {}, lane.getLocalBounds().toFloat());
                lane.setLookAndFeel(nullptr);
                if (::testing::Test::HasFailure())
                    return;
            }
        }
    }
}
