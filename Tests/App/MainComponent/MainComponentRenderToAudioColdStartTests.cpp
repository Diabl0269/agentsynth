// Render to audio track and freeze must sound like live looped playback, not like a graph that was just switched on
// (docs/timeline/render-to-audio.md#what-is-rendered): a gliding oscillator's first note glides in from the last note
// of the pass before it, and the clip edges do not click where they cut a sounding signal.
//
// Both guards compare against what the transport plays live (a looped second pass, or the signal around a clip edge),
// so a render that starts cold, or ends on a one-sample step, fails them. Nothing here needs an audio device: the
// engine is clocked by OfflineTransportDriver.

#include "../../Modules/Sampler/SamplerTestWavs.h"
#include "../../Timeline/TakeFileTestHelpers.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentRenderToAudio.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/OscillatorModule.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "Timeline/RenderEdgeDeclick.h"
#include "Transport/BounceExporter.h"
#include "Transport/OfflineTransportDriver.h"
#include "Transport/RenderPreRoll.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>

namespace {

using synth::test::readTakeWav;
using synth::ui::RenderSpan;

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;

class MinimalProviderCS : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "ColdStartMock"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"mock-model"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        if (callback)
            callback(AIResponse{true, "Mock response.", {}, {}});
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "mock-model";
    int requestTimeoutMs = 240000;
};

// Mono master as a flat vector of the left channel plus the right, so one number says how far two passes are apart.
struct Pass {
    juce::AudioBuffer<float> audio; // 2 x samples
    int length() const { return audio.getNumSamples(); }
};

double residualDbBetween(const juce::AudioBuffer<float>& a, int aStart, const juce::AudioBuffer<float>& b, int bStart,
                         int count) {
    float diff = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < count; ++i)
            diff = std::max(diff, std::abs(a.getSample(ch, aStart + i) - b.getSample(ch, bStart + i)));
    return diff > 0.0f ? 20.0 * std::log10((double)diff) : -200.0;
}

float peakBetween(const juce::AudioBuffer<float>& a, int start, int count) {
    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        peak = std::max(peak, a.getMagnitude(ch, start, count));
    return peak;
}

// The largest |sample - previous sample| over [start, start + count), both channels.
float largestStep(const juce::AudioBuffer<float>& a, int start, int count) {
    float step = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = std::max(1, start); i < start + count && i < a.getNumSamples(); ++i)
            step = std::max(step, std::abs(a.getSample(ch, i) - a.getSample(ch, i - 1)));
    return step;
}

// Listening evidence, written only when AGENTSYNTH_EVIDENCE_DIR is set;.
void writeEvidence(const juce::String& name, const juce::AudioBuffer<float>& audio) {
    const char* dir = std::getenv("AGENTSYNTH_EVIDENCE_DIR");
    if (dir == nullptr)
        return;
    const auto file = juce::File(dir).getChildFile(name);
    file.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), kRate, 2, 24, {}, 0));
    if (writer == nullptr)
        return;
    stream.release();
    writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

// [from, to) of `audio` played twice back to back: the wrap of a loop over that stretch.
juce::AudioBuffer<float> clipTwice(const juce::AudioBuffer<float>& audio, int from, int to) {
    juce::AudioBuffer<float> out(2, 2 * (to - from));
    for (int pass = 0; pass < 2; ++pass)
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom(ch, pass * (to - from), audio, ch, from, to - from);
    return out;
}

} // namespace

class RenderColdStartTest : public ::testing::Test {
protected:
    void SetUp() override {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::userSettingsOptions());
        if (auto* s = props.getUserSettings()) {
            s->setValue("librarySidebarVisible", "1");
            s->setValue("aiPanelVisible", "0");
            s->setValue("minimapVisible", "1");
            s->setValue("bottomDockVisible", "0");
            s->setValue("timelineCountInBars", 0);
            s->saveIfNeeded();
        }
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(false);
        bundleDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("agentsynth_render_coldstart_" + juce::Uuid().toString() + ".agsproj");
        bundleDir.deleteRecursively();
        mc = std::make_unique<MainComponent>(std::make_unique<MinimalProviderCS>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getAudioEngine().prepareForHost(kRate, kBlock, 0, 2);
        mc->getGraphEditor().newPatch();
        mc->getGraphEditor().addModuleAtCanvasPosition("Poly MIDI", {200, 200}, {});
        ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    }
    void TearDown() override {
        mc.reset();
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(true);
        bundleDir.deleteRecursively();
    }

