// Module-level tests for the mixer's Channel Strip and Master nodes (docs/mixer/mixer.md#node-types).
//
//   • pan law        -- balance law, unity at centre, for both Mono and Stereo strips
//   • gain           -- dB fader, the -60 dB floor is silence
//   • bypass / mute  -- the root CLAUDE.md two-branch contract: bypass is dry (no gain/pan, a mono
//                        strip still feeds both legs), mute clears
//   • shape          -- fixed once written or once live; a later width change is refused
//   • ports          -- kRightBase split-block jack map, Dual I/O on both sides (ships split)
//   • Master         -- Direct summed into Mix BEFORE the fader; bypass is a unity sum that keeps
//                        Direct; mute clears
//
// Solo gating (the render-time gate both modules read off the playhead) lives in
// MixerSoloTests.cpp.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/PeakMeterLatch.h"
#include "Mixer/StereoPanMode.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/CompressorModule.h"
#include "Modules/MasterModule.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 64;
constexpr int kRight = ChannelStripModule::kRightBase;

void setParam(juce::AudioProcessor& processor, const juce::String& id, float value) {
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (ranged->getParameterID() == id) {
                ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
                return;
            }
    FAIL() << "no parameter " << id;
}

// A strip-sized buffer with a constant on the left input and (optionally) the right input, junk on
// the reserved channels so the hygiene clear is exercised on every test.
juce::AudioBuffer<float> stripInput(float left, float right, int numSamples = kBlockSize) {
    juce::AudioBuffer<float> buffer(ChannelStripModule::kNumOutputs, numSamples);
    buffer.clear();
    for (int i = 0; i < numSamples; ++i) {
        buffer.setSample(0, i, left);
        buffer.setSample(kRight, i, right);
        for (int ch = 1; ch < kRight; ++ch)
            buffer.setSample(ch, i, 9.0f);
    }
    return buffer;
}

// Processes enough blocks for any gain/pan ramp to settle, then one more into `buffer`.
void settleAndProcess(juce::AudioProcessor& processor, juce::AudioBuffer<float>& buffer) {
    juce::MidiBuffer midi;
    for (int i = 0; i < 40; ++i) { // 40 * 64 samples > the 20 ms ramp at 48 kHz
        auto scratch = buffer;
        processor.processBlock(scratch, midi);
    }
    // The meter latch keeps the MAX peak since a reader's last read, deliberately --
    // that's the whole point (a real over during the ramp above must not be lost). Drain every
    // reader here so a caller's own takeMeterPeak() after this function sees only the ONE real
    // block below, not history from the warm-up ramp.
    if (auto* strip = dynamic_cast<ChannelStripModule*>(&processor)) {
        strip->takeMeterPeak(synth::MeterReader::Mixer, 0);
        strip->takeMeterPeak(synth::MeterReader::Mixer, 1);
        strip->takeMeterPeak(synth::MeterReader::TrackHeader, 0);
        strip->takeMeterPeak(synth::MeterReader::TrackHeader, 1);
    } else if (auto* master = dynamic_cast<MasterModule*>(&processor)) {
        master->takeMeterPeak(synth::MeterReader::Mixer, 0);
        master->takeMeterPeak(synth::MeterReader::Mixer, 1);
        master->takeMeterPeak(synth::MeterReader::TrackHeader, 0);
        master->takeMeterPeak(synth::MeterReader::TrackHeader, 1);
    }
    processor.processBlock(buffer, midi);
}

void expectChannel(const juce::AudioBuffer<float>& buffer, int ch, float expected, const char* what) {
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        ASSERT_NEAR(buffer.getSample(ch, i), expected, 1.0e-5f) << what << " (ch " << ch << ", sample " << i << ")";
}

juce::AudioBuffer<float> masterInput(float mixL, float mixR, float directL, float directR) {
    juce::AudioBuffer<float> buffer(MasterModule::kNumInputs, kBlockSize);
    for (int i = 0; i < kBlockSize; ++i) {
        buffer.setSample(MasterModule::kMixLeft, i, mixL);
        buffer.setSample(MasterModule::kMixRight, i, mixR);
        buffer.setSample(MasterModule::kDirectLeft, i, directL);
        buffer.setSample(MasterModule::kDirectRight, i, directR);
    }
    return buffer;
}

} // namespace

