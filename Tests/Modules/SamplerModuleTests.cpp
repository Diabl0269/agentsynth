// SamplerModuleTests.cpp
// Unit tests for SamplerModule (Granular / Sample Player):
//   • registration + port/parameter surface
//   • file loading (success, missing file, unreadable file)
//   • Sample mode: playback at unity rate, pitch ratio, loop vs one-shot
//   • Granular mode: produces bounded audio, respects the gate
//   • trigger-gate precedence (CV > MIDI > free-run) and the connected-latch
//   • bypass/mute, CV pass-through channels
//   • getExtraState/setExtraState round trip, including the trusted-only rule in AIStateMapper
//   • SampleWaveformComponent::computePeaks (headless static helper)

#include "../TestAudioHelpers.h"
#include "../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ModTargetList.h"
#include "Modules/SamplerModule.h"
#include "UI/ModuleViews/SampleWaveformComponent.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace {

constexpr double kRate = 44100.0;

// Writes a 32-bit PCM WAV into the temp directory. 32 bits keeps the round trip accurate enough for
// exact-value assertions (quantisation is ~5e-10).
juce::File writeTestWav(const juce::String& fileName, int numFrames, int numChannels, double sampleRate,
                        const std::function<float(int channel, int index)>& generator) {
    auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(fileName);
    file.deleteFile();

    juce::AudioBuffer<float> buffer(numChannels, numFrames);
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numFrames; ++i)
            buffer.setSample(ch, i, generator(ch, i));

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return {};

    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(stream.get(), sampleRate, (unsigned int)numChannels, 32, {}, 0));
    if (writer == nullptr)
        return {};

    stream.release(); // writer owns the stream now
    writer->writeFromAudioSampleBuffer(buffer, 0, numFrames);
    writer.reset(); // flush
    return file;
}

// A 0 -> 0.5 linear ramp; every frame has a distinct value, so a rate assertion can name the exact
// source index the output must have come from.
juce::File writeRampWav(const juce::String& fileName, int numFrames) {
    return writeTestWav(fileName, numFrames, 1, kRate,
                        [numFrames](int, int i) { return 0.5f * (float)i / (float)(numFrames - 1); });
}

float rampValue(int index, int numFrames) { return 0.5f * (float)index / (float)(numFrames - 1); }

// Renders `numBlocks` blocks of `blockSize` into one buffer, optionally holding a CV/gate value on
// `cvChannel` for every block.
juce::AudioBuffer<float> render(SamplerModule& module, int numBlocks, int blockSize, int cvChannel = -1,
                                float cvValue = 0.0f, juce::MidiBuffer firstBlockMidi = {}) {
    juce::AudioBuffer<float> result(SamplerModule::kNumChannels, numBlocks * blockSize);
    result.clear();

    for (int b = 0; b < numBlocks; ++b) {
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, blockSize);
        block.clear();
        if (cvChannel >= 0)
            for (int i = 0; i < blockSize; ++i)
                block.setSample(cvChannel, i, cvValue);

        juce::MidiBuffer midi = (b == 0) ? firstBlockMidi : juce::MidiBuffer();
        module.processBlock(block, midi);

        for (int ch = 0; ch < SamplerModule::kNumChannels; ++ch)
            result.copyFrom(ch, b * blockSize, block, ch, 0, blockSize);
    }
    return result;
}

class SamplerModuleTest : public ::testing::Test {
protected:
    std::unique_ptr<SamplerModule> module;

    void SetUp() override {
        module = std::make_unique<SamplerModule>();
        module->prepareToPlay(kRate, 512);
    }

    juce::AudioParameterChoice* playMode() {
        return dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module.get(), "playMode"));
    }
    juce::AudioParameterFloat* pitch() {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module.get(), "pitch"));
    }
    juce::AudioParameterInt* rootNote() {
        return dynamic_cast<juce::AudioParameterInt*>(findParameterByID(module.get(), "rootNote"));
    }
    juce::AudioParameterBool* loop() {
        return dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module.get(), "loop"));
    }
    juce::AudioParameterFloat* start() {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module.get(), "start"));
    }
    juce::AudioParameterFloat* grainSize() {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module.get(), "grainSize"));
    }
    juce::AudioParameterFloat* density() {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module.get(), "density"));
    }
    juce::AudioParameterFloat* level() {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(module.get(), "level"));
    }
};

} // namespace

// ============================================================================
// Registration / surface
// ============================================================================

TEST_F(SamplerModuleTest, FactoryInitialisation) {
    EXPECT_EQ(module->getModuleType(), ModuleType::Sampler);
    EXPECT_EQ(module->getName(), "Sampler");
    // bypassed, dualIO, playMode, pitch, rootNote, loop, start, grainSize, density, spray, level,
    // end, fine, reverse, muted, attack, release, tone, feel, voices, releaseSound, glide, mono, pitchSpread,
    // stereoSpread, scan, grainShape, chords, unison, detune, blend, width, sampleGlide, then the Song key switch's
    // five and the snapshots' four (dualIO only changes the jack layout — the module always emits a real stereo pair)
    EXPECT_EQ(module->getParameters().size(), 42);
    EXPECT_EQ(module->getTotalNumInputChannels(), SamplerModule::kNumChannels + synth::kSnapJacks);
    EXPECT_EQ(module->getTotalNumOutputChannels(), SamplerModule::kNumChannels);
    EXPECT_EQ(module->getVisibleInputPortCount(), SamplerModule::kNumChannels);
    EXPECT_EQ(module->getVisibleOutputPortCount(), 2);
}

