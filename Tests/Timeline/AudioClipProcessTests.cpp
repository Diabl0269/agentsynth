// AudioClipProcessTests.cpp -- Reverse and Normalize below the UI: the gain Normalize writes, the clip fields Reverse
// rewrites, the two file operations (a window played backwards, the loudest peak of a window) and the step names.
#include "AppUndoManagerStepLabels.h"
#include "SoundBrowser/LoopStretchFile.h"
#include "Timeline/AudioClipProcess.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace {

juce::File tempFolder() {
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("agentsynth-process-" + juce::Uuid().toDashedString());
    dir.createDirectory();
    return dir;
}

bool writeWav(const juce::File& file, int frames, int channels, double rate, float (*sample)(int frame, int channel)) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), rate, (unsigned)channels, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    juce::AudioBuffer<float> data(channels, frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            data.setSample(c, i, sample(i, c));
    return writer->writeFromAudioSampleBuffer(data, 0, frames);
}

juce::AudioBuffer<float> readWav(const juce::File& file) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    juce::AudioBuffer<float> data;
    if (reader == nullptr)
        return data;
    data.setSize((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&data, 0, data.getNumSamples(), 0, true, true);
    return data;
}

// A ramp that is different in every frame, and louder in the right channel.
float ramp(int frame, int channel) { return (float)(frame + 1) / 1000.0f * (channel == 0 ? 0.5f : 1.0f); }

} // namespace

TEST(AudioClipProcessTest, NormalizeWritesTheGainThatBringsThePeakToTheTarget) {
    const auto half = synth::normalizeGainFor(0.5f);
    ASSERT_TRUE(half.has_value());
    EXPECT_NEAR(half->gainDb, 5.0, 1e-9) << "-6.02 dBFS to -1 dBFS, rounded to the handle's 0.1 dB";
    EXPECT_FALSE(half->limited);

    const auto loud = synth::normalizeGainFor(1.0f);
    ASSERT_TRUE(loud.has_value());
    EXPECT_NEAR(loud->gainDb, synth::kNormalizeTargetDb, 1e-9);

    const auto over = synth::normalizeGainFor(2.0f);
    ASSERT_TRUE(over.has_value());
    EXPECT_LT(over->gainDb, 0.0) << "a peak above full scale is brought down";
}

TEST(AudioClipProcessTest, ANormalizeLevelIsANumberFromMinus50To0) {
    EXPECT_EQ(synth::parseNormalizeLevel(" -6 "), -6.0);
    EXPECT_EQ(synth::parseNormalizeLevel("-0.04"), 0.0);
    EXPECT_EQ(synth::parseNormalizeLevel("-50"), -50.0);
    for (const char* bad : {"", "-", "1", "-50.1", "-6dB", "--6", "6-", "-1.2.3"})
        EXPECT_FALSE(synth::parseNormalizeLevel(bad).has_value()) << bad;
    EXPECT_EQ(synth::normalizeLevelText(-6.0), "-6.0");
    EXPECT_EQ(synth::normalizeLevelFrom("-12.0"), -12.0);
    EXPECT_EQ(synth::normalizeLevelFrom("loud"), synth::kNormalizeTargetDb);
}

TEST(AudioClipProcessTest, NormalizeKeepsToTheGainRangeAndSaysSoWhenItHadTo) {
    const auto quiet = synth::normalizeGainFor(0.01f); // -40 dBFS needs +39 dB
    ASSERT_TRUE(quiet.has_value());
    EXPECT_DOUBLE_EQ(quiet->gainDb, synth::kClipGainMaxDb);
    EXPECT_TRUE(quiet->limited);
    EXPECT_FALSE(synth::normalizeGainFor(0.0f).has_value()) << "silence has no level to raise";
    EXPECT_FALSE(synth::normalizeGainFor(std::nanf("")).has_value());
}

TEST(AudioClipProcessTest, TheGainRangeIsTheGainHandlesRange) {
    EXPECT_DOUBLE_EQ(synth::kClipGainMinDb, synth::ui::ClipFadeGainHandles::kMinGainDb);
    EXPECT_DOUBLE_EQ(synth::kClipGainMaxDb, synth::ui::ClipFadeGainHandles::kMaxGainDb);
}

TEST(AudioClipProcessTest, ReverseRepointsTheClipAndKeepsItsLookAndLevel) {
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Audio, "Audio 1");
    const auto id = doc.addClip(track, 4.0, 2.0, "hit");
    ASSERT_TRUE(doc.setClipAsset(id, "Audio/hit.wav", 0.25));
    ASSERT_TRUE(doc.setClipStretchOrigin(id, synth::Clip::StretchOrigin{"Audio/orig.wav", 0.0, 2.0}));
    ASSERT_TRUE(doc.setClipGainDb(id, -3.0));
    ASSERT_TRUE(doc.setClipFades(id, 0.5, 0.25));

    ASSERT_TRUE(synth::applyAudioClipReverse(doc, id, "Audio/hit-reversed.wav"));

    const auto* clip = doc.getClip(id);
    EXPECT_EQ(clip->assetRef, juce::String("Audio/hit-reversed.wav"));
    EXPECT_DOUBLE_EQ(clip->sourceStartSeconds, 0.0);
    EXPECT_FALSE(clip->stretchOrigin.has_value()) << "a later stretch starts from the audio the clip plays now";
    EXPECT_DOUBLE_EQ(clip->startBeat, 4.0);
    EXPECT_DOUBLE_EQ(clip->lengthBeats, 2.0);
    EXPECT_DOUBLE_EQ(clip->gainDb, -3.0);
    EXPECT_DOUBLE_EQ(clip->fadeInBeats, 0.5);
    EXPECT_DOUBLE_EQ(clip->fadeOutBeats, 0.25);

    const auto midi = doc.addClip(doc.addTrack(synth::TrackKind::Midi, "Keys"), 0.0, 4.0, "m");
    EXPECT_FALSE(synth::applyAudioClipReverse(doc, midi, "Audio/x.wav")) << "a MIDI clip has no audio";
}

