// TimelineClipLanePaintingTests.cpp — waveform painting from PeaksFile data, the peaks cache and
// its invalidation, the missing-asset placeholder, the live-recording strip, and that a paint draws only the clips
// it can show.
#include "../../../UniqueTempDir.h"
#include "Timeline/PeaksFile.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/FrozenTrackLook.h"

namespace {

struct ScopedPeaksFile {
    explicit ScopedPeaksFile(const juce::String& name)
        : file(synth::test::uniqueTempFile(name)) {
        file.deleteFile();
    }
    ~ScopedPeaksFile() { file.deleteFile(); }
    juce::File file;
};

synth::PeaksFile::Data makeWaveformData(int numBuckets, float amplitude) {
    synth::PeaksFile::Data data;
    data.bucketSize = 256;
    data.numChannels = 1;
    for (int i = 0; i < numBuckets; ++i)
        data.buckets.emplace_back(-amplitude, amplitude);
    return data;
}

// Polls RecordTapModule::copyLivePeaks() until it has at least `minPairs` entries, or gives up
// after a generous bound. The writer thread drains asynchronously (TimeSliceThread — see
// RecordTapModule's class comment), so growing its live peaks mid-capture is inherently a real
// background-thread hand-off, not something this test can force synchronously; the bound is wide
// enough that a slow CI box does not make this flaky in practice.
bool waitForLivePeaks(const RecordTapModule& tap, size_t minPairs, std::vector<std::pair<float, float>>& out) {
    constexpr int kMaxWaitMs = 2000;
    constexpr int kStepMs = 5;
    for (int waited = 0; waited <= kMaxWaitMs; waited += kStepMs) {
        tap.copyLivePeaks(out);
        if (out.size() >= minPairs)
            return true;
        juce::Thread::sleep(kStepMs);
    }
    return false;
}

// Paints the lane into a software image (pixel reads are not reliable on a GPU-backed image type).
juce::Image paintLaneSoftware(TimelineClipLaneArea& lane) {
    juce::Image image(juce::Image::ARGB, lane.getWidth(), lane.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    lane.paintEntireComponent(g, true);
    return image;
}

bool differsInRows(const juce::Image& a, const juce::Image& b, int yFrom, int yTo) {
    for (int y = yFrom; y < yTo; ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return true;
    return false;
}

} // namespace

TEST(TimelineClipLaneWaveformTest, AudioClipPaintsWaveform) {
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take"); // 20 beats * 40 px/beat = wide
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 200);

    // Baseline: no resolver installed at all, so paintWaveform() has nothing to draw from.
    const juce::Image withoutPeaks = f.lane.createComponentSnapshot(f.lane.getLocalBounds());

    ScopedPeaksFile peaksFile("agentsynth_clipslane_waveform.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(peaksFile.file, makeWaveformData(400, 0.8f)));

    // Resolves unconditionally to the synthetic file, regardless of the ref text it's handed.
    const juce::File resolved = peaksFile.file;
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });
    const juce::Image withPeaks = f.lane.createComponentSnapshot(f.lane.getLocalBounds());

    ASSERT_FALSE(withoutPeaks.isNull());
    ASSERT_FALSE(withPeaks.isNull());
    EXPECT_FALSE(imagesIdentical(withoutPeaks, withPeaks))
        << "installing a resolver with real peaks data must change the painted pixels";
}

TEST(TimelineClipLaneWaveformTest, CacheInvalidation) {
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 200);

    ScopedPeaksFile fileA("agentsynth_clipslane_cache_a.agpk");
    ScopedPeaksFile fileB("agentsynth_clipslane_cache_b.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(fileA.file, makeWaveformData(50, 0.1f)));
    ASSERT_TRUE(synth::PeaksFile::write(fileB.file, makeWaveformData(400, 0.9f)));

    juce::File current = fileA.file;
    f.lane.setPeaksResolver([&current](const juce::String&) { return current; });
    const juce::Image first = f.lane.createComponentSnapshot(f.lane.getLocalBounds());

    // Swap the file the resolver would now return, WITHOUT invalidating: paint() must keep
    // serving the cached (stale) data.
    current = fileB.file;
    const juce::Image stillCached = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_TRUE(imagesIdentical(first, stillCached)) << "the cache must not silently re-resolve every paint";

    f.lane.invalidatePeaksCache();
    const juce::Image afterInvalidate = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_FALSE(imagesIdentical(first, afterInvalidate)) << "invalidation must force a fresh resolve + read";
}