TEST_F(SamplerModuleTest, DefaultParameterValues) {
    EXPECT_EQ(playMode()->getIndex(), 0); // Sample
    EXPECT_FLOAT_EQ(pitch()->get(), 0.0f);
    EXPECT_EQ(rootNote()->get(), 60);
    EXPECT_TRUE(loop()->get());
    EXPECT_FLOAT_EQ(start()->get(), 0.0f);
    EXPECT_FLOAT_EQ(level()->get(), 0.8f);
}

TEST_F(SamplerModuleTest, ModulationTargetsExcludeTriggerJack) {
    auto targets = module->getModulationTargets();
    // Root Note, End and Fine CV are the 7th-9th; Instrument knobs the 10th-15th; the Granular motion knobs the next 3;
    // unison and Note Glide the last 5, appended so no older channel or its order moves
    ASSERT_EQ(targets.size(), 23u);
    const char* const names[] = {"Pitch",     "Start",  "Grain Size", "Density",      "Spray",         "Level",
                                 "Root Note", "End",    "Fine",       "Attack",       "Release",       "Tone",
                                 "Feel",      "Voices", "Glide",      "Pitch Spread", "Stereo Spread", "Scan",
                                 "Unison",    "Detune", "Blend",      "Width",        "Note Glide"};
    for (size_t i = 0; i < targets.size(); ++i) {
        EXPECT_EQ(targets[i].name, names[i]) << i;
        EXPECT_EQ(targets[i].channelIndex, (int)i + 1) << i;
    }
    for (const auto& t : targets)
        EXPECT_NE(t.channelIndex, SamplerModule::kTriggerCh) << "the gate jack must never be auto-attenuverted";

    EXPECT_FALSE(module->isAutoPromotableModTarget(SamplerModule::kTriggerCh));
    EXPECT_TRUE(module->isAutoPromotableModTarget(SamplerModule::kPitchCVCh));
}

TEST_F(SamplerModuleTest, PortRolesAndLabels) {
    EXPECT_EQ(module->mapInputChannel(SamplerModule::kTriggerCh).role, PortRole::Gate);
    EXPECT_EQ(module->mapInputChannel(SamplerModule::kPitchCVCh).role, PortRole::ModCV);
    EXPECT_EQ(module->mapOutputChannel(0).role, PortRole::Audio);
    EXPECT_EQ(module->getInputPortLabel(SamplerModule::kTriggerCh), "Trig");
    EXPECT_EQ(module->getInputPortLabel(SamplerModule::kScanCVCh), "Scan");
    EXPECT_EQ(module->mapInputChannel(SamplerModule::kScanCVCh).role, PortRole::ModCV);
    EXPECT_EQ(module->getOutputPortLabel(0), "Audio L");
    EXPECT_EQ(module->getOutputPortLabel(1), "Audio R");
}

TEST_F(SamplerModuleTest, RegisteredInModuleFactory) {
    auto created = synth::AIStateMapper::createModule("Sampler");
    ASSERT_NE(created, nullptr);
    EXPECT_NE(dynamic_cast<SamplerModule*>(created.get()), nullptr);
}

// ============================================================================
// File loading
// ============================================================================

TEST_F(SamplerModuleTest, NoSampleLoadedProducesSilence) {
    EXPECT_TRUE(module->getSampleFilePath().isEmpty());
    EXPECT_TRUE(module->getSampleName().isEmpty());
    EXPECT_EQ(module->getSample(), nullptr);

    auto out = render(*module, 2, 512);
    EXPECT_TRUE(TestAudioHelpers::isSilent(out, 0));
    EXPECT_TRUE(TestAudioHelpers::isSilent(out, 1));
    EXPECT_FALSE(module->isPlaying());
}

TEST_F(SamplerModuleTest, LoadRejectsMissingFile) {
    auto missing = synth::test::uniqueTempFile("no-such-sample-146.wav");
    missing.deleteFile();
    EXPECT_FALSE(module->loadSampleFile(missing));
    EXPECT_TRUE(module->getSampleFilePath().isEmpty());
}

TEST_F(SamplerModuleTest, LoadRejectsUnreadableFile) {
    auto notAudio = synth::test::uniqueTempFile("sampler-not-audio-146.wav");
    notAudio.replaceWithText("this is definitely not a wav file");
    EXPECT_FALSE(module->loadSampleFile(notAudio));
    EXPECT_TRUE(module->getSampleFilePath().isEmpty());
    notAudio.deleteFile();
}

TEST_F(SamplerModuleTest, LoadWavPopulatesSample) {
    auto file = writeTestWav("sampler-stereo-146.wav", 2048, 2, kRate,
                             [](int ch, int i) { return (ch == 0 ? 0.4f : -0.4f) * (i % 2 == 0 ? 1.0f : -1.0f); });
    ASSERT_TRUE(file.existsAsFile());

    const int generationBefore = module->getSampleGeneration();
    ASSERT_TRUE(module->loadSampleFile(file));

    EXPECT_EQ(module->getSampleFilePath(), file.getFullPathName());
    EXPECT_EQ(module->getSampleName(), file.getFileName());
    EXPECT_GT(module->getSampleGeneration(), generationBefore);

    auto sample = module->getSample();
    ASSERT_NE(sample, nullptr);
    EXPECT_EQ(sample->audio.getNumSamples(), 2048);
    EXPECT_EQ(sample->audio.getNumChannels(), 2);
    EXPECT_DOUBLE_EQ(sample->sourceSampleRate, kRate);
    EXPECT_FALSE(sample->truncated);

    file.deleteFile();
}

