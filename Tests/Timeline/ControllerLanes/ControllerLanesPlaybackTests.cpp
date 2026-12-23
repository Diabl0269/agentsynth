// Controller curves on the way out: the CC messages Track In sends, and what the MIDI CC module makes of them,
// through a whole engine render.

#include "../TimelineMidiSource/TimelineMidiSourceTestHelpers.h"
#include "Modules/MidiCcModule.h"

namespace {

struct Cc {
    int block = 0;
    int sample = 0;
    int controller = 0;
    int value = 0;
    std::int64_t absSample = 0;
};

// Renders `numBlocks` and returns every CC, plus note-on positions.
std::vector<Cc> renderCc(Harness& h, const TimelineSnapshot* snapshot, int numBlocks, int firstBlock = 0) {
    std::vector<Cc> out;
    for (int i = 0; i < numBlocks; ++i) {
        h.renderBlock(snapshot);
        for (const auto metadata : h.midi) {
            const auto m = metadata.getMessage();
            if (m.isController())
                out.push_back({firstBlock + i, metadata.samplePosition, m.getControllerNumber(), m.getControllerValue(),
                               h.blockStartSample() + metadata.samplePosition});
        }
    }
    return out;
}

// A ramp from 0 at beat 0 to 127 at beat 4.
void drawRamp(Doc& d) { ASSERT_TRUE(d.doc.setClipControllerLane(d.clipId, 1, {{0.0, 0.0}, {4.0, 127.0}})); }

} // namespace

TEST(ControllerLanesPlayback, ARampGoesOutAsRisingValuesAtItsTimes) {
    Harness h;
    Doc d;
    drawRamp(d);
    const auto snapshot = d.snapshot();
    ASSERT_TRUE(h.transport.play());
    const auto events = renderCc(h, snapshot.get(), 4 * kSamplesPerBeat / kBlock);

    ASSERT_GT(events.size(), 100u);
    EXPECT_EQ(events.front().value, 0);
    for (size_t i = 1; i < events.size(); ++i)
        EXPECT_GT(events[i].value, events[i - 1].value);
    for (const auto& e : events) {
        const double expected = 127.0 * static_cast<double>(e.absSample) / (4.0 * kSamplesPerBeat);
        EXPECT_NEAR(e.value, expected, 1.0);
    }
}

TEST(ControllerLanesPlayback, AJumpOnANoteBeatArrivesBeforeTheNote) {
    Harness h;
    Doc d;
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clipId, 1, {{0.0, 0.0, 0.0f, 0}, {1.0, 100.0}}));
    ASSERT_TRUE(d.doc.addNote(d.clipId, makeNote(1.0, 60)).isValid());
    const auto snapshot = d.snapshot();
    ASSERT_TRUE(h.transport.play());

    bool jumped = false, noteAfterJump = false;
    for (int i = 0; i <= blockOfBeat(1.0); ++i) {
        h.renderBlock(snapshot.get());
        for (const auto metadata : h.midi) {
            const auto m = metadata.getMessage();
            if (m.isControllerOfType(1) && m.getControllerValue() == 100) {
                jumped = true;
                EXPECT_EQ(metadata.samplePosition, offsetOfBeat(1.0));
            }
            if (m.isNoteOn())
                noteAfterJump = jumped;
        }
    }
    EXPECT_TRUE(noteAfterJump);
}

TEST(ControllerLanesPlayback, ALoopWrapReturnsToTheValueAtTheLoopStart) {
    Harness h;
    Doc d;
    drawRamp(d);
    const auto snapshot = d.snapshot();
    ASSERT_TRUE(h.transport.setLoop(1.0, 2.0, true));
    ASSERT_TRUE(h.transport.locateBeat(1.0));
    ASSERT_TRUE(h.transport.play());
    const auto events = renderCc(h, snapshot.get(), 2 * kSamplesPerBeat / kBlock);

    const int atStart = 32; // 127 / 4
    const int drops = static_cast<int>(
        std::count_if(events.begin() + 1, events.end(), [&](const Cc& e) { return std::abs(e.value - atStart) <= 1; }));
    EXPECT_GE(drops, 1) << "the second pass starts again from the value at beat 1";
    for (const auto& e : events)
        EXPECT_LE(e.value, 64);
}

// Wraps both on a block boundary (480) and inside a block (512, 441, 256): every pass starts again at the loop start's
// value.
TEST(ControllerLanesPlayback, EveryLoopPassStartsAgainFromTheLoopStartsValueAtAnyBlockSize) {
    for (const int blockSize : {512, 480, 256, 441}) {
        Harness h;
        Doc d;
        drawRamp(d);
        const auto snapshot = d.snapshot();
        ASSERT_TRUE(h.transport.setLoop(1.0, 2.0, true));
        ASSERT_TRUE(h.transport.locateBeat(1.0));
        ASSERT_TRUE(h.transport.play());

        constexpr int kPasses = 4;
        std::vector<int> values;
        for (int sent = 0; sent < kPasses * kSamplesPerBeat; sent += blockSize) {
            h.renderBlock(snapshot.get(), blockSize);
            for (const auto metadata : h.midi)
                if (metadata.getMessage().isController())
                    values.push_back(metadata.getMessage().getControllerValue());
        }

        int restarts = 0;
        for (size_t i = 1; i < values.size(); ++i)
            if (values[i] < values[i - 1]) {
                EXPECT_NEAR(values[i], 32, 1) << "block size " << blockSize;
                ++restarts;
            }
        EXPECT_GE(restarts, kPasses - 1) << "block size " << blockSize;
    }
}