// ============================================================================
// Pan law + gain
// ============================================================================

TEST(ChannelStripTest, StereoCentrePanIsUnityOnBothLegs) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    auto buffer = stripInput(0.5f, -0.25f);
    settleAndProcess(strip, buffer);
    expectChannel(buffer, 0, 0.5f, "left leg at centre pan");
    expectChannel(buffer, kRight, -0.25f, "right leg at centre pan");
}

TEST(ChannelStripTest, MonoCentrePanFeedsBothLegsAtUnity) {
    ChannelStripModule strip;
    ASSERT_TRUE(strip.setShape(ChannelStripModule::Shape::Mono));
    strip.prepareToPlay(kSampleRate, kBlockSize);
    auto buffer = stripInput(0.5f, 0.0f);
    settleAndProcess(strip, buffer);
    expectChannel(buffer, 0, 0.5f, "mono strip, left leg");
    expectChannel(buffer, kRight, 0.5f, "mono strip, right leg carries the same input");
}

TEST(ChannelStripTest, PanIsABalanceLawThatOnlyAttenuatesTheFarLeg) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Balance); // Whole, the default, is StereoPanModeTests.cpp
    strip.prepareToPlay(kSampleRate, kBlockSize);

    setParam(strip, "pan", -1.0f);
    auto hardLeft = stripInput(0.5f, 0.5f);
    settleAndProcess(strip, hardLeft);
    expectChannel(hardLeft, 0, 0.5f, "hard left keeps the left leg at unity");
    expectChannel(hardLeft, kRight, 0.0f, "hard left silences the right leg");

    setParam(strip, "pan", 0.5f);
    auto halfRight = stripInput(0.5f, 0.5f);
    settleAndProcess(strip, halfRight);
    expectChannel(halfRight, 0, 0.25f, "half right halves the left leg");
    expectChannel(halfRight, kRight, 0.5f, "half right keeps the right leg at unity");
}

TEST(ChannelStripTest, GainIsInDecibelsAndTheFloorIsSilence) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);

    setParam(strip, "gain", 6.0f);
    auto boosted = stripInput(0.25f, 0.25f);
    settleAndProcess(strip, boosted);
    const float plus6 = juce::Decibels::decibelsToGain(6.0f);
    expectChannel(boosted, 0, 0.25f * plus6, "+6 dB");
    expectChannel(boosted, kRight, 0.25f * plus6, "+6 dB");

    setParam(strip, "gain", ChannelStripModule::kMinGainDb);
    auto floored = stripInput(0.25f, 0.25f);
    settleAndProcess(strip, floored);
    expectChannel(floored, 0, 0.0f, "the fader floor is silence, not -60 dB");
    expectChannel(floored, kRight, 0.0f, "the fader floor is silence, not -60 dB");
}

TEST(ChannelStripTest, ReservedChannelsAreClearedEveryBlock) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    auto buffer = stripInput(0.5f, 0.5f); // junk on ch1..3
    settleAndProcess(strip, buffer);
    for (int ch = 1; ch < kRight; ++ch)
        expectChannel(buffer, ch, 0.0f, "reserved channel");
}

// ============================================================================
// Bypass / mute — two separate branches
// ============================================================================

TEST(ChannelStripTest, BypassIsDryIgnoringGainAndPan) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    setParam(strip, "gain", -20.0f);
    setParam(strip, "pan", -1.0f);
    strip.setBypassed(true);

    auto buffer = stripInput(0.5f, -0.25f);
    settleAndProcess(strip, buffer);
    expectChannel(buffer, 0, 0.5f, "bypassed: left untouched");
    expectChannel(buffer, kRight, -0.25f, "bypassed: right untouched");
}

TEST(ChannelStripTest, BypassedMonoStripStillFeedsBothLegs) {
    ChannelStripModule strip;
    ASSERT_TRUE(strip.setShape(ChannelStripModule::Shape::Mono));
    strip.prepareToPlay(kSampleRate, kBlockSize);
    strip.setBypassed(true);

    auto buffer = stripInput(0.5f, 7.0f); // junk on the hidden right INPUT
    settleAndProcess(strip, buffer);
    expectChannel(buffer, 0, 0.5f, "bypassed mono strip, left");
    expectChannel(buffer, kRight, 0.5f, "bypassed mono strip, right is the input, not the hidden jack's junk");
}