TEST_F(SamplerModuleTest, FailedLoadKeepsPreviousSample) {
    auto good = writeRampWav("sampler-keep-146.wav", 1024);
    ASSERT_TRUE(module->loadSampleFile(good));

    auto missing = synth::test::uniqueTempFile("gone-146.wav");
    missing.deleteFile();
    EXPECT_FALSE(module->loadSampleFile(missing));

    EXPECT_EQ(module->getSampleFilePath(), good.getFullPathName());
    ASSERT_NE(module->getSample(), nullptr);
    good.deleteFile();
}

TEST_F(SamplerModuleTest, ClearSampleReturnsToSilence) {
    auto file = writeRampWav("sampler-clear-146.wav", 1024);
    ASSERT_TRUE(module->loadSampleFile(file));
    module->clearSample();

    EXPECT_TRUE(module->getSampleFilePath().isEmpty());
    EXPECT_EQ(module->getSample(), nullptr);
    EXPECT_TRUE(TestAudioHelpers::isSilent(render(*module, 1, 512), 0));
    file.deleteFile();
}

// ============================================================================
// Sample mode playback
// ============================================================================

TEST_F(SamplerModuleTest, SampleModePlaysAtUnityRateOnBothChannels) {
    constexpr int kFrames = 4096;
    auto file = writeRampWav("sampler-unity-146.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f); // remove the level scaling from the comparison

    auto out = render(*module, 1, 512);

    // The first kFadeSamples are the anti-click ramp; past it the output is the source verbatim.
    for (int i = SamplerModule::kFadeSamples; i < 512; ++i) {
        EXPECT_NEAR(out.getSample(0, i), rampValue(i, kFrames), 1e-4f) << "frame " << i;
        EXPECT_NEAR(out.getSample(1, i), rampValue(i, kFrames), 1e-4f) << "mono source must fan to both outputs";
    }
    file.deleteFile();
}

TEST_F(SamplerModuleTest, FadeInRampsRatherThanClicking) {
    auto file = writeTestWav("sampler-dc-146.wav", 4096, 1, kRate, [](int, int) { return 1.0f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto out = render(*module, 1, 512);

    EXPECT_LT(out.getSample(0, 0), 0.1f) << "a full-scale DC sample must not jump straight to 1.0";
    for (int i = 1; i < SamplerModule::kFadeSamples; ++i)
        EXPECT_GE(out.getSample(0, i), out.getSample(0, i - 1)) << "fade-in must be monotonic";
    EXPECT_NEAR(out.getSample(0, SamplerModule::kFadeSamples + 8), 1.0f, 1e-4f);
    file.deleteFile();
}

TEST_F(SamplerModuleTest, PitchParameterSetsPlaybackRate) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-pitch-146.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);
    pitch()->setValueNotifyingHost(pitch()->getNormalisableRange().convertTo0to1(12.0f)); // +1 octave == 2x
    ASSERT_FLOAT_EQ(pitch()->get(), 12.0f);

    auto out = render(*module, 1, 512);

    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(out.getSample(0, i), rampValue(2 * i, kFrames), 1e-4f) << "frame " << i;
    file.deleteFile();
}

// Regression test for FRO2536: Pitch CV added a fixed cv * 24 semitones instead of moving the knob in
// its own normalised range (the rule the modulation ring draws). With the knob at +12 a full +1 CV
// sweeps it to its +24 maximum (4x rate); the old scaling went to +36 (8x).
TEST_F(SamplerModuleTest, PitchCVMovesTheKnobInItsNormalisedRange) {
    constexpr int kFrames = 16384;
    auto file = writeRampWav("sampler-pitchcv-2536.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);
    pitch()->setValueNotifyingHost(pitch()->getNormalisableRange().convertTo0to1(12.0f));
    ASSERT_FLOAT_EQ(pitch()->get(), 12.0f);

    auto out = render(*module, 1, 512, /*cvChannel*/ SamplerModule::kPitchCVCh, 1.0f);

    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(out.getSample(0, i), rampValue(4 * i, kFrames), 1e-4f) << "frame " << i;
    file.deleteFile();
}

// Root Note CV (ch7) modulates the same rootNoteParam a direct knob turn would, once per
// block (never smoothed/glided -- see the class's own comment on effectiveRootNote). A constant CV
// of (72-60)/127 pushes the effective root from the default 60 up to exactly 72, matching
// modulateNormalised's own "base + cv, in the parameter's own normalised range" contract -- so a
// Note-On at 72 should now play at unity rate, exactly as MidiNoteTransposesRelativeToRootNote's
// Note-On at 72 does against the UNMODULATED default root of 60.
TEST_F(SamplerModuleTest, RootNoteCVModulatesEffectiveRootNote) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-rootnotecv-312.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);
    ASSERT_EQ(rootNote()->get(), 60);

    const float cvToShiftRootBy12 = 12.0f / 127.0f; // rootNoteParam's range is 0-127
    auto midi = TestAudioHelpers::createNoteOnMidi(72);
    auto out = render(*module, 1, 512, /*cvChannel*/ SamplerModule::kRootNoteCVCh, cvToShiftRootBy12, midi);

    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(out.getSample(0, i), rampValue(i, kFrames), 1e-4f)
            << "frame " << i
            << " -- Root Note CV should have shifted the effective root to 72, "
               "making a Note-On at 72 play at unity rate";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, MidiNoteTransposesRelativeToRootNote) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-midi-146.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto midi = TestAudioHelpers::createNoteOnMidi(72); // rootNote default 60 -> +12 semitones
    auto out = render(*module, 1, 512, /*cvChannel*/ -1, 0.0f, midi);

    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(out.getSample(0, i), rampValue(2 * i, kFrames), 1e-4f) << "frame " << i;
    file.deleteFile();
}