// Regression test for FRO1413: below kMinWidthForWaveform a clip painted nothing; it now paints a one-bar summary.
TEST(TimelineClipLaneWaveformTest, SmallClipPaintsASummaryBarInsteadOfNothing) {
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 0.5, "Tiny"); // 0.5 beat * 40 px/beat = 20 px, under the cutoff
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 200);
    ASSERT_LE(f.lane.getClipRect(clipId).getWidth(), 24) << "sanity: the clip must be under the waveform cutoff";

    const juce::Image withoutPeaks = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_EQ(f.lane.getWaveformShapeForTest(clipId), "none");

    ScopedPeaksFile peaksFile("agentsynth_clipslane_summary.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(peaksFile.file, makeWaveformData(400, 0.8f)));
    const juce::File resolved = peaksFile.file;
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });
    const juce::Image withPeaks = f.lane.createComponentSnapshot(f.lane.getLocalBounds());

    EXPECT_EQ(f.lane.getWaveformShapeForTest(clipId), "summary");
    EXPECT_FALSE(imagesIdentical(withoutPeaks, withPeaks)) << "a small clip with peaks must paint its summary bar";
}

// Regression test for FRO1413: a miss cached by the first paint must not outlive the sidecar appearing once the doc
// notifies, which is what a drop's clip creation does.
TEST(TimelineClipLaneWaveformTest, PeaksWrittenAfterTheFirstPaintShowOnTheNextDocChange) {
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 200);

    ScopedPeaksFile peaksFile("agentsynth_clipslane_late_peaks.agpk");
    const juce::File resolved = peaksFile.file;
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; }); // file does not exist yet
    const juce::Image first = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_EQ(f.lane.getWaveformShapeForTest(clipId), "none");

    ASSERT_TRUE(synth::PeaksFile::write(peaksFile.file, makeWaveformData(400, 0.8f)));
    ASSERT_TRUE(
        f.doc.setClipAsset(clipId, "Audio/take-2.wav", 0.0)); // any doc notification (the resolver ignores the ref)
    const juce::Image second = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_EQ(f.lane.getWaveformShapeForTest(clipId), "columns");
    EXPECT_FALSE(imagesIdentical(first, second));
}

TEST(TimelineClipLaneLiveRecordingTest, LiveStripGrowsOnNewBucketsOnly) {
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    ASSERT_TRUE(f.doc.setTrackArmed(trackId, true));
    f.lane.setSize(2000, 400);

    const auto wavFile = synth::test::uniqueTempFile("agentsynth_clipslane_livestrip.wav");
    const auto peaksFile = synth::test::uniqueTempFile("agentsynth_clipslane_livestrip.agpk");
    wavFile.deleteFile();
    peaksFile.deleteFile();

    constexpr double kSampleRate = 48000.0;
    RecordTapModule tap;
    tap.prepareToPlay(kSampleRate, 256);
    ASSERT_TRUE(tap.startCapture(wavFile, peaksFile, kSampleRate, 2));

    synth::ui::TimelineClipLaneArea::LiveRecordingInfo info;
    info.active = true;
    info.track = trackId;
    info.punchBeat = 0.0;
    info.currentBeat = 4.0;
    info.tap = &tap;

    juce::AudioBuffer<float> buffer(2, 256); // exactly one peak bucket
    juce::MidiBuffer midi;
    buffer.clear();

    tap.processBlock(buffer, midi);
    std::vector<std::pair<float, float>> peaks;
    ASSERT_TRUE(waitForLivePeaks(tap, 2, peaks)) << "one full bucket (both channels) must have flushed by now";

    f.lane.updateLiveRecording(info); // first frame: always a repaint
    const int afterFirst = f.lane.getLiveStripRepaintCountForTest();
    EXPECT_GT(afterFirst, 0);

    // Same info again, no new samples pushed: bucket count is unchanged -> no additional repaint.
    f.lane.updateLiveRecording(info);
    EXPECT_EQ(f.lane.getLiveStripRepaintCountForTest(), afterFirst)
        << "an unchanged bucket count must not trigger a repaint";

    // Push another full bucket and wait for it to flush -> a repaint.
    tap.processBlock(buffer, midi);
    ASSERT_TRUE(waitForLivePeaks(tap, 4, peaks));
    f.lane.updateLiveRecording(info);
    EXPECT_GT(f.lane.getLiveStripRepaintCountForTest(), afterFirst) << "new buckets must trigger a repaint";

    tap.stopCapture();
    wavFile.deleteFile();
    peaksFile.deleteFile();
}