TEST(ChannelStripTest, MuteClears) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    strip.setMuted(true);

    auto buffer = stripInput(0.5f, 0.5f);
    settleAndProcess(strip, buffer);
    expectChannel(buffer, 0, 0.0f, "muted");
    expectChannel(buffer, kRight, 0.0f, "muted");
    EXPECT_EQ(strip.takeMeterPeak(synth::MeterReader::Mixer, 0), 0.0f);
}

TEST(ChannelStripTest, MeterReportsTheLastBlocksPostFaderPeakPerReader) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Balance); // a hard pan that keeps one leg only
    strip.prepareToPlay(kSampleRate, kBlockSize);
    setParam(strip, "pan", 1.0f);
    auto buffer = stripInput(0.5f, -0.75f);
    settleAndProcess(strip, buffer);
    EXPECT_NEAR(strip.takeMeterPeak(synth::MeterReader::Mixer, 0), 0.0f, 1.0e-6f) << "hard right silences the left leg";
    EXPECT_NEAR(strip.takeMeterPeak(synth::MeterReader::Mixer, 1), 0.75f, 1.0e-6f);
    // Consuming (read-and-reset) but ONLY of the reader's own slot -- the Mixer reader's
    // second read (with no new block in between) sees 0, silence, exactly as a real per-block
    // store would once the peak is gone; the TrackHeader reader, which has never read yet, still
    // sees the full peak the Mixer reader already consumed.
    EXPECT_NEAR(strip.takeMeterPeak(synth::MeterReader::Mixer, 1), 0.0f, 1.0e-6f)
        << "a reader's own second read, with no new block, sees the slot it just reset";
    EXPECT_NEAR(strip.takeMeterPeak(synth::MeterReader::TrackHeader, 1), 0.75f, 1.0e-6f)
        << "a DIFFERENT reader that hasn't read yet still sees the same latched peak";
}

TEST(ChannelStripTest, MeterMissedOversRegressionAHotBlockBetweenTwoQuietBlocksIsStillReported) {
    // The bug the latch replaces. The old scheme stored exactly one float per leg,
    // overwritten every block -- a hot block sandwiched between two quiet ones was silently gone
    // by the time a 10 Hz UI poll got around to reading it.
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    juce::MidiBuffer midi;

    auto quiet1 = stripInput(0.01f, 0.01f);
    settleAndProcess(strip, quiet1);
    strip.takeMeterPeak(synth::MeterReader::Mixer, 0); // drain the settling blocks
    strip.takeMeterPeak(synth::MeterReader::Mixer, 1);

    auto hot = stripInput(0.9f, 0.9f);
    strip.processBlock(hot, midi);
    auto quiet2 = stripInput(0.01f, 0.01f);
    strip.processBlock(quiet2, midi);

    EXPECT_NEAR(strip.takeMeterPeak(synth::MeterReader::Mixer, 0), 0.9f, 1.0e-2f)
        << "the hot block's peak must still be reported at the NEXT read, not overwritten by the "
           "quiet block that followed it";
}

// ============================================================================
// Shape: fixed at creation
// ============================================================================

TEST(ChannelStripTest, ShapeIsFixedOnceWritten) {
    ChannelStripModule strip;
    EXPECT_EQ(strip.getShape(), ChannelStripModule::Shape::Stereo) << "default";
    ASSERT_TRUE(strip.setShape(ChannelStripModule::Shape::Mono));
    EXPECT_FALSE(strip.setShape(ChannelStripModule::Shape::Stereo)) << "a later width change is refused";
    EXPECT_EQ(strip.getShape(), ChannelStripModule::Shape::Mono);
    EXPECT_TRUE(strip.setShape(ChannelStripModule::Shape::Mono)) << "re-asserting the same shape is fine";

    // The trusted extra-state path obeys the same lock.
    auto* state = new juce::DynamicObject();
    state->setProperty("shape", "stereo");
    strip.setExtraState(juce::var(state));
    EXPECT_EQ(strip.getShape(), ChannelStripModule::Shape::Mono);
}

