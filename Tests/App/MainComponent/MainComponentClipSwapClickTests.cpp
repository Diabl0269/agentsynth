// MainComponentClipSwapClickTests.cpp -- an edit that mutes, reverses, cuts, deletes or replaces a clip while it plays
// cross-fades from what was sounding to the new state. Driven through the real app's edit and undo paths, on a fake
// device; the WAVs go to $AGENTSYNTH_CLICK_WAV_DIR when set.
#include "ClipClickRig.h"
#include "MainComponent/MainComponentAudioImport.h"
#include "Timeline/AudioClipProcess.h"
#include "UserSettings.h"
#include <functional>

namespace {

using namespace synth::test::clipclick;

constexpr int kFadeSamples = 480; // 10 ms at 48 kHz

// Runs one edit while playing. With `pumped` false the prefetch thread does nothing for a few blocks after it, as when
// the edit lands just before an audio block.
void edit(PlayingClip& p, bool pumped, const std::function<void()>& change) {
    change();
    if (!pumped)
        p.runBlocks(4, false);
    p.run(0.25);
}

// What one edit may do to a constant source: no step beyond a 10 ms ramp, no level outside the old and new ones.
struct Span {
    size_t from = 0;
    float before = 0.0f, after = 0.0f;
};

void expectCrossFade(const PlayingClip& p, const Span& span, const juce::String& what) {
    const std::vector<float> part(p.tapped.begin() + (std::ptrdiff_t)span.from - 1, p.tapped.end());
    const float step = largestStep(part);
    const float low = *std::min_element(part.begin(), part.end());
    const float high = *std::max_element(part.begin(), part.end());
    std::printf("%s block %d: largest step %.6f, level %.6f..%.6f (%.6f -> %.6f)\n", what.toRawUTF8(), p.blockSize(),
                step, low, high, span.before, span.after);
    const float ramp = std::abs(span.after - span.before) / (float)kFadeSamples;
    EXPECT_LE(step, ramp * 1.05f + 1e-6f) << what;
    EXPECT_GE(low, std::min(span.before, span.after) - 1e-5f) << what << ": no dropout";
    EXPECT_LE(high, std::max(span.before, span.after) + 1e-5f) << what << ": nothing adds up";
    EXPECT_NEAR(p.tapped.back(), span.after, 1e-6f) << what << ": settles at the new state";
}

// Runs `change` and checks the fade from the level heard before it to `after`.
void checkEdit(PlayingClip& p, bool pumped, float after, const juce::String& what,
               const std::function<void()>& change) {
    const Span span{p.tapped.size(), p.tapped.back(), after};
    edit(p, pumped, change);
    expectCrossFade(p, span, what);
}

// Mute, unmute, and undo and redo of it.
void muteClip(PlayingClip& p, bool muted) {
    p.mc->getUndoManager().recordTimelineChange(p.mc->getTimelineDoc(),
                                                [&] { p.mc->getTimelineDoc().setClipMuted(p.clip, muted); });
}

synth::SongTempo songOf() { return {0.5, nullptr}; } // the default 120 bpm

// The audio clip editor's Normalize or Reverse on beats [from, to) of the clip.
std::vector<synth::Clip> partOf(PlayingClip& p, double from, double to) {
    auto part = *p.mc->getTimelineDoc().getClip(p.clip);
    part.sourceStartSeconds += (from - part.startBeat) * 0.5;
    part.startBeat = from;
    part.lengthBeats = to - from;
    return {part};
}

std::function<std::vector<synth::ClipId>()> cutTo(PlayingClip& p, double from, double to) {
    return [&p, from, to] {
        return std::vector<synth::ClipId>{p.mc->getTimelineDoc().splitClipAtRangeEdges(p.clip, from, to, songOf())};
    };
}

class ClipSwapClick : public ::testing::TestWithParam<std::tuple<int, bool>> {
protected:
    void SetUp() override {
        keys_.emplace(juce::StringArray{"recentProjects", synth::kNormalizeLevelSettingKey});
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::test::userSettingsTestOptions());
        if (auto* settings = props.getUserSettings()) {
            settings->removeValue(synth::kNormalizeLevelSettingKey);
            settings->saveIfNeeded();
        }
    }
    void TearDown() override { keys_.reset(); }
    int block() const { return std::get<0>(GetParam()); }
    bool pumped() const { return std::get<1>(GetParam()); }
    std::optional<synth::test::PersistedKeysGuard> keys_;
};