TEST(ControllerLanesPlayback, ALocateSendsTheValueThereAndStopPutsItBack) {
    Harness h;
    Doc d;
    drawRamp(d);
    const auto snapshot = d.snapshot();
    ASSERT_TRUE(h.transport.locateBeat(2.0));
    ASSERT_TRUE(h.transport.play());
    const auto playing = renderCc(h, snapshot.get(), 2);
    ASSERT_FALSE(playing.empty());
    EXPECT_NEAR(playing.front().value, 64, 1);
    EXPECT_EQ(playing.front().sample, 0);

    h.transport.stop();
    const auto stopped = renderCc(h, snapshot.get(), 3);
    ASSERT_EQ(stopped.size(), 1u);
    EXPECT_EQ(stopped.front().value, 0) << "a stopped song leaves the mod wheel at rest";
}

TEST(ControllerLanesPlayback, DeletingTheCurveOrMutingTheTrackRestsTheController) {
    Harness h;
    Doc d;
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clipId, 11, {{0.0, 20.0}}));
    auto snapshot = d.snapshot();
    ASSERT_TRUE(h.transport.play());
    ASSERT_EQ(renderCc(h, snapshot.get(), 2).front().value, 20);

    ASSERT_TRUE(d.doc.setTrackMuted(d.trackId, true));
    auto muted = d.snapshot();
    const auto onMute = renderCc(h, muted.get(), 2);
    ASSERT_EQ(onMute.size(), 1u);
    EXPECT_EQ(onMute.front().value, 127) << "expression rests at full";

    ASSERT_TRUE(d.doc.setTrackMuted(d.trackId, false));
    snapshot = d.snapshot();
    ASSERT_EQ(renderCc(h, snapshot.get(), 2).front().value, 20);
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clipId, 11, {}));
    const auto removed = d.snapshot();
    const auto onDelete = renderCc(h, removed.get(), 2);
    ASSERT_EQ(onDelete.size(), 1u);
    EXPECT_EQ(onDelete.front().value, 127);
}

TEST(ControllerLanesPlayback, ALaterClipTakesOverAndAGapHoldsTheLastValue) {
    Doc d(kMyUuid, 2.0);
    ASSERT_TRUE(d.doc.setClipControllerLane(d.clipId, 1, {{0.0, 10.0}, {2.0, 50.0}}));
    const auto second = d.doc.addClip(d.trackId, 4.0, 2.0, "Next");
    ASSERT_TRUE(d.doc.setClipControllerLane(second, 1, {{1.0, 90.0}}));
    Harness h;
    const auto snapshot = d.snapshot();
    ASSERT_TRUE(snapshot->selfCheck());
    ASSERT_TRUE(h.transport.play());
    const auto events = renderCc(h, snapshot.get(), 6 * kSamplesPerBeat / kBlock);

    int atBeatThree = -1;
    for (const auto& e : events) {
        if (e.absSample <= 3 * kSamplesPerBeat)
            atBeatThree = e.value;
        else
            EXPECT_EQ(e.value, 90);
    }
    EXPECT_EQ(atBeatThree, 50);
    EXPECT_EQ(events.back().value, 90);
}

namespace {

// Offline: Track In plays `points` as the mod wheel, MIDI CC turns it into the VCA's level, and four beats of a saw
// are rendered.
juce::AudioBuffer<float> renderThroughModWheelVca(const std::vector<synth::CcPoint>& points) {
    AudioEngine engine(AudioEngine::HostMode::Hosted);
    engine.initialise();
    const juce::String patchJson = juce::String(R"({
        "nodes": [
            {"id": 1, "type": "Track In",     "uuid": ")") +
                                   kMyUuid + R"("},
            {"id": 2, "type": "MIDI CC",      "uuid": "aaaaaaaa-0000-0000-0000-000000000002"},
            {"id": 3, "type": "Oscillator",   "uuid": "aaaaaaaa-0000-0000-0000-000000000003", "params": {"waveform": "Saw"}},
            {"id": 4, "type": "VCA",          "uuid": "aaaaaaaa-0000-0000-0000-000000000004"},
            {"id": 5, "type": "Audio Output", "uuid": "aaaaaaaa-0000-0000-0000-000000000005"},
            {"id": 6, "type": "Attenuverter", "uuid": "aaaaaaaa-0000-0000-0000-000000000006", "params": {"amount": 1.0}}
        ],
        "connections": [
            {"src": 1, "srcPort": -1, "dst": 2, "dstPort": -1},
            {"src": 3, "srcPort": 0,  "dst": 4, "dstPort": 0},
            {"src": 2, "srcPort": 0,  "dst": 6, "dstPort": 0},
            {"src": 6, "srcPort": 0,  "dst": 4, "dstPort": 1},
            {"src": 4, "srcPort": 0,  "dst": 5, "dstPort": 0}
        ]
    })";
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(juce::JSON::parse(patchJson), engine.getGraph(), true, true));
    engine.prepareForHost(kSampleRate, kBlock, 0, 2);

    Doc d(kMyUuid, 4.0);
    EXPECT_TRUE(d.doc.setClipControllerLane(d.clipId, 1, points));
    engine.getTimelineSnapshots().publish(TimelineSnapshot::buildFrom(d.doc));
    EXPECT_TRUE(engine.getTransport().play());

    const int blocks = 4 * kSamplesPerBeat / kBlock;
    juce::AudioBuffer<float> rendered(1, blocks * kBlock);
    for (int block = 0; block < blocks; ++block) {
        juce::AudioBuffer<float> buffer(2, kBlock);
        buffer.clear();
        juce::MidiBuffer midi;
        engine.processHostBlock(buffer, midi);
        rendered.copyFrom(0, block * kBlock, buffer, 0, 0, kBlock);
    }
    engine.releaseFromHost();
    engine.shutdown();
    return rendered;
}