TEST(TimelineClipLaneWaveformTest, SourceOffsetShiftsWaveform) {
    using synth::ui::TimelineClipLaneArea;

    // sampleRate chosen so 1 second is an EXACT whole number of buckets (25600 / 256 = 100),
    // which keeps the expected shift/length arithmetic exact rather than off-by-one from floor/
    // ceil rounding at a non-bucket-aligned sample offset.
    constexpr double kSampleRate = 25600.0;
    constexpr double kBpm = 120.0;
    constexpr double kLengthBeats = 4.0; // 2 seconds at 120 bpm

    const auto data = makeWaveformData(400, 1.0f);

    const auto atZero = TimelineClipLaneArea::bucketRangeForClip(data, kLengthBeats, 0.0, kBpm, kSampleRate);
    const auto atOneSecond = TimelineClipLaneArea::bucketRangeForClip(data, kLengthBeats, 1.0, kBpm, kSampleRate);

    ASSERT_GT(atZero.bucketCount, 0);
    constexpr int kExpectedShiftBuckets = 100; // 1 second * 25600 Hz / 256 samples-per-bucket
    EXPECT_EQ(atOneSecond.firstBucket, atZero.firstBucket + kExpectedShiftBuckets);
    EXPECT_EQ(atOneSecond.bucketCount, atZero.bucketCount)
        << "same clip length -> same bucket-window size, just shifted";

    // Empty peaks data yields a zero-length range rather than an out-of-bounds one.
    synth::PeaksFile::Data empty;
    empty.bucketSize = 256;
    empty.numChannels = 1;
    const auto emptyRange = TimelineClipLaneArea::bucketRangeForClip(empty, kLengthBeats, 0.0, kBpm, kSampleRate);
    EXPECT_EQ(emptyRange.bucketCount, 0);
}

TEST(TimelineClipLaneWaveformTest, BucketRangeUsesTheFileRateNotTheTransportRate) {
    using synth::ui::TimelineClipLaneArea;

    // Regression test for FRO1520: a 44.1 kHz file under a 48 kHz transport had its waveform sliced
    // at the transport rate, so it drifted 8% against the audio.
    constexpr double kBpm = 120.0;
    constexpr double kLengthBeats = 4.0; // 2 seconds

    auto data = makeWaveformData(400, 1.0f);
    data.sampleRate = 44100.0;
    const auto atFileRate = TimelineClipLaneArea::bucketRangeForClip(data, kLengthBeats, 1.0, kBpm, 48000.0);

    auto reference = makeWaveformData(400, 1.0f); // no rate of its own: the passed rate is the fallback
    const auto expected = TimelineClipLaneArea::bucketRangeForClip(reference, kLengthBeats, 1.0, kBpm, 44100.0);
    EXPECT_EQ(atFileRate.firstBucket, expected.firstBucket);
    EXPECT_EQ(atFileRate.bucketCount, expected.bucketCount);

    const auto atTransportRate = TimelineClipLaneArea::bucketRangeForClip(reference, kLengthBeats, 1.0, kBpm, 48000.0);
    EXPECT_NE(atFileRate.firstBucket, atTransportRate.firstBucket) << "the two rates must give different ranges";
}