TEST_P(ClipSwapClick, MuteAndUnmuteCrossFade) {
    PlayingClip p(block(), /*sine=*/false);
    p.run(0.25);
    auto& undo = p.mc->getUndoManager();
    checkEdit(p, pumped(), 0.0f, "mute", [&] { muteClip(p, true); });
    checkEdit(p, pumped(), kAmp, "unmute", [&] { muteClip(p, false); });
    checkEdit(p, pumped(), 0.0f, "undo unmute", [&] { undo.undo(); });
    checkEdit(p, pumped(), kAmp, "redo unmute", [&] { undo.redo(); });
}

TEST_P(ClipSwapClick, ANormalizedPartUndoneAndRedoneCrossFades) {
    PlayingClip p(block(), /*sine=*/false);
    p.run(0.25);
    auto& undo = p.mc->getUndoManager();
    const float loud = juce::Decibels::decibelsToGain(-1.0f);
    const float before = p.tapped.back();
    const size_t from = p.tapped.size();
    edit(p, pumped(),
         [&] { MainComponentAudioImport::normalizeClipParts(*p.mc, partOf(p, 0.5, 11.0), cutTo(p, 0.5, 11.0)); });
    const float after = p.tapped.back();
    ASSERT_NEAR(after, loud, 0.01f);
    expectCrossFade(p, {from, before, after}, "part normalize");
    checkEdit(p, pumped(), kAmp, "undo part normalize", [&] { undo.undo(); });
    checkEdit(p, pumped(), after, "redo part normalize", [&] { undo.redo(); });
}

// A second edit before the first fade has ended carries on from what is heard.
TEST_P(ClipSwapClick, AnUndoInTheMiddleOfAFadeStartsFromTheHeardLevel) {
    PlayingClip p(block(), /*sine=*/false);
    p.run(0.25);
    const size_t from = p.tapped.size();
    muteClip(p, true);
    p.runBlocks(juce::jmax(1, kFadeSamples / (2 * block())), true);
    p.mc->getUndoManager().undo();
    p.run(0.25, pumped());
    p.run(0.1);
    const std::vector<float> part(p.tapped.begin() + (std::ptrdiff_t)from - 1, p.tapped.end());
    EXPECT_LE(largestStep(part), kAmp / (float)kFadeSamples * 1.05f + 1e-6f);
    EXPECT_LE(*std::max_element(part.begin(), part.end()), kAmp + 1e-5f);
    EXPECT_NEAR(p.tapped.back(), kAmp, 1e-6f);
}

// The largest step a sine may take while two of them cross-fade: its own slope plus the fade's.
float sineStepBound(float level) {
    const float slope = level * (float)(juce::MathConstants<double>::twoPi * kSineHz / kRate);
    return slope * 1.05f + 2.0f * level / (float)kFadeSamples;
}

TEST_P(ClipSwapClick, ReverseUndoneAndRedoneCrossFades) {
    PlayingClip p(block(), /*sine=*/true);
    p.run(0.25);
    auto& undo = p.mc->getUndoManager();
    edit(p, pumped(), [&] { MainComponentAudioImport::reverseAudioClips(*p.mc, {p.clip}); });
    const auto ref = p.mc->getTimelineDoc().getClip(p.clip)->assetRef;
    const auto reversed = p.mc->getAudioEngine().getAudioClipStreamer().resolveAssetRef(ref);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(reversed));
    ASSERT_NE(reader, nullptr);
    juce::AudioBuffer<float> expected(1, (int)reader->lengthInSamples);
    reader->read(&expected, 0, expected.getNumSamples(), 0, true, false);
    const int last = (int)p.tapped.size() - 1;
    for (int i = last - 2000; i <= last; ++i)
        ASSERT_FLOAT_EQ(p.tapped[(size_t)i], expected.getSample(0, p.firstTapped + i)) << "sample " << i;
    edit(p, pumped(), [&] { undo.undo(); });
    edit(p, pumped(), [&] { undo.redo(); });
    writeClickWav("reverse-block" + juce::String(block()) + (pumped() ? "" : "-unpumped"), p.heard);
    std::printf("reverse block %d: largest step %.6f (bound %.6f)\n", block(), largestStep(p.tapped),
                sineStepBound(kAmp));
    EXPECT_LE(largestStep(p.tapped), sineStepBound(kAmp));
}

