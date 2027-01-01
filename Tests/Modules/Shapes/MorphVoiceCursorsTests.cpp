// MorphVoiceCursors on its own: what starts a note with and without a gate, and what a held note does when its shape
// moves in the list, goes, or the notes let go of the map.
#include "Modules/Shapes/MorphVoiceCursors.h"
#include <gtest/gtest.h>

using synth::MorphPerNote;
using synth::MorphVoiceCursors;

namespace {

constexpr int kBlock = 480; // 10 ms at 48 kHz

float hzOf(int note) { return 440.0f * std::pow(2.0f, (float)(note - 69) / 12.0f); }

struct Rig {
    MorphVoiceCursors cursors;
    MorphVoiceCursors::VoiceInput in;
    MorphVoiceCursors::Settings settings;
    std::array<float, 4> x{0.0f, 0.3f, 0.6f, 1.0f}, y{};
    std::array<int, 4> order{0, 1, 2, 3};
    int notes = 0;

    explicit Rig(bool gate) {
        cursors.prepare(48000.0);
        settings.mode = MorphPerNote::Mode::Random;
        in.hasGate = gate;
    }
    void block() {
        cursors.update(&in, 1, kBlock, settings, {4, x.data(), y.data(), order.data(), nullptr, {}}, 0.5f, 0.5f);
        notes += cursors.noteStarted(0) ? 1 : 0;
    }
    void pitch(int note) { in.pitchStartHz = in.pitchEndHz = note < 0 ? 0.0f : hzOf(note); }
    void gate(bool high) {
        in.gateRose = high && !in.gateHigh;
        in.gateHigh = high;
        block();
        in.gateRose = false;
    }
};

} // namespace

TEST(MorphVoiceCursors, ARisingGateStartsARepeatOfTheSameNote) {
    Rig rig(true);
    rig.pitch(60);
    int previous = -1;
    for (int i = 0; i < 6; ++i) {
        rig.gate(true);
        EXPECT_NE(rig.cursors.getShape(0), previous) << "repeat " << i;
        previous = rig.cursors.getShape(0);
        rig.gate(true);
        rig.gate(false);
    }
    EXPECT_EQ(rig.notes, 6);
    EXPECT_EQ(rig.cursors.getNote(0), 60);
}

TEST(MorphVoiceCursors, WithoutAGateTheSameNoteIsSeenAgainOnlyAfterSilence) {
    Rig rig(false);
    rig.pitch(60);
    rig.in.audible = true;
    for (int i = 0; i < 5; ++i)
        rig.block();
    EXPECT_EQ(rig.notes, 1);
    rig.in.audible = false;
    rig.block();
    rig.in.audible = true;
    rig.block();
    EXPECT_EQ(rig.notes, 2);
}

TEST(MorphVoiceCursors, AGateIsOneNoteWithItsPitchWhicheverComesFirst) {
    Rig pitchFirst(true);
    pitchFirst.pitch(60);
    pitchFirst.gate(true);
    pitchFirst.gate(false);
    pitchFirst.pitch(72);
    pitchFirst.gate(false);
    pitchFirst.gate(true);
    EXPECT_EQ(pitchFirst.notes, 2);

    Rig gliding(true);
    gliding.in.pitchEndHz = hzOf(60); // starts at 0: not settled yet
    gliding.gate(true);
    EXPECT_EQ(gliding.notes, 0);
    gliding.pitch(60);
    gliding.gate(true);
    gliding.gate(true);
    EXPECT_EQ(gliding.notes, 1);
}

TEST(MorphVoiceCursors, AGateWithoutAPitchStillStartsRandomNotes) {
    Rig rig(true);
    rig.gate(true);
    rig.gate(false);
    rig.gate(true);
    EXPECT_EQ(rig.notes, 2);
    EXPECT_GE(rig.cursors.getShape(0), 0);
    EXPECT_EQ(rig.cursors.getNote(0), -1);
}

TEST(MorphVoiceCursors, AHeldNoteFollowsItsShapeThroughAReorderAndGlidesHomeWhenItGoes) {
    Rig rig(true);
    rig.settings.mode = MorphPerNote::Mode::ByPitch;
    rig.settings.smoothness = 0.2f; // 100 ms
    rig.pitch(96);
    rig.gate(true);
    for (int i = 0; i < 12; ++i)
        rig.block();
    ASSERT_EQ(rig.cursors.getShape(0), 3);
    ASSERT_FLOAT_EQ(rig.cursors.getX(0), 1.0f);

    const int reversed[] = {3, 2, 1, 0};
    rig.cursors.remapShapes(reversed, 4);
    rig.x = {1.0f, 0.6f, 0.3f, 0.0f};
    rig.block();
    EXPECT_EQ(rig.cursors.getShape(0), 0);
    EXPECT_FLOAT_EQ(rig.cursors.getX(0), 1.0f);

    const int firstGone[] = {-1, 0, 1, 2};
    rig.cursors.remapShapes(firstGone, 4);
    rig.block();
    EXPECT_EQ(rig.cursors.getShape(0), -1);
    EXPECT_GT(rig.cursors.getX(0), 0.9f) << "a glide, not a jump";
    for (int i = 0; i < 12; ++i)
        rig.block();
    EXPECT_FLOAT_EQ(rig.cursors.getX(0), 0.5f);
}