    // An Oscillator instrument track with glide on and one clip over beats 0..8 (two bars at 120 bpm, 4 s) of four
    // notes of different pitch, so each pass starts a long glide from where the last pass ended.
    synth::TrackId addGlideLead(double shift = 0.0) {
        auto& doc = mc->getTimelineDoc();
        mc->simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
        const auto track = doc.getTracks().back().id;
        const auto clip = doc.addClip(track, 0.0, 8.0 + shift, "Riff");
        const int pitches[] = {60, 67, 64, 72};
        for (int i = 0; i < 4; ++i) {
            synth::MidiNote note;
            note.startBeat = shift + 2.0 * i;
            note.lengthBeats = 2.0;
            note.pitch = pitches[i];
            EXPECT_TRUE(doc.addNote(clip, note).isValid());
        }
        auto& graph = mc->getAudioEngine().getGraph();
        for (auto* node : graph.getNodes())
            if (auto* osc = dynamic_cast<OscillatorModule*>(node->getProcessor())) {
                setParam(*osc, "glide", 400.0f);
                setParam(*osc, "randomPhase", 0.0f); // every note starts on the same phase
            }
        return track;
    }

    // One long sustained note across beats 1..8, so a render of beats 2..6 starts and ends on a loud signal.
    synth::TrackId addSustainedLead() {
        auto& doc = mc->getTimelineDoc();
        mc->simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
        const auto track = doc.getTracks().back().id;
        const auto clip = doc.addClip(track, 0.0, 8.0, "Hold");
        synth::MidiNote note;
        note.startBeat = 1.0; // after the first block, which a pre-roll that reaches beat 0 starts inside
        note.lengthBeats = 7.0;
        note.pitch = 60;
        EXPECT_TRUE(doc.addNote(clip, note).isValid());
        return track;
    }

    void muteSourceStrip(synth::TrackId track, bool muted) {
        const auto link = synth::resolveTrackChannelLink(mc->getAudioEngine().getGraph(), mc->getTimelineDoc(), track);
        ASSERT_TRUE(link.hasChannel);
        auto* node = mc->getAudioEngine().getGraph().getNodeForId(link.stripId);
        ASSERT_NE(node, nullptr);
        dynamic_cast<ChannelStripModule*>(node->getProcessor())->setMuted(muted);
    }