// Edits that replace the playing clip's id: the sound carries over.
TEST_P(ClipSwapClick, SplitDeleteAndATakeSwapCrossFade) {
    PlayingClip p(block(), /*sine=*/false);
    p.run(0.25);
    auto& undo = p.mc->getUndoManager();
    auto& doc = p.mc->getTimelineDoc();
    checkEdit(p, pumped(), kAmp, "split before the playhead",
              [&] { undo.recordTimelineChange(doc, [&] { doc.splitClip(p.clip, 0.5); }); });
    checkEdit(p, pumped(), kAmp, "undo split", [&] { undo.undo(); });
    checkEdit(p, pumped(), kAmp, "split after the playhead",
              [&] { undo.recordTimelineChange(doc, [&] { doc.splitClip(p.clip, 11.0); }); });
    checkEdit(p, pumped(), kAmp, "undo split after", [&] { undo.undo(); });
    checkEdit(p, pumped(), 0.0f, "delete", [&] { undo.recordTimelineChange(doc, [&] { doc.removeClip(p.clip); }); });
    checkEdit(p, pumped(), kAmp, "undo delete", [&] { undo.undo(); });
    // Another clip of the same file in the playing one's place, as a take pick does.
    checkEdit(p, pumped(), kAmp * 0.5f, "replaced by another clip", [&] {
        undo.recordTimelineChange(doc, [&] {
            const auto old = *doc.getClip(p.clip);
            const auto fresh = doc.addClip(p.track(), old.startBeat, old.lengthBeats, "take 2");
            doc.setClipAsset(fresh, old.assetRef, old.sourceStartSeconds);
            doc.setClipGainDb(fresh, juce::Decibels::gainToDecibels(0.5));
            doc.removeClip(p.clip);
        });
    });
}

// Seconds later the ring has moved on and the dropped stream is gone: the new one loads before the old audio leaves.
TEST_P(ClipSwapClick, AnEditUndoneSecondsLaterStillFades) {
    PlayingClip p(block(), /*sine=*/false);
    p.run(0.25);
    auto& doc = p.mc->getTimelineDoc();
    p.mc->getUndoManager().recordTimelineChange(doc, [&] { doc.removeClip(p.clip); });
    p.run(3.2);
    juce::Thread::sleep((int)synth::AudioClipStreamer::kLingerMs + 50); // the stream lingers by the wall clock
    p.run(0.05);
    checkEdit(p, pumped(), kAmp, "undo long after a delete", [&] { p.mc->getUndoManager().undo(); });
}

// Every stream of the pool taken: the muted clip still fades out, and comes back with a fade.
TEST_P(ClipSwapClick, AFullStreamPoolStillFades) {
    PlayingClip p(block(), /*sine=*/false);
    auto& doc = p.mc->getTimelineDoc();
    const auto playing = *doc.getClip(p.clip);
    p.mc->getUndoManager().recordTimelineChange(doc, [&] {
        for (int i = 1; i < synth::AudioClipStreamer::kMaxStreams; ++i) {
            const auto later = doc.addClip(p.track(), 100.0 + 2.0 * i, 1.0, "later");
            doc.setClipAsset(later, playing.assetRef, 0.0);
        }
    });
    p.run(0.25);
    ASSERT_EQ(p.mc->getAudioEngine().getAudioClipStreamer().getActiveStreamCount(),
              synth::AudioClipStreamer::kMaxStreams);
    checkEdit(p, pumped(), 0.0f, "mute with the pool full", [&] { muteClip(p, true); });
    checkEdit(p, pumped(), kAmp, "unmute with the pool full", [&] { muteClip(p, false); });
}

// A clip played through the live stretch fades the same way.
TEST_P(ClipSwapClick, AStretchedClipMutesAndReturnsWithoutAStep) {
    PlayingClip p(block(), /*sine=*/true);
    auto& doc = p.mc->getTimelineDoc();
    p.mc->getUndoManager().recordTimelineChange(doc, [&] { doc.setClipSourceBpm(p.clip, 100.0); });
    p.run(0.5);
    const size_t from = p.tapped.size();
    edit(p, pumped(), [&] { muteClip(p, true); });
    edit(p, pumped(), [&] { muteClip(p, false); });
    const std::vector<float> part(p.tapped.begin() + (std::ptrdiff_t)from - 1, p.tapped.end());
    std::printf("stretched block %d: largest step %.6f (bound %.6f)\n", block(), largestStep(part),
                sineStepBound(kAmp));
    EXPECT_LE(largestStep(part), sineStepBound(kAmp) * 1.2f);
    EXPECT_GT(*std::max_element(part.end() - 1000, part.end()), kAmp * 0.5f) << "it plays again";
}

INSTANTIATE_TEST_SUITE_P(Blocks, ClipSwapClick, ::testing::Combine(::testing::Values(64, 128, 512), ::testing::Bool()));

} // namespace