TEST(TimelineClipLaneWaveformTest, MissingAssetPaintsPlaceholder) {
    int missingResolverCalls = 0;

    const juce::Image missingImage = [&] {
        ClipLaneFixture f;
        const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Missing");
        // EXPECT rather than ASSERT: this lambda returns a value, and ASSERT_* expands to a bare
        // `return;` on failure, which cannot coexist with a non-void return type.
        EXPECT_TRUE(clipId.isValid());
        EXPECT_TRUE(f.doc.setClipAsset(clipId, "Audio/ghost.wav", 0.0));
        f.lane.setAssetExistsResolver([&](const juce::String&) {
            ++missingResolverCalls;
            return false;
        });
        f.lane.setSize(1000, 200);

        // Paint TWICE — the existence answer must be cached per assetRef, not re-queried every
        // paint (the same contract the peaks cache already has).
        const auto first = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
        const auto second = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
        EXPECT_TRUE(imagesIdentical(first, second));
        return second;
    }();
    EXPECT_EQ(missingResolverCalls, 1) << "the existence check must be cached per assetRef";

    const juce::Image presentImage = [] {
        ClipLaneFixture f;
        const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Present");
        EXPECT_TRUE(clipId.isValid());
        EXPECT_TRUE(f.doc.setClipAsset(clipId, "Audio/real.wav", 0.0));

        ScopedPeaksFile peaksFile("agentsynth_clipslane_missing_placeholder.agpk");
        EXPECT_TRUE(synth::PeaksFile::write(peaksFile.file, makeWaveformData(400, 0.8f)));
        const juce::File resolved = peaksFile.file;
        f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });
        f.lane.setAssetExistsResolver([](const juce::String&) { return true; });
        f.lane.setSize(1000, 200);
        return f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    }();

    const juce::Image midiImage = [] {
        ClipLaneFixture f;
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Midi 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Notes");
        EXPECT_TRUE(clipId.isValid());
        f.doc.addNote(clipId, makeNote(0.0, 60));
        f.lane.setSize(1000, 200);
        return f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    }();

    ASSERT_FALSE(missingImage.isNull());
    ASSERT_FALSE(presentImage.isNull());
    ASSERT_FALSE(midiImage.isNull());
    EXPECT_FALSE(imagesIdentical(missingImage, presentImage))
        << "the placeholder must not look like a normal waveform clip";
    EXPECT_FALSE(imagesIdentical(missingImage, midiImage))
        << "the placeholder must not look like a plain MIDI (no-asset) clip";
}

TEST(TimelineClipLaneWaveformTest, NoResolverInstalledAssumesAssetExists) {
    // Degrade-gracefully contract: without setAssetExistsResolver ever being called, paint() must
    // NOT draw a placeholder — existing callers (and existing snapshot tests) that never wire this
    // resolver must see byte-identical output.
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 200);

    EXPECT_TRUE(f.lane.getClipRect(clipId).getWidth() > 24) << "sanity: the clip must be wide enough to paint into";
    // No crash, no assertion failure — the absence of a resolver is itself the thing under test.
    const auto snapshot = f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_FALSE(snapshot.isNull());
}

// A scroll frame repaints the lane: drawing the notes of every track, the rows scrolled out of view included, made it
// cost in proportion to the project (docs/layout/rendering.md#per-frame-work-does-not-grow-with-the-patch).
TEST(TimelineClipLanePaintCost, APaintDrawsOnlyTheClipsOnRowsInView) {
    ClipLaneFixture f;
    constexpr int kTracks = 60;
    for (int i = 0; i < kTracks; ++i) {
        const auto track = f.doc.addTrack(TrackKind::Midi, "Track " + juce::String(i + 1));
        const auto clip = f.doc.addClip(track, 0.0, 8.0, "Clip");
        for (int n = 0; n < 16; ++n)
            f.doc.addNote(clip, makeNote(n * 0.5, 48 + n));
    }
    f.lane.setSize(1200, 200);
    const int before = f.lane.getClipsPaintedForTest();
    (void)f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    const int painted = f.lane.getClipsPaintedForTest() - before;
    EXPECT_GT(painted, 0);
    EXPECT_LT(painted, kTracks / 4) << "only the rows a 200 px lane shows";

    f.state.trackScrollY = 30.0 * 40;
    f.lane.repaint();
    const int scrolledBefore = f.lane.getClipsPaintedForTest();
    (void)f.lane.createComponentSnapshot(f.lane.getLocalBounds());
    EXPECT_LT(f.lane.getClipsPaintedForTest() - scrolledBefore, kTracks / 4) << "scrolled down, still only those";
}

