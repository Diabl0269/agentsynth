// TimelineClipLaneLoudMarkTests.cpp -- the too-loud mark counts the clip's fades: what a fade or a crossfade brings
// under full scale is not marked, what still plays over it is, in the lane, on a clip too narrow for columns and in the
// audio clip editor, while a fade is dragged and while its undo glides. Pixel reads use a software image.
#include "../../../UniqueTempDir.h"
#include "../TimelinePanel/AudioClipEditorTestBed.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLoudMark.h"

namespace {

using namespace synth::ui;

constexpr juce::uint32 kGreen = 0xff7FD962; // no shade of it is red, faded or not

juce::Image paintOf(juce::Component& c, juce::Rectangle<int> only = {}) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    if (!only.isEmpty())
        g.reduceClipRegion(only);
    c.paintEntireComponent(g, true);
    return image;
}

bool isRed(juce::Colour c) { return c.getRed() > c.getGreen() * 1.2f && c.getRed() > c.getBlue() * 1.2f; }

// Red pixels in the columns [from, to) shares of `rect`.
int redIn(const juce::Image& image, juce::Rectangle<int> rect, double from, double to) {
    int pixels = 0;
    for (int x = rect.getX() + (int)(from * rect.getWidth()); x < rect.getX() + (int)(to * rect.getWidth()); ++x)
        for (int y = rect.getY(); y < rect.getBottom(); ++y)
            pixels += isRed(image.getPixelAt(x, y)) ? 1 : 0;
    return pixels;
}

// The largest difference of any channel. A clipped repaint rounds its blends a step or two differently.
int furthestApart(juce::Colour a, juce::Colour b) {
    return std::max({std::abs(a.getRed() - b.getRed()), std::abs(a.getGreen() - b.getGreen()),
                     std::abs(a.getBlue() - b.getBlue()), std::abs(a.getAlpha() - b.getAlpha())});
}

void writeSteadyPeaks(const juce::File& file) {
    synth::PeaksFile::Data data;
    data.bucketSize = 256;
    data.numChannels = 1;
    for (int i = 0; i < 800; ++i) {
        data.buckets.push_back({-1.0f, 1.0f});
        data.rms.push_back(0.6f);
    }
    ASSERT_TRUE(synth::PeaksFile::write(file, data));
}

// An 8-beat clip whose every peak is at full scale, on a green track.
struct LoudBed : ClipLaneFixture {
    juce::File peaks = synth::test::uniqueTempFile("agentsynth_loud.agpk");
    synth::TrackId track;
    ClipId clip;

    LoudBed() {
        writeSteadyPeaks(peaks);
        lane.setPeaksResolver([this](const juce::String&) { return peaks; });
        lane.setAssetExistsResolver([](const juce::String&) { return true; });
        track = doc.addTrack(TrackKind::Audio, "Audio");
        doc.setTrackColour(track, kGreen);
        clip = add(0.0, 8.0);
        doc.setClipGainDb(clip, 6.0);
    }
    ~LoudBed() { peaks.deleteFile(); }
    ClipId add(double start, double length) {
        const auto id = doc.addClip(track, start, length, "");
        doc.setClipAsset(id, "Audio/loud.wav", 0.0);
        return id;
    }
    juce::Image image(juce::Rectangle<int> only = {}) {
        lane.refreshFromDoc();
        return paintOf(lane, only);
    }
    int red(double from, double to) { return redIn(image(), lane.getClipRect(clip), from, to); }
};

const std::vector<std::pair<float, float>> kFull(100, {-1.0f, 1.0f});

} // namespace

TEST(LoudMark, HotColumnsCloseTogetherLightOneStretchAndFarOnesStayApart) {
    std::vector<std::pair<float, float>> columns(100, {-0.1f, 0.1f});
    columns[20] = columns[25] = {-1.0f, 0.2f};
    columns[70] = {-0.1f, 1.0f};
    const auto lit = loudEdgeStrengths(columns, 0, 100, {2.0});
    for (int i = 20 - kLoudEdgeSolidPx; i <= 25 + kLoudEdgeSolidPx; ++i)
        EXPECT_FLOAT_EQ(lit[(std::size_t)i], 1.0f) << i;
    EXPECT_EQ(lit[48], 0.0f);
    EXPECT_FLOAT_EQ(lit[70], 1.0f);
    for (std::size_t i = 1; i < lit.size(); ++i)
        EXPECT_LT(std::abs(lit[i] - lit[i - 1]), 0.2f) << "the ends die away, " << i;
}

TEST(LoudMark, TheEdgeGrowsInFromNothingAsTheLevelPassesFullScale) {
    float previous = 0.0f;
    for (double db = -1.0; db <= 3.0; db += 0.05) {
        const float now = loudEdgeStrengths(kFull, 0, 100, {std::pow(10.0, db / 20.0)})[50];
        if (db <= 0.0)
            EXPECT_LT(now, 1e-4f) << db;
        EXPECT_GE(now, previous);
        EXPECT_LT(now - previous, 0.06f) << "no step while the volume is dragged, " << db;
        previous = now;
    }
    EXPECT_FLOAT_EQ(previous, 1.0f);
}