TEST(AudioClipProcessTest, AReversedWindowIsTheWindowBackwardsAndReversingAgainGivesItBack) {
    const auto dir = tempFolder();
    const auto source = dir.getChildFile("src.wav");
    ASSERT_TRUE(writeWav(source, 4000, 2, 1000.0, ramp));

    // Frames 1000..2999 of the file (a window of 2 s from 1 s at 1 kHz).
    const auto once = dir.getChildFile("once.wav");
    ASSERT_TRUE(synth::soundbrowser::renderReversedWindow(source, 1.0, 2.0, once));
    const auto reversed = readWav(once);
    ASSERT_EQ(reversed.getNumSamples(), 2000);
    ASSERT_EQ(reversed.getNumChannels(), 2);
    for (int i : {0, 1, 999, 1999})
        for (int c = 0; c < 2; ++c)
            EXPECT_NEAR(reversed.getSample(c, i), ramp(2999 - i, c), 1e-6) << "frame " << i << " channel " << c;

    const auto twice = dir.getChildFile("twice.wav");
    ASSERT_TRUE(synth::soundbrowser::renderReversedWindow(once, 0.0, 2.0, twice));
    const auto back = readWav(twice);
    ASSERT_EQ(back.getNumSamples(), 2000);
    for (int i = 0; i < 2000; i += 97)
        EXPECT_NEAR(back.getSample(1, i), ramp(1000 + i, 1), 1e-6) << "the original window, sample for sample";
    dir.deleteRecursively();
}

TEST(AudioClipProcessTest, AWindowPastTheEndOfTheFileIsCutThereNotPaddedWithSilence) {
    const auto dir = tempFolder();
    const auto source = dir.getChildFile("short.wav");
    ASSERT_TRUE(writeWav(source, 1500, 1, 1000.0, ramp));
    const auto out = dir.getChildFile("out.wav");
    ASSERT_TRUE(synth::soundbrowser::renderReversedWindow(source, 0.5, 10.0, out));
    const auto data = readWav(out);
    ASSERT_EQ(data.getNumSamples(), 1000) << "only the 1 s the file holds after 0.5 s";
    EXPECT_NEAR(data.getSample(0, 0), ramp(1499, 0), 1e-6) << "the file's last sample plays first";

    EXPECT_FALSE(synth::soundbrowser::renderReversedWindow(source, 5.0, 1.0, out))
        << "a window past the end holds nothing";
    EXPECT_FALSE(synth::soundbrowser::renderReversedWindow(source, 0.0,
                                                           synth::soundbrowser::kMaxReverseWindowSeconds + 1.0, out));
    EXPECT_FALSE(synth::soundbrowser::renderReversedWindow(dir.getChildFile("none.wav"), 0.0, 1.0, out));
    dir.deleteRecursively();
}

TEST(AudioClipProcessTest, TheWindowPeakIsTheLoudestSampleOfThePartTheClipPlays) {
    const auto dir = tempFolder();
    const auto source = dir.getChildFile("peak.wav");
    ASSERT_TRUE(writeWav(source, 200000, 2, 48000.0, ramp)); // louder every frame: more than one read block
    EXPECT_NEAR(synth::soundbrowser::windowPeak(source, 0.0, 1.0), ramp(47999, 1), 1e-6);
    EXPECT_NEAR(synth::soundbrowser::windowPeak(source, 1.0, 100.0), ramp(199999, 1), 1e-6) << "cut at the file's end";
    EXPECT_LT(synth::soundbrowser::windowPeak(source, 500.0, 1.0), 0.0) << "past the end: nothing to measure";
    EXPECT_LT(synth::soundbrowser::windowPeak(dir.getChildFile("none.wav"), 0.0, 1.0), 0.0);
    dir.deleteRecursively();
}

TEST(AudioClipProcessTest, AReverseAndANormalizeAreNamedInTheUndoHistory) {
    const auto timeline = [](const char* clip) {
        return juce::JSON::parse(juce::String(R"({"tracks":[{"id":1,"name":"Audio 1","clips":[{"id":7,)") + clip +
                                 R"(}]}]})");
    };
    const auto base = timeline(R"("assetRef":"Audio/hit.wav","gainDb":0,"startBeat":0,"lengthBeats":4)");
    EXPECT_EQ(undo_label::forTimeline(
                  base, timeline(R"("assetRef":"Audio/hit-reversed.wav","gainDb":0,"startBeat":0,"lengthBeats":4)"))
                  .text,
              "Change clip audio");
    EXPECT_EQ(undo_label::forTimeline(
                  base, timeline(R"("assetRef":"Audio/hit.wav","gainDb":5,"startBeat":0,"lengthBeats":4)"))
                  .text,
              "Change clip gain");
}