// For listening by hand: set AGENTSYNTH_CC_RENDER_DIR to get a flat mod wheel, 1.5 s of silence, then the ramp.
void writeListeningClip(const juce::AudioBuffer<float>& flat, const juce::AudioBuffer<float>& ramp) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_CC_RENDER_DIR", {});
    if (dir.isEmpty())
        return;
    const int gap = static_cast<int>(1.5 * kSampleRate);
    juce::AudioBuffer<float> joined(1, flat.getNumSamples() + gap + ramp.getNumSamples());
    joined.clear();
    joined.copyFrom(0, 0, flat, 0, 0, flat.getNumSamples());
    joined.copyFrom(0, flat.getNumSamples() + gap, ramp, 0, 0, ramp.getNumSamples());
    joined.applyGain(0.5f);

    const auto file = juce::File(dir).getChildFile("mod-wheel-flat-then-ramp.wav");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor(
        stream, juce::AudioFormatWriterOptions().withSampleRate(kSampleRate).withNumChannels(1).withBitsPerSample(16));
    ASSERT_NE(writer, nullptr);
    writer->writeFromAudioSampleBuffer(joined, 0, joined.getNumSamples());
}

} // namespace

// The whole chain offline: a drawn mod wheel ramp opens a VCA, so the rendered sound grows where a flat curve's holds.
TEST(ControllerLanesPlayback, AModWheelRampChangesTheRenderedSound) {
    const auto flat = renderThroughModWheelVca({{0.0, 96.0}});
    const auto ramp = renderThroughModWheelVca({{0.0, 0.0}, {4.0, 127.0}});

    const int quarter = ramp.getNumSamples() / 4;
    const float rampFirst = ramp.getRMSLevel(0, 0, quarter);
    const float rampLast = ramp.getRMSLevel(0, 3 * quarter, quarter);
    EXPECT_GT(rampLast, 0.05f);
    EXPECT_GT(rampLast, rampFirst * 3.0f);
    EXPECT_NEAR(flat.getRMSLevel(0, 3 * quarter, quarter), flat.getRMSLevel(0, quarter, quarter), 0.01f);
    std::printf("mod wheel render RMS: ramp %.3f -> %.3f, flat %.3f -> %.3f\n", rampFirst, rampLast,
                flat.getRMSLevel(0, quarter, quarter), flat.getRMSLevel(0, 3 * quarter, quarter));
    writeListeningClip(flat, ramp);
}

TEST(MidiCcModuleTest, FollowsItsControllerAndRestsOnReset) {
    MidiCcModule module;
    module.prepareToPlay(kSampleRate, kBlock);
    juce::AudioBuffer<float> buffer(1, kBlock);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(5, 1, 127), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 11, 3), 0); // not its controller
    module.processBlock(buffer, midi);
    EXPECT_LT(buffer.getSample(0, 0), 0.1f) << "a jump is smoothed, not stepped";
    midi.clear();
    for (int i = 0; i < 4; ++i)
        module.processBlock(buffer, midi);
    EXPECT_NEAR(buffer.getSample(0, kBlock - 1), 1.0f, 1.0e-3f);

    midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    for (int i = 0; i < 4; ++i) {
        module.processBlock(buffer, midi);
        midi.clear();
    }
    EXPECT_NEAR(buffer.getSample(0, kBlock - 1), 0.0f, 1.0e-3f);
}

TEST(MidiCcModuleTest, BypassAndMuteBothSilenceItsOutput) {
    for (const bool mute : {false, true}) {
        MidiCcModule module;
        module.prepareToPlay(kSampleRate, kBlock);
        mute ? module.setMuted(true) : module.setBypassed(true);
        juce::AudioBuffer<float> buffer(1, kBlock);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
        for (int i = 0; i < 8; ++i)
            module.processBlock(buffer, midi);
        EXPECT_NEAR(buffer.getMagnitude(0, kBlock), 0.0f, 1.0e-4f);
    }
}