    static void setParam(juce::AudioProcessor& processor, const juce::String& id, float value) {
        for (auto* p : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
                if (ranged->getParameterID() == id)
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
    }

    void setLoop(double start, double end, bool on) { mc->getAudioEngine().getTransport().setLoop(start, end, on); }

    bool render(const std::vector<RenderSpan>& spans) {
        if (!MainComponentRenderToAudio::request(*mc, spans))
            return false;
        pumpUntilIdle();
        return MainComponentRenderToAudio::isIdleForTest(*mc);
    }
    void pumpUntilIdle() {
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    }

    // The master output of `passes` passes of the loop [0, 8] beats, as the transport plays it live: the loop wrap is
    // the transport's own, so voice state (a glide's last pitch, an LFO phase, a delay tail) carries into the next
    // pass.
    juce::AudioBuffer<float> playLooped(int passes) {
        auto& engine = mc->getAudioEngine();
        auto& transport = engine.getTransport();
        const auto before = transport.getDocumentState();
        const int samplesPerPass = (int)std::lround(4.0 * kRate);
        const int blocks = (passes * samplesPerPass + kBlock - 1) / kBlock;
        juce::AudioBuffer<float> out(2, blocks * kBlock);
        {
            synth::OfflineTransportDriver driver(engine, kRate, kBlock, 2);
            transport.stop();
            transport.setLoop(0.0, 8.0, true);
            transport.locateBeat(0.0);
            transport.play();
            double nextBeat = 0.0;
            double bpm = 120.0;
            int written = 0;
            driver.streamBlocks(
                blocks,
                [&](const juce::AudioBuffer<float>& block, const synth::BlockTimeInfo& info) {
                    for (int ch = 0; ch < 2; ++ch)
                        out.copyFrom(ch, written, block, ch, 0, block.getNumSamples());
                    written += block.getNumSamples();
                    nextBeat = info.nextStartPpq >= 0.0 ? info.nextStartPpq : info.endPpq;
                    bpm = info.bpm > 0.0 ? info.bpm : bpm;
                },
                [&] {
                    engine.getAudioClipStreamer().waitUntilPrimed(nextBeat, bpm, kRate, kBlock, 2000,
                                                                  &transport.getTempoMap());
                    return true;
                });
            transport.stop();
            transport.setLoop(before.loopStartBeat, before.loopEndBeat, before.loopEnabled);
            transport.locateBeat(0.0);
            driver.streamBlocks(1, {});
        }
        engine.prepareForHost(kRate, kBlock, 0, 2);
        return out;
    }

    // The master of beats 0..8 played once, not looped.
    juce::AudioBuffer<float> bounceMaster(double endBeat = 8.0) {
        synth::BounceOptions options;
        options.startBeat = 0.0;
        options.endBeat = endBeat;
        options.sampleRate = kRate;
        options.bitDepth = 32;
        const auto file = bundleDir.getSiblingFile(bundleDir.getFileName() + "_bounce.wav");
        const auto result = synth::BounceExporter::bounce(mc->getAudioEngine(), file, options);
        EXPECT_TRUE(result.ok) << result.message;
        EXPECT_EQ(result.streamDropouts, 0);
        auto wav = readTakeWav(file);
        file.deleteFile();
        return std::move(wav.audio);
    }

    // Renders `span`, with or without the pre-roll, and returns the project's looped master.
    juce::AudioBuffer<float> renderAndPlayLooped(synth::TrackId lead, bool freeze, bool preRoll) {
        synth::renderPreRollEnabledForTest() = preRoll;
        const bool ok = freeze ? doFreeze(lead) : render({{lead, 0.0, 8.0}});
        synth::renderPreRollEnabledForTest() = true;
        EXPECT_TRUE(ok);
        return playLooped(2);
    }
    bool doFreeze(synth::TrackId lead) {
        if (!MainComponentRenderToAudio::freezeTrack(*mc, lead))
            return false;
        pumpUntilIdle();
        return MainComponentRenderToAudio::isIdleForTest(*mc);
    }

    std::unique_ptr<MainComponent> mc;
    juce::File bundleDir;
};

// Regression test for FRO2876: a render started from a freshly prepared graph, so the first notes of the span had no
// previous pitch to glide from. Live looped playback glides in from the last note of the pass before it.
TEST_F(RenderColdStartTest, ARenderedLoopSoundsLikeTheWarmSecondPassOfLiveLoopedPlayback) {
    const auto lead = addGlideLead();
    setLoop(0.0, 8.0, true);

    const auto live = playLooped(2); // pass 1 is cold, pass 2 is what the loop sounds like from then on
    const int pass = (int)std::lround(4.0 * kRate);
    const int edge = (int)std::lround(0.005 * kRate); // the clip-edge fades are not what the render must null against
    ASSERT_GE(live.getNumSamples(), 2 * pass);
    ASSERT_GT(peakBetween(live, pass, pass), 0.05f) << "the glide patch is audible, so a null means something";

    // Before: the render as it was, with no pre-roll. Then undone, and rendered again as it is now.
    const auto before = renderAndPlayLooped(lead, false, false);
    const double beforeDb = residualDbBetween(live, pass + edge, before, edge, pass - 2 * edge);
    mc->simulateUndoClick();
    const auto after = renderAndPlayLooped(lead, false, true);
    const double afterDb = residualDbBetween(live, pass + edge, after, edge, pass - 2 * edge);
    std::printf("[ COLD START ] live warm pass peak %.4f, render residual before %.2f dBFS, after %.2f dBFS\n",
                (double)peakBetween(live, pass, pass), beforeDb, afterDb);
    RecordProperty("residual_before_dbfs", std::to_string(beforeDb));
    RecordProperty("residual_after_dbfs", std::to_string(afterDb));

    writeEvidence("live-reference.wav", live);
    writeEvidence("glide-before.wav", before);
    writeEvidence("glide-after.wav", after);
    if (const char* dir = std::getenv("AGENTSYNTH_EVIDENCE_DIR")) {
        const auto project = juce::File(dir).getChildFile("render-glide.agsproj");
        project.deleteRecursively();
        mc->saveProjectForTest(project); // the glide patch with its rendered track, to open and listen to
    }
    EXPECT_GT(beforeDb, -60.0) << "positive control: a render with no pre-roll starts cold, so the guard can fail";
    EXPECT_LT(afterDb, -60.0);
}

TEST_F(RenderColdStartTest, AFrozenLoopSoundsLikeTheWarmSecondPassOfLiveLoopedPlayback) {
    const auto lead = addGlideLead();
    setLoop(0.0, 8.0, true);
    const auto live = playLooped(2);
    const int pass = (int)std::lround(4.0 * kRate);
    const int edge = (int)std::lround(0.005 * kRate);
    ASSERT_GT(peakBetween(live, pass, pass), 0.05f);

    const auto before = renderAndPlayLooped(lead, true, false);
    const double beforeDb = residualDbBetween(live, pass + edge, before, edge, pass - 2 * edge);
    mc->simulateUndoClick();
    const auto after = renderAndPlayLooped(lead, true, true);
    const double afterDb = residualDbBetween(live, pass + edge, after, edge, pass - 2 * edge);
    std::printf("[ FREEZE COLD START ] freeze residual before %.2f dBFS, after %.2f dBFS\n", beforeDb, afterDb);
    RecordProperty("residual_before_dbfs", std::to_string(beforeDb));
    RecordProperty("residual_after_dbfs", std::to_string(afterDb));
    EXPECT_GT(beforeDb, -60.0) << "positive control";
    EXPECT_LT(afterDb, -60.0);
}

// A range that starts after the first bar plays the bars before it first, so its first note glides from the note
// before it instead of starting where the glide has no previous pitch.
TEST_F(RenderColdStartTest, ARenderOfLaterBarsSoundsLikePlaybackThroughThem) {
    const auto lead = addGlideLead(1.0);
    const auto live = bounceMaster(9.0);
    const int from = (int)std::lround(2.5 * kRate); // beat 5
    // The range starts mid-block in the playback it is compared with, and a note's first block is not sample-identical
    // across block alignments, so the first 20 ms (and the clip-edge fade) are left out; the glide it tests lasts 400
    // ms.
    const int onset = (int)std::lround(0.02 * kRate);
    const int count = (int)std::lround(1.5 * kRate); // up to beat 8, clear of the clip end
    ASSERT_GT(peakBetween(live, from, count), 0.05f);

    synth::renderPreRollEnabledForTest() = false;
    ASSERT_TRUE(render({{lead, 5.0, 9.0}}));
    synth::renderPreRollEnabledForTest() = true;
    const auto before = bounceMaster(9.0);
    const double beforeDb = residualDbBetween(live, from + onset, before, from + onset, count - onset);
    mc->simulateUndoClick();
    ASSERT_TRUE(render({{lead, 5.0, 9.0}}));
    const auto after = bounceMaster(9.0);
    const double afterDb = residualDbBetween(live, from + onset, after, from + onset, count - onset);
    std::printf("[ PRECEDING BARS ] render of beats 4..8 residual before %.2f dBFS, after %.2f dBFS\n", beforeDb,
                afterDb);
    RecordProperty("residual_before_dbfs", std::to_string(beforeDb));
    RecordProperty("residual_after_dbfs", std::to_string(afterDb));
    EXPECT_GT(beforeDb, -60.0) << "positive control";
    EXPECT_LT(afterDb, -60.0);
}

// A render cut out of a held note ends on a loud signal; played, that is a step from the signal to silence at the
// clip's end (heard at every loop wrap). The edge fades make it a short ramp.
TEST_F(RenderColdStartTest, TheRenderedClipsEdgesDoNotClickWhereASoundingSignalIsCut) {
    const auto lead = addSustainedLead();
    const auto source = lead;
    const int atStart = (int)std::lround(1.0 * kRate); // beat 2
    const int atEnd = (int)std::lround(3.0 * kRate);   // beat 6
    const int around = (int)std::lround(0.01 * kRate);

    const auto measure = [&](bool fades) {
        struct Steps {
            float start, end, steady;
            juce::AudioBuffer<float> audio;
        } steps{};
        synth::renderEdgeFadesEnabledForTest() = fades;
        synth::clipEdgeRampsEnabledForTest() = fades; // "before" has neither
        EXPECT_TRUE(render({{lead, 2.0, 6.0}}));
        synth::renderEdgeFadesEnabledForTest() = true;
        // Only the rendered clip is heard, so nothing else sits at its edges.
        muteSourceStrip(source, true);
        steps.audio = bounceMaster();
        synth::clipEdgeRampsEnabledForTest() = true;
        steps.start = largestStep(steps.audio, atStart - around, 2 * around);
        steps.end = largestStep(steps.audio, atEnd - around, 2 * around);
        steps.steady = largestStep(steps.audio, atStart + 2 * around, atEnd - atStart - 4 * around);
        return steps;
    };
    const auto before = measure(false);
    mc->simulateUndoClick();
    muteSourceStrip(source, false);
    const auto after = measure(true);
    const float limit = 4.0f * after.steady; // the same bound ModuleClickAuditTests holds an edge to
    std::printf(
        "[ CLIP EDGES ] steady step %.4f; before: start %.4f end %.4f; after: start %.4f end %.4f (limit %.4f)\n",
        (double)after.steady, (double)before.start, (double)before.end, (double)after.start, (double)after.end,
        (double)limit);
    RecordProperty("end_step_before", std::to_string(before.end));
    RecordProperty("end_step_after", std::to_string(after.end));
    writeEvidence("edge-before.wav", clipTwice(before.audio, atStart, atEnd));
    writeEvidence("edge-after.wav", clipTwice(after.audio, atStart, atEnd));

    ASSERT_GT(after.steady, 0.001f);
    EXPECT_GT(before.end, limit) << "positive control: the cut was a click";
    EXPECT_LT(after.start, limit);
    EXPECT_LT(after.end, limit);

    const auto& track = mc->getTimelineDoc().getTracks()[1];
    ASSERT_EQ(track.clips.size(), 1u);
    EXPECT_GT(track.clips[0].fadeOutBeats, 0.0) << "the clip that ends on a sounding signal fades out";
}

// The same cut made by hand. A rendered clip with its stored fades cleared is trimmed
// inside the held note, then split: the export ramps the two trimmed edges, leaves the seam alone, and freezing the
// track changes nothing.
TEST_F(RenderColdStartTest, ATrimmedAndSplitAudioClipsEdgesDoNotClick) {
    const auto lead = addSustainedLead();
    ASSERT_TRUE(render({{lead, 2.0, 6.0}}));
    muteSourceStrip(lead, true);
    auto& doc = mc->getTimelineDoc();
    const auto audioTrack = doc.getTracks()[1].id;
    const auto clip = doc.getTracks()[1].clips[0].id;
    ASSERT_TRUE(doc.setClipFades(clip, 0.0, 0.0));
    ASSERT_TRUE(doc.trimClipStart(clip, 3.0, 0.5));
    ASSERT_TRUE(doc.trimClipEnd(clip, 5.0));
    const int atStart = (int)std::lround(1.5 * kRate); // beat 3
    const int atEnd = (int)std::lround(2.5 * kRate);   // beat 5
    const int around = (int)std::lround(0.01 * kRate);

    synth::clipEdgeRampsEnabledForTest().store(false);
    const auto before = bounceMaster();
    synth::clipEdgeRampsEnabledForTest().store(true);
    const auto after = bounceMaster();
    const float steady = largestStep(after, atStart + 2 * around, atEnd - atStart - 4 * around);
    const float limit = 4.0f * steady;
    const float startBefore = largestStep(before, atStart - around, 2 * around);
    const float endBefore = largestStep(before, atEnd - around, 2 * around);
    const float startAfter = largestStep(after, atStart - around, 2 * around);
    const float endAfter = largestStep(after, atEnd - around, 2 * around);
    std::printf("[ TRIMMED RENDER ] steady %.4f; before: start %.4f end %.4f; after: start %.4f end %.4f\n",
                (double)steady, (double)startBefore, (double)endBefore, (double)startAfter, (double)endAfter);
    ASSERT_GT(steady, 0.001f);
    EXPECT_GT(std::max(startBefore, endBefore), limit) << "positive control: the cut was a click";
    EXPECT_LT(startAfter, limit);
    EXPECT_LT(endAfter, limit);

    ASSERT_TRUE(doc.splitClipAtTempo(clip, 1.0, 0.5).second.isValid());
    const auto split = bounceMaster();
    EXPECT_LT(residualDbBetween(after, 0, split, 0, after.getNumSamples()), -90.0) << "the seam must not ramp";

    ASSERT_TRUE(doFreeze(audioTrack));
    const auto frozen = bounceMaster();
    EXPECT_LT(residualDbBetween(split, 0, frozen, 0, split.getNumSamples()), -60.0) << "freeze plays the same ramps";
}

// A clip that cuts into its file at both ends already ramps when it plays, and the render holds that ramp: the
// rendered clip must not ramp a second time (bug-classes/block-padded-render.md).
TEST_F(RenderColdStartTest, ARenderOfATrimmedAudioClipDoesNotFadeItsEdgesTwice) {
    ASSERT_TRUE(sampler_test::writeWav(
        bundleDir.getChildFile("Audio/tone.wav"), (int)(4.0 * kRate), 2, kRate, [](int, int frame) {
            return 0.4f * (float)std::cos(2.0 * juce::MathConstants<double>::pi * 220.0 * frame / kRate);
        }));
    auto& doc = mc->getTimelineDoc();
    mc->simulateAddAudioTrackClick();
    const auto track = doc.getTracks().back().id;
    const auto clip = doc.addClip(track, 2.0, 4.0, "Cut");
    ASSERT_TRUE(doc.setClipAsset(clip, "Audio/tone.wav", 0.5));
    const auto source = bounceMaster();

    ASSERT_TRUE(render({{track, 2.0, 6.0}}));
    const auto rendered = bounceMaster();

    const int from = (int)std::lround(1.0 * kRate); // beat 2
    const int count = (int)std::lround(2.0 * kRate);
    const int edge = (int)std::lround(0.02 * kRate);
    ASSERT_GT(peakBetween(source, from, count), 0.05f);
    const double middle = residualDbBetween(source, from + edge, rendered, from + edge, count - 2 * edge);
    const double start = residualDbBetween(source, from, rendered, from, edge);
    const double end = residualDbBetween(source, from + count - edge, rendered, from + count - edge, edge);
    std::printf("[ DOUBLE FADE ] residual start %.2f, middle %.2f, end %.2f dBFS\n", start, middle, end);
    EXPECT_LT(middle, -60.0) << "positive control";
    EXPECT_LT(start, -60.0);
    EXPECT_LT(end, -60.0);
}

// A range that cuts through the middle of a clip is a cut the source never had: the new clip fades both edges.
TEST_F(RenderColdStartTest, ARangeThatCutsAnAudioClipStillFadesTheNewClipsEdges) {
    ASSERT_TRUE(sampler_test::writeWav(
        bundleDir.getChildFile("Audio/tone.wav"), (int)(4.0 * kRate), 2, kRate, [](int, int frame) {
            return 0.4f * (float)std::cos(2.0 * juce::MathConstants<double>::pi * 220.0 * frame / kRate);
        }));
    auto& doc = mc->getTimelineDoc();
    mc->simulateAddAudioTrackClick();
    const auto track = doc.getTracks().back().id;
    const auto clip = doc.addClip(track, 2.0, 4.0, "Cut");
    ASSERT_TRUE(doc.setClipAsset(clip, "Audio/tone.wav", 0.5));

    ASSERT_TRUE(render({{track, 2.5, 5.5}}));

    const auto& made = doc.getTracks().back().clips;
    ASSERT_EQ(made.size(), 1u);
    EXPECT_GT(made[0].fadeInBeats, 0.0);
    EXPECT_GT(made[0].fadeOutBeats, 0.0);
}