TEST(ChannelStripTest, ShapeLocksOnceTheStripIsLive) {
    ChannelStripModule strip; // never explicitly shaped: defaults to Stereo
    strip.prepareToPlay(kSampleRate, kBlockSize);
    EXPECT_FALSE(strip.setShape(ChannelStripModule::Shape::Mono)) << "a live strip is never widened or narrowed";
    EXPECT_EQ(strip.getShape(), ChannelStripModule::Shape::Stereo);
}

TEST(ChannelStripTest, ExtraStateRoundTripsShapeAndSolo) {
    ChannelStripModule original;
    ASSERT_TRUE(original.setShape(ChannelStripModule::Shape::Mono));
    original.setSoloed(true);

    ChannelStripModule restored;
    restored.setExtraState(original.getExtraState());
    EXPECT_EQ(restored.getShape(), ChannelStripModule::Shape::Mono);
    EXPECT_TRUE(restored.isSoloed());
    EXPECT_EQ(restored.getParameters().size(), original.getParameters().size()) << "solo must never become a parameter";
}

// The strip's own user-given name -- empty (unset) is the default, and it round-trips through
// getExtraState()/setExtraState() exactly like shape/solo above, so it survives save/load and
// presets (see docs/mixer/panel.md).
TEST(ChannelStripTest, StripNameIsUnsetByDefault) {
    ChannelStripModule strip;
    EXPECT_TRUE(strip.getStripName().isEmpty());
}

TEST(ChannelStripTest, ExtraStateRoundTripsStripName) {
    ChannelStripModule original;
    original.setStripName("Lead Vox");

    ChannelStripModule restored;
    restored.setExtraState(original.getExtraState());
    EXPECT_EQ(restored.getStripName(), "Lead Vox");
}

TEST(ChannelStripTest, ExtraStateWithNoNamePropertyLeavesTheNameUnset) {
    // A patch saved before strips had names (or any state object with no "name" key) must not throw
    // -- setExtraState only ever WRITES the field when the property is present (same
    // hasProperty()-gated pattern as every other extra-state key on this class).
    ChannelStripModule strip;
    auto* state = new juce::DynamicObject();
    state->setProperty("shape", "mono");
    strip.setExtraState(juce::var(state));
    EXPECT_TRUE(strip.getStripName().isEmpty());
}

// ============================================================================
// Ports
// ============================================================================

TEST(ChannelStripTest, JackMapFollowsTheShapeWithTheRightLegOnKRightBase) {
    ChannelStripModule stereo;
    EXPECT_TRUE(stereo.hasDualIOParameter()) << "declared: the toggle collapses both sides";
    EXPECT_TRUE(stereo.isDualIO()) << "ships split, so a project saved before the toggle opens unchanged";
    EXPECT_EQ(stereo.rightAudioLegChannel(), kRight);
    EXPECT_EQ(stereo.getVisibleInputPortCount(), 2);
    EXPECT_EQ(stereo.getVisibleOutputPortCount(), 2);
    EXPECT_EQ(stereo.mapInputChannel(kRight).visibleJackIndex, 1);
    EXPECT_TRUE(stereo.mapInputChannel(kRight).isPolyGroupHead);
    EXPECT_FALSE(stereo.mapInputChannel(1).isPolyGroupHead) << "ch1 is reserved, never a jack";
    EXPECT_EQ(stereo.getJackTargets(1, /*isInput=*/true).front().rawHeadChannel, kRight);
    EXPECT_EQ(stereo.getJackTargets(1, /*isInput=*/false).front().rawHeadChannel, kRight);

    ChannelStripModule mono;
    ASSERT_TRUE(mono.setShape(ChannelStripModule::Shape::Mono));
    EXPECT_EQ(mono.getVisibleInputPortCount(), 1);
    EXPECT_EQ(mono.getVisibleOutputPortCount(), 2) << "the output is stereo in every shape";
    EXPECT_FALSE(mono.mapInputChannel(kRight).isPolyGroupHead) << "a mono strip has no right input jack";
    EXPECT_EQ(mono.getJackTargets(1, /*isInput=*/false).front().rawHeadChannel, kRight);
}

