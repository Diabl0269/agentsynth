// The hit word each pad publishes for the UI's light: every way a pad can be struck counts once and carries its
// velocity (built-in sound, audio file, recorded kit, instrument module, the card's click, two pads on one note, a
// hidden pad and one beyond the count), and a kit that is muted or bypassed counts nothing.

#include "../Sampler/SamplerTestWavs.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include <gtest/gtest.h>

using namespace sampler_test;
using synth::drums::padHitCount;
using synth::drums::padHitVelocity;
using synth::drums::PadKind;

namespace {

constexpr double kPadHitRate = 44100.0;
constexpr int kPadHitBlock = 256;
constexpr int kPadHitKick = 36; // pad 0 of the default kit

struct Kit {
    DrumKitModule module;
    Kit() { module.prepareToPlay(kPadHitRate, kPadHitBlock); }

    void block(const juce::MidiBuffer& midi = {}) {
        juce::AudioBuffer<float> audio(2, kPadHitBlock);
        audio.clear();
        juce::MidiBuffer in(midi);
        module.processBlock(audio, in);
    }
    void hit(int note, float velocity = 1.0f) {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(10, note, velocity), 0);
        block(midi);
    }
    std::uint32_t count(int pad) const { return padHitCount(module.padHitWord(pad)); }
    float velocity(int pad) const { return padHitVelocity(module.padHitWord(pad)); }
};

} // namespace

TEST(DrumKitPadHit, ABuiltInDrumCountsEachHitWithItsVelocity) {
    Kit kit;
    EXPECT_EQ(kit.module.padHitWord(0), 0u);
    kit.hit(kPadHitKick, 1.0f);
    EXPECT_EQ(kit.count(0), 1u);
    EXPECT_NEAR(kit.velocity(0), 1.0f, 0.01f);
    kit.hit(kPadHitKick, 0.25f);
    EXPECT_EQ(kit.count(0), 2u);
    EXPECT_NEAR(kit.velocity(0), 0.25f, 0.01f);
    EXPECT_EQ(kit.count(1), 0u) << "no other pad";
}

TEST(DrumKitPadHit, AnAudioFilePadCounts) {
    TempDir dir;
    writeWav(dir.file("hit.wav"), 2000, 1, kPadHitRate, [](int, int) { return 0.5f; });
    Kit kit;
    ASSERT_TRUE(kit.module.setPadFile(0, dir.file("hit.wav")));
    kit.hit(kPadHitKick);
    EXPECT_EQ(kit.count(0), 1u);
}

TEST(DrumKitPadHit, ARecordedKitPadCounts) {
    TempDir dir;
    writeWav(dir.file("kick.wav"), 2000, 1, kPadHitRate, [](int, int) { return 0.5f; });
    dir.file("kit.sfz").replaceWithText("<region> sample=kick.wav key=36 loop_mode=one_shot\n");
    Kit kit;
    ASSERT_TRUE(kit.module.loadInstrumentFromSfz(dir.file("kit.sfz")));
    ASSERT_TRUE(kit.module.playsRecording(kPadHitKick));
    kit.hit(kPadHitKick);
    EXPECT_EQ(kit.count(0), 1u);
}

TEST(DrumKitPadHit, AnInstrumentPadCounts) {
    Kit kit;
    auto pad = kit.module.pad(0);
    pad.kind = PadKind::Instrument;
    pad.instrumentUuid = "some-module";
    ASSERT_TRUE(kit.module.setPad(0, pad));
    kit.hit(kPadHitKick, 0.5f);
    EXPECT_EQ(kit.count(0), 1u);
    EXPECT_NEAR(kit.velocity(0), 0.5f, 0.01f);
}

TEST(DrumKitPadHit, APadPlayedFromTheCardCountsAtTheAuditionVelocity) {
    Kit kit;
    kit.module.auditionPad(3);
    kit.block();
    EXPECT_EQ(kit.count(3), 1u);
    EXPECT_NEAR(kit.velocity(3), synth::drums::kAuditionVelocity, 0.01f);
    kit.block();
    EXPECT_EQ(kit.count(3), 1u) << "once per click";
}

TEST(DrumKitPadHit, BothPadsOnOneNoteCount) {
    Kit kit;
    auto pad = kit.module.pad(1);
    pad.note = kPadHitKick;
    ASSERT_TRUE(kit.module.setPad(1, pad));
    kit.hit(kPadHitKick);
    EXPECT_EQ(kit.count(0), 1u);
    EXPECT_EQ(kit.count(1), 1u);
}

TEST(DrumKitPadHit, AHiddenPadAndOneBeyondTheCountStillCount) {
    Kit kit;
    const int cowbellNote = kit.module.pad(7).note;
    kit.module.setPadShown(7, false);
    kit.hit(cowbellNote);
    EXPECT_EQ(kit.count(7), 1u);
    kit.module.setPadCount(4);
    kit.hit(cowbellNote);
    EXPECT_EQ(kit.count(7), 2u);
}

TEST(DrumKitPadHit, AMutedOrBypassedKitCountsNothing) {
    Kit muted;
    muted.module.setMuted(true);
    muted.hit(kPadHitKick);
    muted.module.auditionPad(0);
    muted.block();
    EXPECT_EQ(muted.count(0), 0u);

    Kit bypassed;
    bypassed.module.setBypassed(true);
    bypassed.hit(kPadHitKick);
    EXPECT_EQ(bypassed.count(0), 0u);
}
