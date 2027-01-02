// TimelineClipLaneBoostedWaveTests.cpp -- a clip whose gain takes it past full scale: its wave bends toward the clip's
// edge instead of being cut flat, never leaves the clip, and what plays above full scale is tinted. Pixel reads use a
// software image.
#include "../../../UniqueTempDir.h"
#include "../TimelinePanel/AudioClipEditorTestBed.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveTakeColours.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelineClipLaneArea/WaveformDraw.h"
#include "UI/Timeline/TrackColour.h"

namespace {

using synth::ui::WaveformLevel;

// Peaks whose first half reaches `quiet` and whose second half reaches full scale.
void writeTwoLevelPeaks(const juce::File& file, float quiet) {
    synth::PeaksFile::Data data;
    data.bucketSize = 256;
    data.numChannels = 1;
    for (int i = 0; i < 400; ++i) {
        const float peak = i < 200 ? quiet : 1.0f;
        data.buckets.push_back({-peak, peak});
        data.rms.push_back(peak * 0.7f);
    }
    ASSERT_TRUE(synth::PeaksFile::write(file, data));
}

juce::Image paintOf(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, true);
    return image;
}

// Rows of column `x` where the two pictures differ, inside and outside `area`.
int changedRows(const juce::Image& a, const juce::Image& b, int x) {
    int rows = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        rows += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return rows;
}
int changedOutside(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    int pixels = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            pixels += !area.contains(x, y) && a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return pixels;
}

struct BoostBed : ClipLaneFixture {
    juce::File peaks = synth::test::uniqueTempFile("agentsynth_boost.agpk");
    ClipId clip;
    bool wave = true;

    explicit BoostBed(float quiet = 0.5f) {
        writeTwoLevelPeaks(peaks, quiet);
        lane.setPeaksResolver([this](const juce::String&) { return wave ? peaks : juce::File(); });
        lane.setAssetExistsResolver([](const juce::String&) { return true; });
        const auto track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 1.0, 4.0, ""); // 2 s at the fallback tempo, about the peaks' length
        doc.setClipAsset(clip, "Audio/loud.wav", 0.0);
    }
    ~BoostBed() { peaks.deleteFile(); }
    juce::Image withWave(bool on) {
        wave = on;
        lane.refreshFromDoc();
        return paintOf(lane);
    }
    // The drawn height of the wave alone, without the clip's lit edge, a quarter and three quarters of the way along.
    std::pair<int, int> heights() {
        withWave(true);
        const auto rect = lane.getClipRect(clip);
        const juce::Image bare(juce::Image::ARGB, lane.getWidth(), lane.getHeight(), true, juce::SoftwareImageType());
        const auto full = bare.createCopy();
        juce::Graphics g(full);
        lane.paintWaveformFor(g, *doc.getClip(clip), rect, juce::Colours::darkblue);
        return {changedRows(bare, full, rect.getX() + rect.getWidth() / 4),
                changedRows(bare, full, rect.getX() + rect.getWidth() * 3 / 4)};
    }
};

} // namespace

TEST(WaveformLevel, AtOrBelowUnityGainEverySampleDrawsAtItsOwnHeight) {
    for (const double db : {-96.0, -6.0, 0.0}) {
        const auto level = WaveformLevel::of(db, 1.0f);
        EXPECT_FALSE(level.goesOver());
        for (const float v : {-1.0f, -0.3f, 0.0f, 0.001f, 0.7f, 1.0f})
            EXPECT_EQ(level(v), v) << db;
    }
    // Boosted, but nothing goes over: a plain scale.
    const auto quiet = WaveformLevel::of(12.0, 0.2f);
    EXPECT_FALSE(quiet.goesOver());
    EXPECT_NEAR(quiet(0.1f), 0.1f * std::pow(10.0f, 12.0f / 20.0f), 1e-5f);
    EXPECT_EQ(quiet.fullScaleHeight(), 1.0f);
}

