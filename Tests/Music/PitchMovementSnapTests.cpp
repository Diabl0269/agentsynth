// PitchMovementSnapTests.cpp -- a self-moving pitch landing on a key: every held note, both directions, ties, and the
// held note read off a pitch cable.
#include "Music/PitchMovementSnap.h"
#include "Music/SongKey.h"
#include <gtest/gtest.h>

using synth::PitchKey;
using synth::snapPitchMovement;

namespace {
PitchKey keyOf(const synth::MusicalScale& scale) { return {true, scale.rootPitchClass, scale.mask}; }
PitchKey dDorian() { return keyOf(synth::makeScale(2, synth::scalePresetIndex("Dorian"))); }
float hzOf(int note) { return 440.0f * std::exp2((float)(note - 69) / 12.0f); }
} // namespace

TEST(PitchMovementSnap, EveryHeldNoteLandsOnTheNearestNoteOfTheKeyOrOnItself) {
    for (const auto& scale : {synth::makeScale(2, synth::scalePresetIndex("Dorian")), synth::makeScale(9, 1),
                              synth::makeScale(6, 0), synth::makeScale(0, synth::scalePresetIndex("Major"))}) {
        const auto key = keyOf(scale);
        for (int held = 48; held < 60; ++held)
            for (int step = -2400; step <= 2400; step += 7) {
                const float moved = (float)step / 100.0f;
                const float landed = snapPitchMovement(held, moved, key);
                ASSERT_EQ(landed, std::round(landed));
                ASSERT_TRUE(landed == 0.0f || scale.contains(held + (int)landed)) << held << " " << moved;
                for (int other = -30; other <= 30; ++other)
                    if (other == 0 || scale.contains(held + other))
                        ASSERT_LE(std::abs(landed - moved), std::abs((float)other - moved) + 1e-3f)
                            << held << " " << moved << " " << other;
            }
    }
}

TEST(PitchMovementSnap, AHeldNoteOutsideTheKeyStaysAndMovesIntoIt) {
    EXPECT_EQ(snapPitchMovement(66, 0.0f, dDorian()), 0.0f); // F# held in D Dorian
    EXPECT_EQ(snapPitchMovement(66, 0.4f, dDorian()), 0.0f);
    EXPECT_EQ(snapPitchMovement(66, 3.4f, dDorian()), 3.0f); // A
    EXPECT_EQ(snapPitchMovement(66, 12.0f, dDorian()), 11.0f) << "only the held note itself is added, not its octaves";
}

TEST(PitchMovementSnap, ATieGoesDown) {
    EXPECT_EQ(snapPitchMovement(62, 1.0f, dDorian()), 0.0f);   // D# between D and E
    EXPECT_EQ(snapPitchMovement(62, -1.0f, dDorian()), -2.0f); // C# between C and D
    EXPECT_EQ(snapPitchMovement(62, 1.00001f, dDorian()), 0.0f) << "float error does not turn it upwards";
}

TEST(PitchMovementSnap, WithoutAKeyOrWithNonsenseTheMovementIsUntouched) {
    EXPECT_EQ(snapPitchMovement(62, 1.37f, PitchKey{}), 1.37f);
    EXPECT_EQ(snapPitchMovement(62, 1.37f, PitchKey{true, 0, 0}), 1.37f);
    EXPECT_EQ(snapPitchMovement(62, 1.0e9f, dDorian()), 1.0e9f);
    EXPECT_TRUE(std::isnan(snapPitchMovement(62, std::nanf(""), dDorian())));
}

TEST(HeldPitch, ASlideKeepsTheNoteItLeftUntilTheCableRests) {
    synth::HeldPitch held;
    held.start(hzOf(60));
    EXPECT_EQ(held.follow(hzOf(60), 1), 60);
    for (int i = 1; i <= 220; ++i) // a 5 ms slide up an octave
        EXPECT_EQ(held.follow(hzOf(60) * std::exp2((float)i / 220.0f), 1), 60);
    EXPECT_EQ(held.follow(hzOf(60) * 2.0f, 1), 72);
}

TEST(HeldPitch, ACableThatNeverRestsIsStillFollowed) {
    synth::HeldPitch held;
    held.start(hzOf(60));
    int note = 60;
    for (int i = 0; i < 2000; ++i) // vibrato around a new note
        note = held.follow(hzOf(67) * (1.0f + 0.005f * std::sin((float)i * 0.01f)), 1);
    EXPECT_EQ(note, 67);
}