TEST(ChannelStripTest, CollapsedStereoStripShowsOneAudioJackOwningBothLegs) {
    ChannelStripModule strip;
    setParam(strip, "dualIO", 0.0f);
    ASSERT_FALSE(strip.isDualIO());
    EXPECT_EQ(strip.getVisibleInputPortCount(), 1);
    EXPECT_EQ(strip.getInputPortLabel(0), "Audio");

    const auto targets = strip.getJackTargets(0, /*isInput=*/true);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0].rawHeadChannel, 0);
    EXPECT_EQ(targets[0].voiceSpan, 2);
    EXPECT_EQ(targets[0].rawStride, kRight) << "the second leg sits on kRightBase, not on ch1";
    EXPECT_EQ(strip.mapInputChannel(kRight).visibleJackIndex, 0);
    EXPECT_FALSE(strip.mapInputChannel(kRight).isPolyGroupHead) << "kRightBase is a follower of the one jack";
    EXPECT_FALSE(strip.mapInputChannel(1).isPolyGroupHead) << "ch1 stays reserved";

    // Back to split: the original two jacks.
    setParam(strip, "dualIO", 1.0f);
    EXPECT_EQ(strip.getVisibleInputPortCount(), 2);
    EXPECT_EQ(strip.getInputPortLabel(0), "Left");
    EXPECT_EQ(strip.getInputPortLabel(1), "Right");
}

// Bug kind: jack-raw-mismatch. Collapsing the output may only change which visible jack a raw channel
// shows on; ch0 and kRightBase stay the two legs, and each send keeps its own raw pair.
TEST(ChannelStripTest, CollapsedMainOutputIsOneAudioJackOwningBothLegsAndSendsMoveUpOne) {
    ChannelStripModule strip;
    strip.setSendActive(0, true);
    strip.setSendActive(2, true);
    ASSERT_EQ(strip.getVisibleOutputPortCount(), 6);
    EXPECT_EQ(strip.getOutputPortLabel(0), "Left");
    EXPECT_EQ(strip.getOutputPortLabel(1), "Right");
    EXPECT_EQ(strip.getOutputPortLabel(2), "Send 1 L");

    setParam(strip, "dualIO", 0.0f);
    ASSERT_EQ(strip.getVisibleOutputPortCount(), 5) << "one Audio jack plus two send pairs";
    EXPECT_EQ(strip.getOutputPortLabel(0), "Audio");
    EXPECT_EQ(strip.getOutputPortLabel(1), "Send 1 L");
    EXPECT_EQ(strip.getOutputPortLabel(2), "Send 1 R");
    EXPECT_EQ(strip.getOutputPortLabel(3), "Send 3 L");
    EXPECT_EQ(strip.getOutputPortLabel(4), "Send 3 R");

    const auto targets = strip.getJackTargets(0, /*isInput=*/false);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0].rawHeadChannel, 0);
    EXPECT_EQ(targets[0].voiceSpan, 2);
    EXPECT_EQ(targets[0].rawStride, kRight) << "the second leg sits on kRightBase, not on ch1";
    EXPECT_EQ(strip.mapOutputChannel(kRight).visibleJackIndex, 0);
    EXPECT_FALSE(strip.mapOutputChannel(kRight).isPolyGroupHead) << "kRightBase follows the one jack";
    EXPECT_FALSE(strip.mapOutputChannel(1).isPolyGroupHead) << "ch1 stays reserved";

    // Sends keep their raw channels; only the visible index moves.
    EXPECT_EQ(strip.mapOutputChannel(ChannelStripModule::sendLeftChannel(0)).visibleJackIndex, 1);
    EXPECT_EQ(strip.mapOutputChannel(ChannelStripModule::sendRightChannel(0)).visibleJackIndex, 2);
    EXPECT_EQ(strip.mapOutputChannel(ChannelStripModule::sendLeftChannel(2)).visibleJackIndex, 3);
    EXPECT_EQ(strip.getJackTargets(3, /*isInput=*/false).front().rawHeadChannel,
              ChannelStripModule::sendLeftChannel(2));

    setParam(strip, "dualIO", 1.0f);
    ASSERT_EQ(strip.getVisibleOutputPortCount(), 6);
    EXPECT_EQ(strip.getOutputPortLabel(1), "Right");
    EXPECT_EQ(strip.mapOutputChannel(kRight).visibleJackIndex, 1);
    EXPECT_TRUE(strip.mapOutputChannel(kRight).isPolyGroupHead);
    EXPECT_EQ(strip.mapOutputChannel(ChannelStripModule::sendLeftChannel(2)).visibleJackIndex, 4);
}