TEST(WaveformLevel, TheLoudestPeakReachesTheEdgeAndLouderSamplesAlwaysDrawTaller) {
    for (const float peak : {1.0f, 0.6f})
        for (const double db : {6.0, 12.0, 24.0, 36.0}) {
            const auto level = WaveformLevel::of(db, peak);
            ASSERT_TRUE(level.goesOver());
            EXPECT_NEAR(level(peak), 1.0f, 1e-3f) << db;
            EXPECT_LT(level.fullScaleHeight(), 1.0f);
            float previous = 0.0f;
            for (float v = 0.001f; v <= peak; v *= 1.1f) {
                EXPECT_GT(level(v), previous) << db << " at " << v;
                EXPECT_LE(level(v), 1.0f);
                EXPECT_FLOAT_EQ(level(-v), -level(v));
                previous = level(v);
            }
        }
}

TEST(WaveformLevel, ANudgeOfTheGainNeverJumpsTheShape) {
    for (const float v : {0.05f, 0.3f, 0.9f}) {
        float previous = WaveformLevel::of(0.0, 1.0f)(v);
        for (double db = 0.1; db <= 36.0; db += 0.1) {
            const float now = WaveformLevel::of(db, 1.0f)(v);
            EXPECT_GE(now, previous - 1e-4f) << "louder never draws shorter, " << db;
            EXPECT_LT(now - previous, 0.04f) << "a tenth of a dB is a small step, also across 0 dB, " << db;
            previous = now;
        }
    }
}

// Regression test for FRO3047: a boosted wave was cut flat at the clip's edge, so every peak drew as one solid block.
TEST(BoostedWave, TwoPeaksOfDifferentLoudnessDrawAtDifferentHeightsInTheSmallestLane) {
    for (const double db : {12.0, 36.0}) {
        BoostBed bed;
        bed.state.rowHeightScale = TimelineViewState::kMinRowHeightScale;
        bed.doc.setClipGainDb(bed.clip, db);
        const auto [quiet, loud] = bed.heights();
        const int body = bed.lane.getClipRect(bed.clip).getHeight() - 2;
        EXPECT_GT(quiet, 0) << db;
        EXPECT_LT(quiet, loud) << db << " dB: half the level must not draw as tall";
        EXPECT_NEAR(loud, body, 2) << db << " dB: the loudest peak reaches the edge";
    }
}

TEST(BoostedWave, WhatPlaysAboveFullScaleIsTintedAndNothingElseIs) {
    BoostBed bed;
    const auto redRows = [&](double db, float along) {
        bed.doc.setTrackColour(bed.doc.getTracks().front().id, 0xff7FD962); // green: no shade of it is red
        bed.doc.setClipGainDb(bed.clip, db);
        const auto image = bed.withWave(true);
        const auto rect = bed.lane.getClipRect(bed.clip);
        int rows = 0;
        for (int y = 0; y < image.getHeight(); ++y) {
            const auto c = image.getPixelAt(rect.getX() + (int)((float)rect.getWidth() * along), y);
            rows += c.getRed() > c.getGreen() * 1.2f && c.getRed() > c.getBlue() * 1.2f ? 1 : 0;
        }
        return rows;
    };
    EXPECT_EQ(redRows(0.0, 0.75f), 0) << "full scale itself is not over";
    EXPECT_EQ(redRows(-12.0, 0.75f), 0);
    const int quiet = redRows(12.0, 0.25f);
    const int loud = redRows(12.0, 0.75f);
    EXPECT_GT(quiet, 0) << "-6 dB raised by 12 plays 6 dB over";
    EXPECT_GT(loud, quiet);
    EXPECT_EQ(redRows(4.0, 0.25f), 0) << "-6 dB raised by 4 is still under";
}

