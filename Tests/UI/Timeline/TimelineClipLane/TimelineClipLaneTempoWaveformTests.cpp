// An audio clip's waveform in a song whose tempo changes: the clip plays its file in real time, so a sound is drawn at
// the beat where it is heard, not evenly along the clip. Also under a move and a stretch preview. Pixel reads use a
// software image.
#include "../../../Timeline/WaveformTestSignals.h"
#include "../../../UniqueTempDir.h"
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/TimelineClipLaneArea/WaveformSampleCache.h"

namespace {

using synth::ui::TimelineClipLaneArea;
using Source = synth::ui::WaveformSource;

constexpr double kRate = 48000.0;

// A silent 10 s file with one loud 5 ms burst, under 4/4 at 120 bpm (0.5 s a beat) to beat 8 and 60 bpm (1 s) after.
struct ClickScene {
    ClipLaneFixture f;
    synth::TransportService transport;
    juce::File wav = synth::test::uniqueTempFile("agentsynth_tempowave.wav");
    juce::File peaks = synth::test::uniqueTempFile("agentsynth_tempowave.agpk");
    synth::ClipId clip;

    ClickScene(double clickSeconds, double start, double length) {
        std::vector<float> samples((std::size_t)(10.0 * kRate), 0.0f);
        for (int i = 0; i < 240; ++i)
            samples[(std::size_t)(clickSeconds * kRate) + (std::size_t)i] = (i / 8) % 2 == 0 ? 0.95f : -0.95f;
        EXPECT_TRUE(waveform_test::writeWav(wav, kRate, samples));
        EXPECT_TRUE(synth::PeaksFile::writeForAudioFile(wav, peaks, 256));
        transport.prepare(kRate, 512);
        synth::TempoChangeList changes;
        changes.items[0].bar = 2;
        changes.items[0].bpm = 60.0;
        changes.count = 1;
        EXPECT_TRUE(transport.setTempoChanges(changes));
        transport.tick(512);
        f.lane.setTransport(&transport);
        f.state.snap = TimelineViewState::Snap::Off;
        const auto track = f.doc.addTrack(TrackKind::Audio, "Audio 1");
        clip = f.doc.addClip(track, start, length, "");
        EXPECT_TRUE(f.doc.setClipAsset(clip, "Audio/take.wav", 0.0));
        f.lane.setSize(1000, 200);
    }
    ~ClickScene() {
        wav.deleteFile();
        peaks.deleteFile();
    }

    void installAudio(bool samplesToo) {
        f.lane.setPeaksResolver([this](const juce::String&) { return peaks; });
        f.lane.setAssetSampleRateResolver([](const juce::String&) { return kRate; });
        if (samplesToo)
            f.lane.setAssetSamplesResolver(
                [this](const juce::String&, std::int64_t from, int num, juce::AudioBuffer<float>& out) {
                    return synth::PeaksFile::readAudioSamples(wav, from, num, out);
                });
    }