// Two Note-Ons with no Note-Off between them (legato) used to collapse onto the block-net
// `midiGateOpen` flag -- the gate never read as "fallen", so the rising-edge check never fired and
// the second note stayed silent. Sample-accurate retrigger-on-event fixes it whether the two
// Note-Ons land in different blocks (the common hand-played case) or the same one.
TEST_F(SamplerModuleTest, ConsecutiveNoteOnsAcrossBlocksBothRetrigger) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-consecutive-246.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto midi1 = TestAudioHelpers::createNoteOnMidi(60); // root note -> unity rate
    juce::AudioBuffer<float> block1(SamplerModule::kNumChannels, 512);
    block1.clear();
    module->processBlock(block1, midi1);
    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        ASSERT_NEAR(block1.getSample(0, i), rampValue(i, kFrames), 1e-4f) << "first note, frame " << i;

    // No Note-Off in between -- a gapless legato transition straight to the second note.
    auto midi2 = TestAudioHelpers::createNoteOnMidi(72); // +12 semitones -> 2x rate
    juce::AudioBuffer<float> block2(SamplerModule::kNumChannels, 512);
    block2.clear();
    module->processBlock(block2, midi2);

    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(block2.getSample(0, i), rampValue(2 * i, kFrames), 1e-4f)
            << "second note must retrigger from the sample start at its own pitch, frame " << i;
    file.deleteFile();
}

TEST_F(SamplerModuleTest, ConsecutiveNoteOnsWithinOneBlockBothRetrigger) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-same-block-246.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 256); // legato retrigger mid-block
    juce::AudioBuffer<float> block(SamplerModule::kNumChannels, 512);
    block.clear();
    module->processBlock(block, midi);

    for (int i = SamplerModule::kFadeSamples; i < 256; ++i)
        EXPECT_NEAR(block.getSample(0, i), rampValue(i, kFrames), 1e-4f) << "first note, frame " << i;
    for (int i = 256 + SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(block.getSample(0, i), rampValue(2 * (i - 256), kFrames), 1e-4f)
            << "second note retriggered mid-block at its own pitch, frame " << i;
    file.deleteFile();
}

// A transport loop restart whose boundary lands inside one audio block flushes a Note-Off
// then emits the restarted Note-On a few samples later, in the SAME MidiBuffer (see
// TimelineMidiSourceModule::emitBlock). That used to collapse to "gate never rose" for the block
// (net effect: still held) and silently drop the first note of the new pass.
TEST_F(SamplerModuleTest, NoteOffThenNoteOnInSameBlockStillRetriggers) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-loop-restart-246.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto midi1 = TestAudioHelpers::createNoteOnMidi(60);
    juce::AudioBuffer<float> block1(SamplerModule::kNumChannels, 512);
    block1.clear();
    module->processBlock(block1, midi1);
    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        ASSERT_NEAR(block1.getSample(0, i), rampValue(i, kFrames), 1e-4f) << "first note, frame " << i;

    juce::MidiBuffer midi2;
    midi2.addEvent(juce::MidiMessage::noteOff(1, 60, 0.0f), 100);
    midi2.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 103);
    juce::AudioBuffer<float> block2(SamplerModule::kNumChannels, 512);
    block2.clear();
    module->processBlock(block2, midi2);

    for (int i = 103 + SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(block2.getSample(0, i), rampValue(i - 103, kFrames), 1e-4f)
            << "the restarted note must play from the sample start, frame " << i;
    file.deleteFile();
}

// The exact-boundary case: TimelineMidiSourceLoopTests confirms the Note-Off and the wrapped
// Note-On both land on the SAME sample (the block's loopWrapSample), not merely nearby ones.
// juce::MidiBuffer preserves insertion order for equal positions, so Off is still seen before On.
TEST_F(SamplerModuleTest, NoteOffThenNoteOnOnTheSameSampleStillRetriggers) {
    constexpr int kFrames = 8192;
    auto file = writeRampWav("sampler-loop-restart-same-sample-246.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto midi1 = TestAudioHelpers::createNoteOnMidi(60);
    juce::AudioBuffer<float> block1(SamplerModule::kNumChannels, 512);
    block1.clear();
    module->processBlock(block1, midi1);

    juce::MidiBuffer midi2;
    midi2.addEvent(juce::MidiMessage::noteOff(1, 60, 0.0f), 100);
    midi2.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 100);
    juce::AudioBuffer<float> block2(SamplerModule::kNumChannels, 512);
    block2.clear();
    module->processBlock(block2, midi2);

    for (int i = 100 + SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(block2.getSample(0, i), rampValue(i - 100, kFrames), 1e-4f)
            << "same-sample Off+On must still retrigger from the sample start, frame " << i;
    file.deleteFile();
}

TEST_F(SamplerModuleTest, AllNotesOffClearsHeldNotesAndReleases) {
    auto file = writeTestWav("sampler-allnotesoff-246.wav", 4096, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);

    auto midi1 = TestAudioHelpers::createNoteOnMidi(60);
    juce::AudioBuffer<float> block1(SamplerModule::kNumChannels, 512);
    block1.clear();
    module->processBlock(block1, midi1);
    ASSERT_TRUE(module->isPlaying());

    juce::MidiBuffer midi2;
    midi2.addEvent(juce::MidiMessage::allNotesOff(1), 100);
    juce::AudioBuffer<float> block2(SamplerModule::kNumChannels, 512);
    block2.clear();
    module->processBlock(block2, midi2);

    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(block2, 100 + SamplerModule::kFadeSamples, 512, 0), 0.0f, 1e-6f)
        << "an All Notes Off must clear heldNotes and release the gate";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, StartParameterOffsetsPlayhead) {
    constexpr int kFrames = 4096;
    auto file = writeRampWav("sampler-start-146.wav", kFrames);
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);
    start()->setValueNotifyingHost(0.5f);
    ASSERT_FLOAT_EQ(start()->get(), 0.5f);

    auto out = render(*module, 1, 512);

    const int offset = (int)(0.5f * (float)(kFrames - 1));
    for (int i = SamplerModule::kFadeSamples; i < 512; ++i)
        EXPECT_NEAR(out.getSample(0, i), rampValue(offset + i, kFrames), 1e-4f) << "frame " << i;
    file.deleteFile();
}