TEST(ChannelStripTest, AMonoShapedStripCollapsesItsStereoOutputToo) {
    ChannelStripModule mono;
    ASSERT_TRUE(mono.setShape(ChannelStripModule::Shape::Mono));
    setParam(mono, "dualIO", 0.0f);
    EXPECT_EQ(mono.getVisibleInputPortCount(), 1);
    EXPECT_EQ(mono.getInputPortLabel(0), "In");
    EXPECT_EQ(mono.getVisibleOutputPortCount(), 1);
    EXPECT_EQ(mono.getOutputPortLabel(0), "Audio");
    const auto targets = mono.getJackTargets(0, /*isInput=*/false);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0].voiceSpan, 2);
    EXPECT_EQ(targets[0].rawStride, kRight);

    setParam(mono, "dualIO", 1.0f);
    EXPECT_EQ(mono.getVisibleOutputPortCount(), 2);
    EXPECT_EQ(mono.getOutputPortLabel(0), "Left");
    EXPECT_EQ(mono.getOutputPortLabel(1), "Right");
}

TEST(ChannelStripTest, AMonoStripHasOneInputJackWhateverTheToggleSays) {
    for (const float dual : {0.0f, 1.0f}) {
        ChannelStripModule mono;
        ASSERT_TRUE(mono.setShape(ChannelStripModule::Shape::Mono));
        setParam(mono, "dualIO", dual);
        EXPECT_EQ(mono.getVisibleInputPortCount(), 1) << "dual=" << dual;
        EXPECT_EQ(mono.getInputPortLabel(0), "In") << "dual=" << dual;
        const auto targets = mono.getJackTargets(0, /*isInput=*/true);
        ASSERT_EQ(targets.size(), 1u);
        EXPECT_EQ(targets[0].voiceSpan, 1) << "dual=" << dual;
        EXPECT_FALSE(mono.mapInputChannel(kRight).isPolyGroupHead) << "dual=" << dual;
    }
}

TEST(ChannelStripTest, ASavedStripWithoutTheDualIOParamLoadsSplitWithItsCablesIntact) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    auto compressor = graph.addNode(synth::AIStateMapper::createModule("Compressor"));
    auto strip = graph.addNode(synth::AIStateMapper::createModule("Channel Strip"));
    ASSERT_TRUE(compressor != nullptr && strip != nullptr);
    ASSERT_TRUE(graph.addConnection({{compressor->nodeID, 0}, {strip->nodeID, 0}}));
    ASSERT_TRUE(graph.addConnection({{compressor->nodeID, 1}, {strip->nodeID, kRight}}));

    auto json = synth::AIStateMapper::graphToJSON(graph);
    int stripped = 0;
    if (auto* nodes = json.getProperty("nodes", {}).getArray())
        for (auto& node : *nodes)
            if (node.getProperty("type", {}).toString() == "Channel Strip")
                if (auto* params = node.getProperty("params", {}).getDynamicObject()) {
                    params->removeProperty("dualIO"); // a project saved before the toggle existed
                    ++stripped;
                }
    ASSERT_EQ(stripped, 1);

    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true));
    ChannelStripModule* loaded = nullptr;
    juce::AudioProcessorGraph::NodeID loadedId, compressorId;
    for (auto* node : graph.getNodes()) {
        if (auto* s = dynamic_cast<ChannelStripModule*>(node->getProcessor())) {
            loaded = s;
            loadedId = node->nodeID;
        } else if (dynamic_cast<CompressorModule*>(node->getProcessor()) != nullptr) {
            compressorId = node->nodeID;
        }
    }
    ASSERT_NE(loaded, nullptr);
    EXPECT_TRUE(loaded->isDualIO()) << "a strip saved without the param keeps its two input jacks";
    EXPECT_EQ(loaded->getVisibleInputPortCount(), 2);
    EXPECT_TRUE(graph.isConnected({{compressorId, 0}, {loadedId, 0}}));
    EXPECT_TRUE(graph.isConnected({{compressorId, 1}, {loadedId, kRight}}));
}