TEST(BoostedWave, NothingIsDrawnOutsideTheClipInTheLaneInAnyTheme) {
    synth::theme::AppLookAndFeel lookAndFeel;
    for (const auto& theme : synth::theme::builtInThemes()) {
        BoostBed bed;
        lookAndFeel.applyTheme(theme);
        bed.lane.setLookAndFeel(&lookAndFeel);
        bed.doc.setClipGainDb(bed.clip, 36.0);
        const auto bare = bed.withWave(false);
        const auto full = bed.withWave(true);
        const auto rect = bed.lane.getClipRect(bed.clip);
        EXPECT_EQ(changedOutside(bare, full, rect), 0) << theme.name;
        EXPECT_GT(changedRows(bare, full, rect.getCentreX()), 0) << theme.name;
        bed.lane.setLookAndFeel(nullptr);
    }
}

TEST(BoostedWave, TheEditorDrawsTheSameBentShapeInsideItsClip) {
    synth::theme::AppLookAndFeel lookAndFeel;
    for (const auto& theme : synth::theme::builtInThemes()) {
        audio_editor_tests::AudioEditorBed bed;
        const auto peaks = synth::test::uniqueTempFile("agentsynth_boost_editor.agpk");
        writeTwoLevelPeaks(peaks, 0.5f);
        bool wave = true;
        bed.lane().setPeaksResolver([&](const juce::String&) { return wave ? peaks : juce::File(); });
        bed.lane().setAssetExistsResolver([](const juce::String&) { return true; });
        bed.doc.resizeClip(bed.audio, 4.0);
        bed.doc.setClipGainDb(bed.audio, 36.0);
        bed.panel.openAudioClipEditor(bed.audio);
        auto& editor = bed.editor();
        lookAndFeel.applyTheme(theme);
        editor.setLookAndFeel(&lookAndFeel);
        const auto full = paintOf(editor);
        wave = false;
        bed.lane().setPeaksResolver([](const juce::String&) { return juce::File(); }); // forgets what was read
        const auto bare = paintOf(editor);
        const auto rect = editor.pieceBounds(bed.audio);
        EXPECT_EQ(changedOutside(bare, full, rect), 0) << theme.name;
        const int quiet = changedRows(bare, full, rect.getX() + rect.getWidth() / 4);
        const int loud = changedRows(bare, full, rect.getX() + rect.getWidth() * 3 / 4);
        EXPECT_GT(loud, quiet) << theme.name;
        EXPECT_GT(quiet, 0) << theme.name;
        editor.setLookAndFeel(nullptr);
        peaks.deleteFile();
    }
}

TEST(BoostedWave, TheTintStandsApartFromTheClipAndTheWaveOnEveryTrackColourInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (int i = 0; i < synth::ui::kTrackPaletteSize; ++i)
            for (const bool muted : {false, true})
                for (const bool selected : {false, true}) {
                    const auto base = synth::ui::resolveTrackColour(0, i, muted);
                    const auto fill = selected ? base.brighter(0.15f) : base;
                    const auto clip = theme.colors.bg1.overlaidWith(fill.withAlpha(selected ? 0.85f : 0.65f));
                    const auto wave = synth::ui::waveformInkFor(clip).outline;
                    const auto tint = synth::ui::overLevelInkFor(theme.colors.error, clip, wave);
                    const auto name = theme.name + " colour " + juce::String(i) + (muted ? " muted" : "") +
                                      (selected ? " selected" : "");
                    EXPECT_GE(synth::ui::colourContrast(tint, clip), synth::ui::kOverLevelMinContrast) << name;
                    EXPECT_GE(synth::ui::colourContrast(tint, wave), synth::ui::kOverLevelMinContrast) << name;
                }
}

TEST(BoostedWave, OnARedClipTheMarkIsNeverPalerThanTheThemesRed) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto clip = theme.colors.bg1.overlaidWith(juce::Colour(0xffff6b6b).withAlpha(0.65f));
        const auto tint = synth::ui::overLevelInkFor(theme.colors.error, clip, synth::ui::waveformInkFor(clip).outline);
        EXPECT_LE(synth::ui::colourLuminance(tint), synth::ui::colourLuminance(theme.colors.error)) << theme.name;
    }
}