TEST_F(SamplerModuleTest, OneShotStopsAtEndOfSample) {
    constexpr int kFrames = 512;
    auto file = writeTestWav("sampler-oneshot-146.wav", kFrames, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    loop()->setValueNotifyingHost(0.0f);
    ASSERT_FALSE(loop()->get());

    auto out = render(*module, 4, 512); // 2048 samples for a 512-frame one-shot

    EXPECT_GT(TestAudioHelpers::computeRMSInRange(out, 128, 400, 0), 0.1f) << "the one-shot must actually play";
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(out, 1024, 2048, 0), 0.0f, 1e-6f)
        << "a non-looping sample must fall silent after its last frame";
    EXPECT_FALSE(module->isPlaying());
    file.deleteFile();
}

TEST_F(SamplerModuleTest, LoopKeepsPlayingPastEndOfSample) {
    constexpr int kFrames = 512;
    auto file = writeTestWav("sampler-loop-146.wav", kFrames, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    ASSERT_TRUE(loop()->get()); // default

    auto out = render(*module, 4, 512);

    EXPECT_GT(TestAudioHelpers::computeRMSInRange(out, 1024, 2048, 0), 0.1f)
        << "a looping sample must keep producing audio past its length";
    EXPECT_TRUE(module->isPlaying());
    file.deleteFile();
}

// ============================================================================
// Granular mode
// ============================================================================

TEST_F(SamplerModuleTest, GranularModeProducesBoundedAudio) {
    auto file = writeTestWav("sampler-granular-146.wav", 44100, 1, kRate, [](int, int i) {
        return 0.6f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * (float)i / (float)kRate);
    });
    ASSERT_TRUE(module->loadSampleFile(file));
    playMode()->setValueNotifyingHost(playMode()->convertTo0to1(1.0f));
    ASSERT_EQ(playMode()->getIndex(), 1); // Granular
    density()->setValueNotifyingHost(density()->getNormalisableRange().convertTo0to1(40.0f));
    grainSize()->setValueNotifyingHost(grainSize()->getNormalisableRange().convertTo0to1(60.0f));

    auto out = render(*module, 8, 512);

    EXPECT_GT(TestAudioHelpers::computeRMS(out, 0), 0.01f) << "the grain cloud must make sound";
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < out.getNumSamples(); ++i)
            ASSERT_LE(std::abs(out.getSample(ch, i)), 1.0f) << "grain sum must stay inside [-1, 1]";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, GranularModeStaysSilentWithoutASample) {
    playMode()->setValueNotifyingHost(1.0f);
    auto out = render(*module, 4, 512);
    EXPECT_TRUE(TestAudioHelpers::isSilent(out, 0));
}

TEST_F(SamplerModuleTest, GranularHighDensityDoesNotClipOrBlowUp) {
    auto file = writeTestWav("sampler-dense-146.wav", 22050, 1, kRate, [](int, int) { return 0.9f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    playMode()->setValueNotifyingHost(1.0f);
    density()->setValueNotifyingHost(1.0f);   // 100 grains/sec
    grainSize()->setValueNotifyingHost(1.0f); // 500 ms grains -> maximum overlap

    auto out = render(*module, 8, 512);

    for (int i = 0; i < out.getNumSamples(); ++i) {
        ASSERT_TRUE(std::isfinite(out.getSample(0, i))) << "frame " << i;
        ASSERT_LE(std::abs(out.getSample(0, i)), 1.0f) << "frame " << i;
    }
    file.deleteFile();
}

// ============================================================================
// Gate / trigger behaviour
// ============================================================================

TEST_F(SamplerModuleTest, FreeRunsWhenNothingIsPatchedIn) {
    auto file = writeTestWav("sampler-freerun-146.wav", 4096, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));

    auto out = render(*module, 1, 512);
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(out, 128, 512, 0), 0.1f)
        << "dropping a Sampler in and loading a file should make sound with no wiring";
    file.deleteFile();
}

// Regression test for FRO480: a Sampler fed only by a MIDI cable fired its sample on the first block,
// before any note, because neither latch (trigger cable, MIDI received) had set yet.
TEST_F(SamplerModuleTest, MidiWiredSamplerStaysSilentUntilTheFirstNote) {
    auto file = writeTestWav("sampler-midiwired-480.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    module->setMidiInputWired(true);

    auto out = render(*module, 4, 512);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(out, 0, 4 * 512, 0), 0.0f, 1e-6f)
        << "a MIDI-wired Sampler with no note must stay silent";
    EXPECT_FALSE(module->isPlaying());
    file.deleteFile();
}