// ============================================================================
// Master
// ============================================================================

TEST(MasterModuleTest, DirectIsSummedIntoMixBeforeTheFader) {
    MasterModule master;
    master.prepareToPlay(kSampleRate, kBlockSize);
    setParam(master, "gain", -6.0f);

    auto buffer = masterInput(0.2f, 0.1f, 0.3f, 0.05f);
    settleAndProcess(master, buffer);
    const float g = juce::Decibels::decibelsToGain(-6.0f);
    expectChannel(buffer, 0, (0.2f + 0.3f) * g, "left = (Mix + Direct) * gain");
    expectChannel(buffer, 1, (0.1f + 0.05f) * g, "right = (Mix + Direct) * gain");
    expectChannel(buffer, MasterModule::kDirectLeft, 0.0f, "Direct channels are cleared after the sum");
    expectChannel(buffer, MasterModule::kDirectRight, 0.0f, "Direct channels are cleared after the sum");
    EXPECT_NEAR(master.takeMeterPeak(synth::MeterReader::Mixer, 0), (0.2f + 0.3f) * g, 1.0e-5f);
}

TEST(MasterModuleTest, BypassIsAUnitySumThatKeepsDirect) {
    MasterModule master;
    master.prepareToPlay(kSampleRate, kBlockSize);
    setParam(master, "gain", -20.0f);
    master.setBypassed(true);

    auto buffer = masterInput(0.2f, 0.1f, 0.3f, 0.05f);
    settleAndProcess(master, buffer);
    expectChannel(buffer, 0, 0.5f, "bypassed: unity Mix + Direct, fader ignored");
    expectChannel(buffer, 1, 0.15f, "bypassed: unity Mix + Direct, fader ignored");
}

TEST(MasterModuleTest, MuteClears) {
    MasterModule master;
    master.prepareToPlay(kSampleRate, kBlockSize);
    master.setMuted(true);

    auto buffer = masterInput(0.2f, 0.1f, 0.3f, 0.05f);
    settleAndProcess(master, buffer);
    for (int ch = 0; ch < MasterModule::kNumInputs; ++ch)
        expectChannel(buffer, ch, 0.0f, "muted");
}

TEST(MasterModuleTest, FourLabelledInputJacksByDefault) {
    MasterModule master;
    EXPECT_TRUE(master.hasDualIOParameter()) << "declared: ships split, collapsed is covered by MasterDualIOTests";
    EXPECT_TRUE(master.isDualIO());
    EXPECT_EQ(master.getVisibleInputPortCount(), 4);
    EXPECT_EQ(master.getVisibleOutputPortCount(), 2);
    EXPECT_EQ(master.getInputPortLabel(MasterModule::kDirectLeft), "Direct L");
    EXPECT_EQ(master.getInputPortLabel(MasterModule::kMixRight), "Mix R");
    EXPECT_EQ(master.getJackTargets(MasterModule::kDirectRight, /*isInput=*/true).front().rawHeadChannel,
              MasterModule::kDirectRight);
}

// ============================================================================
// Live tap (what another track records from this strip)
// ============================================================================