// Kind guard (downsample-skip): at every clip width, a single loud bucket among quiet ones must reach the drawn
// columns. The committed-clip painter and the live strip both go through paintWaveformColumns, so this covers both;
// the pure aggregation is pinned over widths 1..400 in PeaksFileTests.
TEST(TimelineClipLaneWaveformTest, SingleLoudBucketIsDrawnAtEveryClipWidth) {
    ScopedPeaksFile quiet("agentsynth_clipslane_spike_quiet.agpk");
    ScopedPeaksFile spike("agentsynth_clipslane_spike_loud.agpk");
    auto quietData = makeWaveformData(1000, 0.05f);
    auto spikeData = quietData;
    spikeData.buckets[20] = {-1.0f, 1.0f}; // inside the clip's first bucket window at every width
    ASSERT_TRUE(synth::PeaksFile::write(quiet.file, quietData));
    ASSERT_TRUE(synth::PeaksFile::write(spike.file, spikeData));

    for (int width = 25; width <= 400; ++width) {
        ClipLaneFixture f;
        const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, (double)width / 40.0, "Take");
        ASSERT_TRUE(clipId.isValid());
        ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
        f.lane.setSize(500, 200);

        juce::File current = quiet.file;
        f.lane.setPeaksResolver([&current](const juce::String&) { return current; });
        const juce::Image quietImage = paintLaneSoftware(f.lane);
        current = spike.file;
        f.lane.invalidatePeaksCache();
        const juce::Image spikeImage = paintLaneSoftware(f.lane);

        const auto rect = f.lane.getClipRect(clipId);
        ASSERT_EQ(f.lane.getWaveformShapeForTest(clipId), "columns") << "width " << width;
        EXPECT_TRUE(differsInRows(quietImage, spikeImage, rect.getY(), rect.getY() + rect.getHeight() / 4))
            << "the loud bucket vanished at clip width " << width;
    }
}

namespace {

// Peaks of `numBuckets` buckets: the first half at (peakQuiet, rmsQuiet), the second at (peakLoud, rmsLoud).
synth::PeaksFile::Data makeWaveformDataWithRms(int numBuckets, float peakQuiet, float rmsQuiet, float peakLoud,
                                               float rmsLoud) {
    synth::PeaksFile::Data data;
    data.bucketSize = 256;
    data.numChannels = 1;
    for (int i = 0; i < numBuckets; ++i) {
        const bool loud = i >= numBuckets / 2;
        const float peak = loud ? peakLoud : peakQuiet;
        data.buckets.emplace_back(-peak, peak);
        data.rms.push_back(loud ? rmsLoud : rmsQuiet);
    }
    return data;
}

struct ColumnInk {
    int inkRows = 0;  // rows that differ from the clip fill (peak shape plus core)
    int bodyRows = 0; // rows at the level furthest from the fill (the RMS core)
};

// Scans one pixel column of the clip body against `empty`, the same lane painted with no waveform. The wave can be
// darker or lighter than the clip (a deep shade, or a light one on a dark clip), so rows count by distance.
ColumnInk scanColumn(const juce::Image& image, const juce::Image& empty, juce::Rectangle<int> rect, int x) {
    std::vector<float> rows;
    for (int y = rect.getY() + 3; y < rect.getBottom() - 3; ++y)
        rows.push_back(std::abs(image.getPixelAt(x, y).getBrightness() - empty.getPixelAt(x, y).getBrightness()));
    const float furthest = *std::max_element(rows.begin(), rows.end());
    ColumnInk ink;
    for (const float d : rows) {
        ink.inkRows += d > 0.01f ? 1 : 0;
        ink.bodyRows += d >= furthest - 0.01f && furthest > 0.05f ? 1 : 0;
    }
    return ink;
}

} // namespace