TEST(LoudMark, AFadedPartIsNotMarkedAndTheLoudPartIs) {
    LoudBed bed;
    EXPECT_GT(bed.red(0.0, 0.2), 0) << "no fade: marked from the start";
    bed.doc.setClipFades(bed.clip, 4.0, 2.0); // +6 dB is over from half way up each straight fade
    EXPECT_EQ(bed.red(0.0, 0.22), 0);
    EXPECT_GT(bed.red(0.3, 0.8), 0);
    EXPECT_EQ(bed.red(0.9, 1.0), 0);
}

TEST(LoudMark, TheFadesCurveMovesWhereTheMarkStarts) {
    LoudBed bed;
    bed.doc.setClipFades(bed.clip, 6.0, 0.0);
    bed.doc.setClipFadeCurves(bed.clip, 1.0, 0.0); // t^0.25 is a half at a sixteenth of the way
    EXPECT_GT(bed.red(0.1, 0.2), 0);
    bed.doc.setClipFadeCurves(bed.clip, -1.0, 0.0); // t^4 is a half at 0.84 of the way
    EXPECT_EQ(bed.red(0.0, 0.58), 0);
    EXPECT_GT(bed.red(0.7, 0.9), 0);
}

TEST(LoudMark, ACrossfadeCountsLikeAFade) {
    LoudBed bed;
    EXPECT_GT(bed.red(0.8, 0.98), 0);
    bed.add(4.0, 8.0); // overlaps the second half, which now fades out to silence
    const auto& stored = *bed.doc.getClip(bed.clip);
    const auto drawn = bed.lane.getHandlesForTest().asPlayed(stored, stored, bed.doc.getTracks().front(),
                                                             bed.lane.getClipRect(bed.clip));
    const auto lit = loudEdgeStrengths(kFull, 0, 100, ClipLevelAlong::of(drawn));
    EXPECT_FLOAT_EQ(lit[40], 1.0f);
    EXPECT_EQ(lit[90], 0.0f);
}

TEST(LoudMark, AClipTooNarrowForColumnsIsMarkedOnlyWhenItPlaysTooLoud) {
    LoudBed bed;
    bed.state.pixelsPerBeat = 1.0;
    ASSERT_EQ(bed.lane.getWaveformShapeForTest(bed.clip), juce::String("summary"));
    EXPECT_GT(bed.red(0.0, 1.0), 0);
    bed.doc.setClipGainDb(bed.clip, 1.0);
    bed.doc.setClipFades(bed.clip, 4.0, 4.0); // peaks at +1 dB for an instant
    bed.doc.setClipFadeCurves(bed.clip, -1.0, -1.0);
    EXPECT_EQ(bed.red(0.0, 1.0), 0);
}

TEST(LoudMark, APartialRepaintDrawsWhatAFullOneDoes) {
    LoudBed bed;
    bed.doc.setClipFades(bed.clip, 4.0, 0.0);
    const auto full = bed.image();
    const juce::Rectangle<int> part(bed.lane.getClipRect(bed.clip).getX() + 78, 0, 23, bed.lane.getHeight());
    const auto some = bed.image(part);
    for (int x = part.getX(); x < part.getRight(); ++x)
        for (int y = 0; y < part.getHeight(); ++y)
            ASSERT_LE(furthestApart(some.getPixelAt(x, y), full.getPixelAt(x, y)), 4) << x << ", " << y;
}

TEST(LoudMark, AFadeBeingDraggedMovesTheMarkBeforeItIsLetGo) {
    LoudBed bed;
    bed.selection.setSelection({bed.clip});
    bed.lane.refreshFromDoc();
    EXPECT_GT(bed.red(0.0, 0.2), 0);
    const auto from = bed.lane.getHandlesForTest().rectsForClipForTest(bed.clip).fadeIn.getCentre().toFloat();
    const auto to = from.translated(200.0f, 0.0f);
    bed.lane.mouseDown(leftClick(bed.lane, from));
    bed.lane.mouseDrag(leftDrag(bed.lane, to, from));
    ASSERT_EQ(bed.doc.getClip(bed.clip)->fadeInBeats, 0.0) << "still held";
    // The accent-coloured handles are not red.
    EXPECT_EQ(bed.red(0.0, 0.2), 0);
    EXPECT_GT(bed.red(0.7, 0.9), 0);
    bed.lane.mouseUp(leftDrag(bed.lane, to, from));
}

TEST(LoudMark, TheEditorMarksTheSamePart) {
    audio_editor_tests::AudioEditorBed bed;
    const auto peaks = synth::test::uniqueTempFile("agentsynth_loud_editor.agpk");
    writeSteadyPeaks(peaks);
    bed.lane().setPeaksResolver([&](const juce::String&) { return peaks; });
    bed.lane().setAssetExistsResolver([](const juce::String&) { return true; });
    for (const auto& track : bed.doc.getTracks())
        bed.doc.setTrackColour(track.id, kGreen);
    bed.doc.resizeClip(bed.audio, 4.0);
    bed.doc.setClipGainDb(bed.audio, 6.0);
    bed.panel.openAudioClipEditor(bed.audio);
    auto& editor = bed.editor();
    EXPECT_GT(redIn(paintOf(editor), editor.pieceBounds(bed.audio), 0.02, 0.2), 0);
    bed.doc.setClipFades(bed.audio, 2.0, 0.0);
    const auto image = paintOf(editor);
    EXPECT_EQ(redIn(image, editor.pieceBounds(bed.audio), 0.02, 0.2), 0);
    EXPECT_GT(redIn(image, editor.pieceBounds(bed.audio), 0.6, 0.9), 0);
    peaks.deleteFile();
}