// Regression test for FRO480: a project is rebuilt cable by cable while the audio thread renders, so a Sampler
// restored from saved state looks unpatched for a moment and used to fire its sample as the project opened.
TEST_F(SamplerModuleTest, ASampleRestoredFromAProjectDoesNotFreeRun) {
    auto file = writeTestWav("sampler-restored-480.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    state->setProperty(synth::module_file_keys::kSampleFile, file.getFullPathName());
    module->setExtraState(juce::var(state.get()));

    auto out = render(*module, 4, 512);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(out, 0, 4 * 512, 0), 0.0f, 1e-6f);
    EXPECT_FALSE(module->isPlaying());

    auto note = render(*module, 1, 512, -1, 0.0f, TestAudioHelpers::createNoteOnMidi(60));
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(note, 128, 512, 0), 0.01f) << "a note still plays it";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, PickingAFileAfterARestoreFreeRunsAgain) {
    auto restored = writeTestWav("sampler-restored-a-480.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    auto picked = writeTestWav("sampler-picked-480.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(restored, /*fromRestoredState=*/true));
    ASSERT_TRUE(module->loadSampleFile(picked));

    auto out = render(*module, 1, 512);
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(out, 128, 512, 0), 0.1f);
    restored.deleteFile();
    picked.deleteFile();
}

TEST_F(SamplerModuleTest, MidiWiredSamplerPlaysOnNoteOnAndStaysSilentAfterNoteOff) {
    auto file = writeTestWav("sampler-midiwired-note-480.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(1.0f);
    module->setMidiInputWired(true);

    auto on = render(*module, 1, 512, -1, 0.0f, TestAudioHelpers::createNoteOnMidi(60));
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(on, 128, 512, 0), 0.1f);
    EXPECT_TRUE(module->isPlaying());

    juce::MidiBuffer noteOff;
    noteOff.addEvent(juce::MidiMessage::noteOff(1, 60, 0.0f), 0);
    juce::AudioBuffer<float> offBlock(SamplerModule::kNumChannels, 512);
    offBlock.clear();
    module->processBlock(offBlock, noteOff);

    auto after = render(*module, 1, 512);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(after, 0, 512, 0), 0.0f, 1e-6f)
        << "after the Note-Off the gate must stay low, not fall back to free-running";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, TriggerCVGatesPlaybackOnceConnected) {
    auto file = writeTestWav("sampler-gate-146.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));

    // Block 1: gate high on the trigger channel -> plays, and latches "a cable is connected".
    auto high = render(*module, 1, 512, SamplerModule::kTriggerCh, 1.0f);
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(high, 128, 512, 0), 0.1f);

    // Block 2: gate low. Now that a cable is known to be there, a low gate must silence the module
    // rather than falling back to free-running.
    auto low = render(*module, 1, 512, SamplerModule::kTriggerCh, 0.0f);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(low, 128, 512, 0), 0.0f, 1e-6f);

    // Block 3: gate high again -> retriggers.
    auto again = render(*module, 1, 512, SamplerModule::kTriggerCh, 1.0f);
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(again, 128, 512, 0), 0.1f);
    file.deleteFile();
}

TEST_F(SamplerModuleTest, GateRisingLateInABlockIsNotMistakenForAnUnpatchedJack) {
    auto file = writeTestWav("sampler-lategate-146.wav", 44100, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));

    // Gate stays low for the first 200 samples, then rises. A 64-sample probe would see only zeros,
    // conclude nothing is patched, and free-run the whole block from sample 0.
    juce::AudioBuffer<float> block(SamplerModule::kNumChannels, 512);
    block.clear();
    for (int i = 200; i < 512; ++i)
        block.setSample(SamplerModule::kTriggerCh, i, 1.0f);

    juce::MidiBuffer midi;
    module->processBlock(block, midi);

    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(block, 0, 190, 0), 0.0f, 1e-6f)
        << "nothing should sound before the gate rises";
    EXPECT_GT(TestAudioHelpers::computeRMSInRange(block, 300, 512, 0), 0.1f)
        << "the late rising edge must still trigger playback";
    file.deleteFile();
}

// ============================================================================
// Bypass / mute / channel hygiene
// ============================================================================

TEST_F(SamplerModuleTest, BypassAndMuteSilenceOutput) {
    auto file = writeTestWav("sampler-bypass-146.wav", 4096, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));

    module->setBypassed(true);
    render(*module, 1, 512); // the toggle block fades out; the clearing branch runs from the next one
    EXPECT_TRUE(TestAudioHelpers::isSilent(render(*module, 1, 512), 0)) << "a source module clears on bypass";
    module->setBypassed(false);
    render(*module, 1, 512); // the fade back in runs first; a mute toggled meanwhile waits for it

    module->setMuted(true);
    render(*module, 1, 512);
    EXPECT_TRUE(TestAudioHelpers::isSilent(render(*module, 1, 512), 0));
    module->setMuted(false);
    file.deleteFile();
}