// A clip with RMS draws a peak shape with a denser, narrower core inside it: a quiet
// then loud clip has a narrow body in the quiet half and a wide one in the loud half, always inside the outline.
TEST(TimelineClipLaneWaveformTest, RmsCoreIsDenserAndNarrowerThanThePeakShape) {
    ScopedPeaksFile peaks("agentsynth_clipslane_rms_body.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(peaks.file, makeWaveformDataWithRms(400, 0.3f, 0.05f, 0.9f, 0.5f)));
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 240);
    const juce::File resolved = peaks.file;
    const juce::Image empty = paintLaneSoftware(f.lane);
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });

    const juce::Image image = paintLaneSoftware(f.lane);
    const auto rect = f.lane.getClipRect(clipId);
    const auto quiet = scanColumn(image, empty, rect, rect.getX() + rect.getWidth() * 3 / 10);
    const auto loud = scanColumn(image, empty, rect, rect.getX() + rect.getWidth() * 8 / 10);

    EXPECT_GT(quiet.bodyRows, 0) << "the quiet half still has a body";
    EXPECT_GT(quiet.inkRows, quiet.bodyRows * 3) << "outline (peak 0.3) is much taller than the body (rms 0.05)";
    EXPECT_GT(loud.inkRows, loud.bodyRows + 10) << "outline rows remain around the body";
    EXPECT_GT(loud.bodyRows, quiet.bodyRows * 3) << "a louder part has a taller body";
    EXPECT_GT(loud.inkRows, quiet.inkRows) << "and a taller outline";
}

// A loud constant tone (a high peak with a sine's RMS) shows an outline AND a body: not one solid block.
TEST(TimelineClipLaneWaveformTest, LoudConstantToneShowsAnOutlineAroundABody) {
    ScopedPeaksFile peaks("agentsynth_clipslane_rms_tone.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(peaks.file, makeWaveformDataWithRms(400, 0.8f, 0.57f, 0.8f, 0.57f)));
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 240);
    const juce::File resolved = peaks.file;
    const juce::Image empty = paintLaneSoftware(f.lane);
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });

    const juce::Image image = paintLaneSoftware(f.lane);
    const auto rect = f.lane.getClipRect(clipId);
    const auto col = scanColumn(image, empty, rect, rect.getX() + rect.getWidth() / 2);
    EXPECT_GT(col.bodyRows, 0);
    EXPECT_GT(col.inkRows, col.bodyRows + 10) << "a peak band shows above and below the core";
    EXPECT_LT(col.bodyRows, col.inkRows * 3 / 4) << "the body is not the whole column";
}

// A version 1 file (no RMS) still draws exactly as before: one flat shade, no core level.
TEST(TimelineClipLaneWaveformTest, PeaksWithoutRmsDrawAsAPlainOutline) {
    ScopedPeaksFile peaks("agentsynth_clipslane_no_rms.agpk");
    ASSERT_TRUE(synth::PeaksFile::write(peaks.file, makeWaveformData(400, 0.6f)));
    ClipLaneFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Audio, "Audio 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 20.0, "Take");
    ASSERT_TRUE(clipId.isValid());
    ASSERT_TRUE(f.doc.setClipAsset(clipId, "Audio/take-1.wav", 0.0));
    f.lane.setSize(1000, 240);
    const juce::File resolved = peaks.file;
    const juce::Image empty = paintLaneSoftware(f.lane);
    f.lane.setPeaksResolver([resolved](const juce::String&) { return resolved; });

    const juce::Image image = paintLaneSoftware(f.lane);
    const auto rect = f.lane.getClipRect(clipId);
    const auto col = scanColumn(image, empty, rect, rect.getX() + rect.getWidth() / 2);
    EXPECT_GT(col.inkRows, 0);
    EXPECT_GE(col.bodyRows, col.inkRows - 4)
        << "every inked row is the same single wash (bar two antialiased edge rows)";
}