    juce::Image paint() {
        juce::Image image(juce::Image::ARGB, f.lane.getWidth(), f.lane.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        f.lane.paintEntireComponent(g, true);
        return image;
    }

    // The first x of the clip, mid-drag or at rest, where the waveform stands far off the silent line. Read in the
    // lower half (a selected clip draws handles along its top), against its own silent first column.
    int burstX() {
        const auto image = paint();
        const auto rect = f.lane.getClipRect(clip);
        const int y = rect.getY() + rect.getHeight() * 3 / 4;
        const int from = std::max(rect.getX() + 3, 0); // silent in every scene
        const float quiet = image.getPixelAt(from, y).getBrightness();
        for (int x = from; x < std::min(rect.getRight() - 3, image.getWidth()); ++x)
            if (std::abs(image.getPixelAt(x, y).getBrightness() - quiet) > 0.05f)
                return x;
        return -1;
    }
    int xOfBeat(double beat) const { return juce::roundToInt(f.state.beatToX(beat)); }
};

} // namespace

TEST(TimelineClipLaneTempoWaveformTest, ASoundAfterTheTempoChangeIsDrawnAtTheBeatItIsHeard) {
    ClickScene scene(6.0, 0.0, 12.0); // 8 beats take 4 s, so 6 s is beat 10
    scene.installAudio(false);
    EXPECT_NEAR(scene.burstX(), scene.xOfBeat(10.0), 2);
    EXPECT_EQ(scene.f.lane.getLastWaveformSourceForTest(), Source::Peaks);
}

TEST(TimelineClipLaneTempoWaveformTest, ASoundBeforeTheTempoChangeIsDrawnAtTheBeatItIsHeard) {
    ClickScene scene(2.0, 0.0, 12.0); // beat 4
    scene.installAudio(false);
    EXPECT_NEAR(scene.burstX(), scene.xOfBeat(4.0), 2);
}

TEST(TimelineClipLaneTempoWaveformTest, TheSampleColumnsPutTheSoundAtTheSameBeat) {
    ClickScene scene(6.0, 0.0, 12.0);
    scene.installAudio(true);
    scene.f.state.pixelsPerBeat = 400.0;
    scene.f.state.firstVisibleBeat = 9.0;
    EXPECT_NEAR(scene.burstX(), scene.xOfBeat(10.0), 3);
    EXPECT_EQ(scene.f.lane.getLastWaveformSourceForTest(), Source::SampleColumns);
}

TEST(TimelineClipLaneTempoWaveformTest, TheSampleLinePutsTheSoundAtTheSameBeat) {
    ClickScene scene(6.0, 0.0, 12.0);
    scene.installAudio(true);
    scene.f.state.pixelsPerBeat = 40000.0;
    scene.f.state.firstVisibleBeat = 9.99;
    EXPECT_NEAR(scene.burstX(), scene.xOfBeat(10.0), 6);
    EXPECT_EQ(scene.f.lane.getLastWaveformSourceForTest(), Source::SampleLine);
}

TEST(TimelineClipLaneTempoWaveformTest, AMovePreviewDrawsTheSoundWhereTheDropWillPlayIt) {
    ClickScene scene(1.0, 0.0, 4.0); // beat 2 at rest
    scene.installAudio(false);
    const auto rect = scene.f.lane.getClipRect(scene.clip);
    const juce::Point<float> from((float)rect.getCentreX(), (float)rect.getCentreY());
    const juce::Point<float> to(from.x + 8.0f * (float)scene.f.state.pixelsPerBeat,
                                from.y); // start at beat 8, 60 bpm from there
    scene.f.lane.mouseDown(leftClick(scene.f.lane, from));
    scene.f.lane.mouseDrag(leftDrag(scene.f.lane, to, from));
    const auto image = scene.paint();
    const int y = rect.getY() + rect.getHeight() * 3 / 4;
    const int x = scene.xOfBeat(9.0); // 1 s after beat 8
    bool drawn = false;
    for (int dx = -2; dx <= 2; ++dx)
        drawn |=
            std::abs(image.getPixelAt(x + dx, y).getBrightness() - image.getPixelAt(x - 12, y).getBrightness()) > 0.05f;
    EXPECT_TRUE(drawn);
    scene.f.lane.mouseUp(leftDrag(scene.f.lane, to, from));
    EXPECT_NEAR(scene.burstX(), x, 2);
}

TEST(TimelineClipLaneTempoWaveformTest, AStretchPreviewScalesTheSoundByTheTimeOfTheNewSpan) {
    ClickScene scene(1.0, 0.0, 4.0); // 2 s, the burst half way
    scene.installAudio(false);
    scene.f.lane.setClipSizingMode(synth::ClipSizingMode::Stretch);
    scene.f.lane.onAudioClipStretchRequested = [](ClipId, double, double) {};
    const auto rect = scene.f.lane.getClipRect(scene.clip);
    const juce::Point<float> from((float)rect.getRight() - 3.0f, (float)rect.getCentreY());
    const juce::Point<float> to(from.x + 8.0f * (float)scene.f.state.pixelsPerBeat,
                                from.y); // [0, 12): 8 s, so half way is 4 s, beat 8
    scene.f.lane.mouseDown(leftClick(scene.f.lane, from));
    scene.f.lane.mouseDrag(leftDrag(scene.f.lane, to, from));
    const auto image = scene.paint();
    const int y = rect.getY() + rect.getHeight() * 3 / 4;
    int first = -1;
    const float quiet = image.getPixelAt(rect.getX() + 3, y).getBrightness();
    for (int x = rect.getX() + 3; first < 0 && x < scene.xOfBeat(12.0) - 3; ++x)
        if (std::abs(image.getPixelAt(x, y).getBrightness() - quiet) > 0.05f)
            first = x;
    EXPECT_NEAR(first, scene.xOfBeat(8.0), 3);
    scene.f.lane.cancelDrag();
}
