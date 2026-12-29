// TimelineClipLaneAudioTrimTests.cpp — dragging an audio clip's left edge through the real mouse path trims its
// start: the render proves the sound keeps its song time, and the drag shows exactly what the drop leaves.

#include "../../../Engine/BounceExporter/BounceExporterTestHelpers.h"
#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "TimelineClipLaneTestFixture.h"

namespace {

constexpr float kPixelsPerBeat = 40.0f;

struct TrimLane {
    AudioClipFixture audio;
    TimelineViewState state;
    ClipSelectionModel selection;
    AppUndoManager undo;
    TimelineClipLaneArea lane{state, selection};

    bool build(double start, double length, double sourceSeconds) {
        if (!audio.build(/*pausePrefetch=*/true, start, length, kBeatSamples * 8) ||
            !audio.doc.setClipAsset(audio.clipId, kClipAssetRef, sourceSeconds))
            return false;
        state.pixelsPerBeat = kPixelsPerBeat;
        state.firstVisibleBeat = 0.0;
        state.snap = TimelineViewState::Snap::Quarter;
        lane.setTransport(&audio.engine.getTransport());
        lane.setTimelineDoc(&audio.doc);
        lane.setUndoManager(&undo);
        lane.setSize(1200, 400);
        return true;
    }

    const synth::Clip& clip() const { return *audio.doc.getClip(audio.clipId); }

    struct Drag {
        juce::Point<float> from, to;
    };
    Drag press(double beats) {
        const auto rect = lane.getClipRect(audio.clipId);
        const juce::Point<float> edge((float)rect.getX() + 3.0f, (float)rect.getCentreY());
        const juce::Point<float> to(edge.x + (float)beats * kPixelsPerBeat, edge.y);
        lane.mouseDown(leftClick(lane, edge));
        lane.mouseDrag(leftDrag(lane, to, edge));
        return {edge, to};
    }
    void release(const Drag& d) { lane.mouseUp(leftDrag(lane, d.to, d.from)); }
    void dragLeftEdge(double beats) { release(press(beats)); }

    WavContents bounce() {
        audio.engine.publishTimeline(audio.doc);
        ScopedTempFile file("agentsynth_clip_left_trim.wav");
        auto options = defaultOptions();
        options.endBeat = 6.0;
        options.bitDepth = 32;
        EXPECT_TRUE(BounceExporter::bounce(audio.engine, file.file, options).ok);
        return readWav(file.file);
    }
};

// Samples from `from` to `to` (timeline) that are not the asset frame `from + offset`.
int mismatches(const WavContents& wav, int from, int to, juce::int64 offset) {
    int bad = 0;
    for (int i = from; i < to; ++i)
        if (std::abs(wav.audio.getSample(0, i) - sourceSample(i + offset, 0)) > 1.0e-6f)
            ++bad;
    return bad;
}

float peak(const WavContents& wav, int from, int to) { return wav.audio.getMagnitude(0, from, to - from); }

constexpr int kBeat = (int)kBeatSamples;
constexpr int kRamp = 512; // past the 4 ms ramp a cut edge gets

} // namespace

TEST(TimelineClipLaneAudioTrimTest, DraggingTheLeftEdgeInHidesTheStartAndTheRestPlaysAtTheSameTime) {
    TrimLane f;
    ASSERT_TRUE(f.build(0.0, 4.0, 0.0));

    f.dragLeftEdge(1.0);

    EXPECT_DOUBLE_EQ(f.clip().startBeat, 1.0);
    EXPECT_DOUBLE_EQ(f.clip().lengthBeats, 3.0);
    const auto wav = f.bounce();
    ASSERT_TRUE(wav.ok);
    EXPECT_EQ(peak(wav, 0, kBeat), 0.0f);
    EXPECT_EQ(mismatches(wav, kBeat + kRamp, 4 * kBeat - kRamp, 0), 0) << "beat 2 still plays at song beat 2";
}

TEST(TimelineClipLaneAudioTrimTest, DraggingTheLeftEdgeOutStopsAtTheFileStartAndNothingMoves) {
    TrimLane f;
    ASSERT_TRUE(f.build(2.0, 4.0, 0.5)); // one beat of the file is hidden before the clip

    f.dragLeftEdge(-2.0);

    EXPECT_DOUBLE_EQ(f.clip().startBeat, 1.0);
    EXPECT_DOUBLE_EQ(f.clip().lengthBeats, 5.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.0);
    const auto wav = f.bounce();
    ASSERT_TRUE(wav.ok);
    EXPECT_EQ(peak(wav, 0, kBeat), 0.0f);
    EXPECT_EQ(mismatches(wav, kBeat + kRamp, 6 * kBeat - kRamp, -kBeat), 0);
}

TEST(TimelineClipLaneAudioTrimTest, TheDragShowsTheClampedEdgeThatTheDropCommits) {
    for (const double beats : {1.0, -0.5, -3.0}) {
        SCOPED_TRACE(beats);
        TrimLane f;
        ASSERT_TRUE(f.build(4.0, 4.0, 0.5));

        const auto drag = f.press(beats);
        const auto shown = f.lane.resizePreviewFor(f.clip());
        ASSERT_TRUE(shown.has_value());
        const auto drawn = f.lane.getDrawnClipRectForTest(f.audio.clipId);
        f.release(drag);

        EXPECT_DOUBLE_EQ(shown->startBeat, f.clip().startBeat);
        EXPECT_DOUBLE_EQ(shown->lengthBeats, f.clip().lengthBeats);
        EXPECT_DOUBLE_EQ(shown->sourceStartSeconds, f.clip().sourceStartSeconds);
        EXPECT_EQ(drawn.getRight(), f.lane.getClipRect(f.audio.clipId).getRight());
        EXPECT_GE(f.clip().startBeat, 3.0) << "never before the file's first frame";
    }
}

TEST(TimelineClipLaneAudioTrimTest, ATrimIsOneUndoStepThatRestoresEveryField) {
    TrimLane f;
    ASSERT_TRUE(f.build(2.0, 4.0, 0.25));
    ASSERT_TRUE(f.audio.doc.setClipFades(f.audio.clipId, 3.5, 0.5));

    f.dragLeftEdge(1.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.75);
    EXPECT_DOUBLE_EQ(f.clip().fadeInBeats, 3.0);

    ASSERT_TRUE(f.undo.undo());
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 2.0);
    EXPECT_DOUBLE_EQ(f.clip().lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.25);
    EXPECT_DOUBLE_EQ(f.clip().fadeInBeats, 3.5);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(TimelineClipLaneAudioTrimTest, DraggingOutwardAtTheFileStartDoesNothing) {
    TrimLane f;
    ASSERT_TRUE(f.build(2.0, 4.0, 0.0));

    f.dragLeftEdge(-1.0);

    EXPECT_DOUBLE_EQ(f.clip().startBeat, 2.0);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(TimelineClipLaneAudioTrimTest, CarryContentsStillMovesTheAudioWithTheEdge) {
    TrimLane f;
    ASSERT_TRUE(f.build(2.0, 4.0, 0.5));
    f.lane.setClipSizingMode(synth::ClipSizingMode::CarryContents);

    f.dragLeftEdge(1.0);

    EXPECT_DOUBLE_EQ(f.clip().startBeat, 3.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.5);
}