namespace {

// The lane painted as `strip`-wide vertical slices, each with its own clip region, into one image: what the
// playhead's narrow repaints add up to.
juce::Image paintLaneInStrips(TimelineClipLaneArea& lane, int strip) {
    juce::Image image(juce::Image::ARGB, lane.getWidth(), lane.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    for (int x = 0; x < lane.getWidth(); x += strip) {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(juce::Rectangle<int>(x, 0, strip, lane.getHeight()));
        lane.paintEntireComponent(g, true);
    }
    return image;
}

enum class HatchKind { frozen, missing, plain };

// A clip long enough to run past the strips at every zoom below.
juce::Image paintHatchLane(HatchKind kind, double pixelsPerBeat, int strip, juce::Rectangle<int>& clipRect) {
    ClipLaneFixture f;
    f.state.pixelsPerBeat = pixelsPerBeat;
    const auto trackId = f.doc.addTrack(kind == HatchKind::plain ? TrackKind::Midi : TrackKind::Audio, "Track");
    const auto clipId = f.doc.addClip(trackId, 0.5, 30.0, "Clip");
    EXPECT_TRUE(clipId.isValid());
    if (kind == HatchKind::missing) {
        EXPECT_TRUE(f.doc.setClipAsset(clipId, "Audio/ghost.wav", 0.0));
        f.lane.setAssetExistsResolver([](const juce::String&) { return false; });
    }
    if (kind == HatchKind::frozen) {
        synth::TrackFreeze freeze;
        freeze.assetRef = "Audio/freeze-1.wav";
        freeze.stripUuid = "strip";
        freeze.lengthBeats = 30.0;
        EXPECT_TRUE(f.doc.setTrackFreeze(trackId, freeze));
    }
    f.lane.setSize(1000, 200);
    clipRect = f.lane.getClipRect(clipId);
    return strip <= 0 ? paintLaneSoftware(f.lane) : paintLaneInStrips(f.lane, strip);
}

} // namespace

// Regression test for FRO2874: the hatch of a frozen or missing-asset clip took its phase from the area being
// repainted, so the playhead's narrow strips drew it shifted and it showed as upright bands behind the playhead.
TEST(TimelineClipLaneHatchTest, RepaintingInNarrowStripsDrawsTheSamePixelsAsOnePaint) {
    for (const auto kind : {HatchKind::frozen, HatchKind::missing, HatchKind::plain})
        for (const double zoom : {4.0, 40.0, 400.0})
            for (const int strip : {7, 13, 50}) {
                juce::Rectangle<int> rect;
                const auto whole = paintHatchLane(kind, zoom, 0, rect);
                const auto pieces = paintHatchLane(kind, zoom, strip, rect);
                // The clip's body, inside its outline: what the hatch is drawn over.
                const auto body = rect.reduced(3).getIntersection(whole.getBounds());
                ASSERT_FALSE(body.isEmpty());
                juce::String where;
                for (int y = body.getY(); y < body.getBottom() && where.isEmpty(); ++y)
                    for (int x = body.getX(); x < body.getRight(); ++x)
                        if (whole.getPixelAt(x, y) != pieces.getPixelAt(x, y)) {
                            where = "first difference at " + juce::String(x) + "," + juce::String(y);
                            break;
                        }
                EXPECT_TRUE(where.isEmpty())
                    << "kind " << (int)kind << " zoom " << zoom << " strip " << strip << " " << where;
            }
}

TEST(TimelineClipLaneHatchTest, TheHatchPhaseFollowsTheClipNotTheArea) {
    // A hatch drawn only over the right part of an area has the stripes the whole area has there.
    juce::Image a(juce::Image::ARGB, 60, 20, true, juce::SoftwareImageType());
    juce::Image b(juce::Image::ARGB, 60, 20, true, juce::SoftwareImageType());
    {
        juce::Graphics g(a);
        g.setColour(juce::Colours::white);
        synth::ui::paintAnchoredHatch(g, juce::Rectangle<float>(0, 0, 60, 20), 3.0, 7.0f);
    }
    {
        juce::Graphics g(b);
        g.setColour(juce::Colours::white);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(juce::Rectangle<int>(31, 0, 29, 20));
        synth::ui::paintAnchoredHatch(g, juce::Rectangle<float>(31, 0, 29, 20), 3.0, 7.0f);
    }
    for (int y = 0; y < 20; ++y)
        for (int x = 31; x < 60; ++x)
            ASSERT_EQ(a.getPixelAt(x, y), b.getPixelAt(x, y)) << x << "," << y;
}