// The undo of a gain change moves the wave by its glide alone: a cross-fade on top would thin it half way.
TEST(BoostedWave, AnUndoneGainGlidesWithoutACrossFade) {
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::setReducedMotionForTest(false);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    {
        BoostBed bed;
        auto& handles = bed.lane.getHandlesForTest();
        handles.forceGlideForTest(true);
        bed.withWave(true);
        bed.undo.recordTimelineChange(bed.doc, [&] { bed.doc.setClipGainDb(bed.clip, 12.0); });
        bed.lane.refreshFromDoc();
        EXPECT_GT(bed.lane.clipProcess().oldAmountForTest(bed.clip), 0.0f) << "a Normalize still fades";
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        paintOf(bed.lane);

        ASSERT_TRUE(bed.undo.undo());
        bed.lane.refreshFromDoc();
        ASSERT_TRUE(handles.isGliding());
        EXPECT_EQ(bed.lane.clipProcess().oldAmountForTest(bed.clip), 0.0f);
        handles.stepGlideForTest(40.0);
        const double mid = handles.valuesFor(*bed.doc.getClip(bed.clip)).gainDb;
        EXPECT_GT(mid, 0.0);
        EXPECT_LT(mid, 12.0);
    }
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    synth::ui::setReducedMotionForTest(std::nullopt);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

// Part of the not-yet-committed surfaces' colour guard (LiveSurfaceTrackColourTests.cpp has the lane's): it lives here
// with the other editor pixel tests that run in every theme.
TEST(LiveSurfaceTrackColourTest, TheAudioClipEditorsSplitLineIsAShadeOfThePiecesTrackColour) {
    for (const auto& theme : synth::theme::builtInThemes())
        for (const juce::uint32 colour : {0xffd0342cu, 0xff2e9e44u, 0xff1a237eu}) {
            synth::theme::AppLookAndFeel lf;
            lf.applyTheme(theme);
            audio_editor_tests::AudioEditorBed bed;
            bed.doc.setTrackColour(bed.audioTrack, colour);
            bed.panel.setLookAndFeel(&lf);
            bed.panel.openAudioClipEditor(bed.audio);
            bed.panel.setActiveTool(synth::ui::EditTool::Split);
            auto& editor = bed.editor();
            const auto paint = [&editor] {
                juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true,
                                  juce::SoftwareImageType());
                juce::Graphics g(image);
                editor.paintEntireComponent(g, true);
                return image;
            };
            const auto without = paint();
            const juce::Point<float> at((float)editor.beatToX(3.0), (float)editor.getHeight() * 0.5f);
            editor.mouseMove(makeClipMouseEvent(editor, at, {}, false, at));
            ASSERT_TRUE(editor.splitPreviewBeat().has_value());

            const int x = (int)std::llround(editor.beatToX(3.0));
            const int y = editor.getHeight() - 12;
            const auto bg = theme.colors.bg1;
            const auto under = bg.overlaidWith(without.getPixelAt(x, y));
            // The ink from the piece's own fill, as the open piece is painted: a sampled pixel rounds, and the ink
            // steps in tenths.
            const juce::Colour track(colour);
            const auto ink = synth::ui::splitLineInkFor(track, bg.overlaidWith(track.brighter(0.15f).withAlpha(0.85f)));
            const auto expected = under.overlaidWith(ink.withAlpha(0.45f)); // a 1 px stroke covers half a pixel
            const auto painted = bg.overlaidWith(paint().getPixelAt(x, y));
            EXPECT_LE(std::abs(painted.getRed() - expected.getRed()), 4) << theme.name << " " << colour;
            EXPECT_LE(std::abs(painted.getGreen() - expected.getGreen()), 4) << theme.name << " " << colour;
            EXPECT_LE(std::abs(painted.getBlue() - expected.getBlue()), 4) << theme.name << " " << colour;
            bed.panel.setLookAndFeel(nullptr);
        }
}