TEST_F(SamplerModuleTest, CVInputChannelsDoNotLeakToOutput) {
    auto file = writeTestWav("sampler-cvleak-146.wav", 4096, 1, kRate, [](int, int) { return 0.5f; });
    ASSERT_TRUE(module->loadSampleFile(file));

    juce::AudioBuffer<float> block(SamplerModule::kNumChannels, 512);
    block.clear();
    for (int ch = 2; ch < SamplerModule::kNumChannels; ++ch)
        for (int i = 0; i < 512; ++i)
            block.setSample(ch, i, 0.75f);

    juce::MidiBuffer midi;
    module->processBlock(block, midi);

    for (int ch = 2; ch < SamplerModule::kNumChannels; ++ch)
        EXPECT_TRUE(TestAudioHelpers::isSilent(block, ch))
            << "CV channel " << ch << " must be a silent pass-through, not audio";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, LevelCVScalesOutput) {
    auto file = writeTestWav("sampler-levelcv-146.wav", 4096, 1, kRate, [](int, int) { return 1.0f; });
    ASSERT_TRUE(module->loadSampleFile(file));
    level()->setValueNotifyingHost(0.0f);
    ASSERT_FLOAT_EQ(level()->get(), 0.0f);

    auto quiet = render(*module, 1, 512);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(quiet, 128, 512, 0), 0.0f, 1e-6f);

    auto loud = render(*module, 1, 512, SamplerModule::kLevelCVCh, 0.5f);
    EXPECT_NEAR(TestAudioHelpers::computeRMSInRange(loud, 128, 512, 0), 0.5f, 0.02f)
        << "level CV must add on top of the parameter";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, ZeroChannelBufferIsSafe) {
    juce::AudioBuffer<float> empty(0, 0);
    juce::MidiBuffer midi;
    EXPECT_NO_THROW(module->processBlock(empty, midi));
}

// ============================================================================
// Non-parameter state round trip
// ============================================================================

TEST_F(SamplerModuleTest, ExtraStateCarriesTheLoadedFile) {
    EXPECT_TRUE(module->getExtraState().isVoid()) << "no sample loaded -> no JSON noise";

    auto file = writeRampWav("sampler-state-146.wav", 1024);
    ASSERT_TRUE(module->loadSampleFile(file));

    auto state = module->getExtraState();
    ASSERT_FALSE(state.isVoid());
    ASSERT_NE(state.getDynamicObject(), nullptr);
    EXPECT_EQ(state.getDynamicObject()->getProperty("sampleFile").toString(), file.getFullPathName());

    SamplerModule restored;
    restored.prepareToPlay(kRate, 512);
    restored.setExtraState(state);
    EXPECT_EQ(restored.getSampleFilePath(), file.getFullPathName());
    ASSERT_NE(restored.getSample(), nullptr);
    EXPECT_EQ(restored.getSample()->audio.getNumSamples(), 1024);

    file.deleteFile();
}

// Regression test for FRO3266: a restore that could not open its file forgot the path.
TEST_F(SamplerModuleTest, ARestoredStateWithAMissingFileKeepsItsPath) {
    auto missing = synth::test::uniqueTempFile("sampler-unplugged.wav");
    missing.deleteFile();
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    state->setProperty("sampleFile", missing.getFullPathName());

    module->setExtraState(juce::var(state.get()));

    EXPECT_EQ(module->getExtraState().getProperty("sampleFile", {}).toString(), missing.getFullPathName());
}

TEST_F(SamplerModuleTest, TrustedGraphJSONRestoresTheSample) {
    auto file = writeRampWav("sampler-graphstate-146.wav", 1024);

    juce::AudioProcessorGraph source;
    auto node = source.addNode(std::make_unique<SamplerModule>());
    ASSERT_NE(node, nullptr);
    ASSERT_TRUE(dynamic_cast<SamplerModule*>(node->getProcessor())->loadSampleFile(file));

    auto json = synth::AIStateMapper::graphToJSON(source);

    juce::AudioProcessorGraph restored;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, restored, /*clearExisting=*/true, /*trusted=*/true));

    SamplerModule* restoredSampler = nullptr;
    for (auto* n : restored.getNodes())
        if (auto* s = dynamic_cast<SamplerModule*>(n->getProcessor()))
            restoredSampler = s;

    ASSERT_NE(restoredSampler, nullptr);
    EXPECT_EQ(restoredSampler->getSampleFilePath(), file.getFullPathName())
        << "undo/redo and preset load must not drop the loaded sample";
    file.deleteFile();
}

TEST_F(SamplerModuleTest, UntrustedPatchCannotNameAFileToOpen) {
    auto file = writeRampWav("sampler-untrusted-146.wav", 1024);

    // Exactly the shape a model could emit: a Sampler node carrying a "state" object.
    auto json = juce::JSON::parse(R"({
      "nodes": [{"id": 1, "type": "Sampler", "state": {"sampleFile": "PLACEHOLDER"}}],
      "connections": []
    })");
    ASSERT_TRUE(json.isObject());
    json.getDynamicObject()
        ->getProperty("nodes")
        .getArray()
        ->getReference(0)
        .getDynamicObject()
        ->getProperty("state")
        .getDynamicObject()
        ->setProperty("sampleFile", file.getFullPathName());

    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));

    SamplerModule* sampler = nullptr;
    for (auto* n : graph.getNodes())
        if (auto* s = dynamic_cast<SamplerModule*>(n->getProcessor()))
            sampler = s;

    ASSERT_NE(sampler, nullptr) << "the node itself is still legal to author";
    EXPECT_TRUE(sampler->getSampleFilePath().isEmpty())
        << "untrusted JSON must never make the app read a file it named";
    file.deleteFile();
}

// ============================================================================
// SampleWaveformComponent::computePeaks — pure static helper
// ============================================================================