TEST(ChannelStripLiveTapTest, CapturesTheOutputAfterFaderAndPan) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Balance); // a hard pan that keeps one leg only
    strip.prepareToPlay(kSampleRate, kBlockSize);
    setParam(strip, "pan", -1.0f);
    setParam(strip, "gain", -6.0f);
    juce::AudioBuffer<float> tap(2, kBlockSize);
    tap.clear();
    strip.setLiveTapBuffer(&tap);
    auto buffer = stripInput(0.5f, 0.5f);
    settleAndProcess(strip, buffer);

    for (int i = 0; i < kBlockSize; ++i) {
        ASSERT_EQ(tap.getSample(0, i), buffer.getSample(0, i));
        ASSERT_EQ(tap.getSample(1, i), buffer.getSample(kRight, i));
    }
    EXPECT_NEAR(tap.getSample(0, 0), 0.5f * 0.5011872f, 1.0e-4f) << "post fader";
    EXPECT_EQ(tap.getSample(1, 0), 0.0f) << "post pan: hard left silences the right leg";
}

TEST(ChannelStripLiveTapTest, AStripSoloedOutByAnotherStillTapsItsSignal) {
    synth::TransportService transport;
    transport.setMixerSoloActiveForBlock(true);
    ChannelStripModule strip; // not soloed, another strip is
    strip.setPlayHead(&transport);
    strip.prepareToPlay(kSampleRate, kBlockSize);
    juce::AudioBuffer<float> tap(2, kBlockSize);
    tap.clear();
    strip.setLiveTapBuffer(&tap);
    auto buffer = stripInput(0.5f, 0.25f);
    juce::MidiBuffer midi;
    for (int i = 0; i < 40; ++i) {
        auto scratch = stripInput(0.5f, 0.25f);
        strip.processBlock(scratch, midi);
    }
    strip.processBlock(buffer, midi);

    EXPECT_EQ(buffer.getSample(0, 0), 0.0f) << "the main output is solo-gated";
    EXPECT_NEAR(tap.getSample(0, 0), 0.5f, 1.0e-5f);
    EXPECT_NEAR(tap.getSample(1, 0), 0.25f, 1.0e-5f);

    // The same holds bypassed: dry signal into the tap, gate still applied to the output.
    strip.setBypassed(true);
    auto dry = stripInput(0.5f, 0.25f);
    for (int i = 0; i < 40; ++i) { // the bypass crossfade settles
        dry = stripInput(0.5f, 0.25f);
        strip.processBlock(dry, midi);
    }
    EXPECT_EQ(dry.getSample(0, 0), 0.0f);
    EXPECT_NEAR(tap.getSample(0, 0), 0.5f, 1.0e-6f);
}

TEST(ChannelStripLiveTapTest, AMutedStripTapsSilence) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    juce::AudioBuffer<float> tap(2, kBlockSize);
    tap.setSample(0, 0, 1.0f); // stale content must be overwritten
    tap.setSample(1, 0, 1.0f);
    strip.setLiveTapBuffer(&tap);
    strip.setMuted(true);
    auto buffer = stripInput(0.5f, 0.5f);
    juce::MidiBuffer midi;
    strip.processBlock(buffer, midi);
    EXPECT_EQ(tap.getMagnitude(0, kBlockSize), 0.0f);
}

TEST(ChannelStripLiveTapTest, ArmingAndDisarmingBetweenBlocksIsSafeAndAShortTapIsNotOverrun) {
    ChannelStripModule strip;
    strip.prepareToPlay(kSampleRate, kBlockSize);
    juce::MidiBuffer midi;
    auto process = [&] {
        auto buffer = stripInput(0.5f, 0.5f);
        strip.processBlock(buffer, midi);
    };
    process(); // no tap armed: nothing to write
    EXPECT_EQ(strip.getLiveTapBuffer(), nullptr);

    juce::AudioBuffer<float> small(2, 16);
    small.clear();
    strip.setLiveTapBuffer(&small);
    EXPECT_EQ(strip.getLiveTapBuffer(), &small);
    process();
    EXPECT_NEAR(small.getSample(0, 15), 0.5f, 1.0e-2f) << "the frames that fit are written";

    strip.setLiveTapBuffer(nullptr);
    small.clear();
    process();
    EXPECT_EQ(small.getMagnitude(0, 16), 0.0f) << "a disarmed tap is not written";

    juce::AudioBuffer<float> mono(1, kBlockSize);
    mono.clear();
    strip.setLiveTapBuffer(&mono);
    process(); // a tap without two channels is ignored rather than overrun
    EXPECT_EQ(mono.getMagnitude(0, kBlockSize), 0.0f);
}