TEST(SampleWaveformPaint, EmptyStateAndLoadedSampleBothRender) {
    SamplerModule sampler;
    sampler.prepareToPlay(kRate, 512);

    SampleWaveformComponent view(sampler);
    view.setSize(260, 80);

    juce::Image image(juce::Image::ARGB, 260, 80, true);
    {
        juce::Graphics g(image);
        EXPECT_NO_THROW(view.paint(g)) << "empty state (\"No sample loaded\") must render";
    }

    auto file = writeRampWav("sampler-paint-146.wav", 2048);
    ASSERT_TRUE(sampler.loadSampleFile(file));
    render(sampler, 1, 512); // advance the playhead so the position line is drawn
    ASSERT_TRUE(sampler.isPlaying());

    view.resized(); // rebuilds the peak cache at the current width
    EXPECT_NO_THROW(view.timerCallback());
    {
        juce::Graphics g(image);
        EXPECT_NO_THROW(view.paint(g));
    }

    // A repeat tick with nothing changed must be a no-op, not a repaint storm.
    EXPECT_NO_THROW(view.timerCallback());
    file.deleteFile();
}

TEST(SampleWaveformPaint, ZeroWidthComponentIsSafe) {
    SamplerModule sampler;
    sampler.prepareToPlay(kRate, 512);
    SampleWaveformComponent view(sampler);
    view.setSize(0, 0);

    juce::Image image(juce::Image::ARGB, 1, 1, true);
    juce::Graphics g(image);
    EXPECT_NO_THROW(view.paint(g));
    EXPECT_NO_THROW(view.timerCallback());
}

TEST(SamplerFormats, IsSupportedAudioFileAcceptsAudioAndRejectsEverythingElse) {
    // Extension check only — the file need not exist, since drag-hover must stay cheap.
    juce::File base = juce::File::getSpecialLocation(juce::File::tempDirectory);
    EXPECT_TRUE(SamplerModule::isSupportedAudioFile(base.getChildFile("kick.wav")));
    EXPECT_TRUE(SamplerModule::isSupportedAudioFile(base.getChildFile("KICK.WAV"))) << "must be case-insensitive";
    EXPECT_TRUE(SamplerModule::isSupportedAudioFile(base.getChildFile("loop.aiff")));

    EXPECT_FALSE(SamplerModule::isSupportedAudioFile(base.getChildFile("patch.json")));
    EXPECT_FALSE(SamplerModule::isSupportedAudioFile(base.getChildFile("notes.txt")));
    EXPECT_FALSE(SamplerModule::isSupportedAudioFile(base.getChildFile("no-extension")));
    EXPECT_FALSE(SamplerModule::isSupportedAudioFile(base));
}

TEST(SamplerFormats, WildcardCoversWav) {
    auto wildcard = SamplerModule::getSupportedFormatWildcard();
    EXPECT_FALSE(wildcard.isEmpty());
    EXPECT_TRUE(wildcard.containsIgnoreCase("*.wav")) << "the issue asks for .wav at minimum; got " << wildcard;
}

TEST(SampleWaveformPeaks, EmptyInputsReturnNoColumns) {
    juce::AudioBuffer<float> empty(1, 0);
    EXPECT_TRUE(SampleWaveformComponent::computePeaks(empty, 32).empty());

    juce::AudioBuffer<float> audio(1, 100);
    audio.clear();
    EXPECT_TRUE(SampleWaveformComponent::computePeaks(audio, 0).empty());
}

TEST(SampleWaveformPeaks, ColumnsCoverTheWholeBufferAndTrackExtremes) {
    juce::AudioBuffer<float> audio(1, 100);
    audio.clear();
    audio.setSample(0, 0, 1.0f);   // first column
    audio.setSample(0, 99, -1.0f); // last column

    auto peaks = SampleWaveformComponent::computePeaks(audio, 10);
    ASSERT_EQ(peaks.size(), 10u);
    EXPECT_FLOAT_EQ(peaks.front().getEnd(), 1.0f);
    EXPECT_FLOAT_EQ(peaks.back().getStart(), -1.0f);
    EXPECT_FLOAT_EQ(peaks[5].getStart(), 0.0f);
    EXPECT_FLOAT_EQ(peaks[5].getEnd(), 0.0f);
}

TEST(SampleWaveformPeaks, ChannelsAreAveraged) {
    juce::AudioBuffer<float> audio(2, 8);
    audio.clear();
    for (int i = 0; i < 8; ++i) {
        audio.setSample(0, i, 1.0f);
        audio.setSample(1, i, -1.0f); // opposite phase cancels to zero
    }

    auto peaks = SampleWaveformComponent::computePeaks(audio, 4);
    ASSERT_EQ(peaks.size(), 4u);
    for (const auto& p : peaks) {
        EXPECT_NEAR(p.getStart(), 0.0f, 1e-6f);
        EXPECT_NEAR(p.getEnd(), 0.0f, 1e-6f);
    }
}

TEST(SampleWaveformPeaks, MoreColumnsThanFramesStillProducesOneColumnEach) {
    juce::AudioBuffer<float> audio(1, 4);
    audio.clear();
    audio.setSample(0, 2, 0.5f);

    auto peaks = SampleWaveformComponent::computePeaks(audio, 16);
    ASSERT_EQ(peaks.size(), 16u);
    float maxSeen = 0.0f;
    for (const auto& p : peaks)
        maxSeen = juce::jmax(maxSeen, p.getEnd());
    EXPECT_FLOAT_EQ(maxSeen, 0.5f);
}
