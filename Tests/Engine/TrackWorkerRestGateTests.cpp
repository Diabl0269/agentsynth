// TrackWorkerRestGate: a live block skips the track workers only once the project has been stopped, MIDI-free and
// silent for kQuietSeconds, and anything that could make sound puts the very next block back on them.
#include "AudioEngine/TrackWorkerRestGate.h"
#include <gtest/gtest.h>

namespace {
constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kQuietBlocks = (int)(synth::TrackWorkerRestGate::kQuietSeconds * kRate / kBlock) + 1;

void quietBlocks(synth::TrackWorkerRestGate& gate, int n) {
    for (int i = 0; i < n; ++i)
        gate.noteBlock(false, false, 0.0f, kBlock, kRate);
}
} // namespace

TEST(TrackWorkerRestGateTest, RestsOnlyAfterHalfASecondOfStoppedSilence) {
    synth::TrackWorkerRestGate gate;
    EXPECT_FALSE(gate.atRest(false, false));
    quietBlocks(gate, kQuietBlocks - 2);
    EXPECT_FALSE(gate.atRest(false, false));
    quietBlocks(gate, 2);
    EXPECT_TRUE(gate.atRest(false, false));
}

TEST(TrackWorkerRestGateTest, PlayMidiOrSoundWakeTheWorkersAtOnce) {
    synth::TrackWorkerRestGate gate;
    quietBlocks(gate, kQuietBlocks);
    ASSERT_TRUE(gate.atRest(false, false));
    EXPECT_FALSE(gate.atRest(true, false)) << "Play";
    EXPECT_FALSE(gate.atRest(false, true)) << "a MIDI event";

    gate.noteBlock(false, false, 0.01f, kBlock, kRate); // a tail or a note from the on-screen keyboard
    EXPECT_FALSE(gate.atRest(false, false));
    quietBlocks(gate, kQuietBlocks);
    gate.noteBlock(true, false, 0.0f, kBlock, kRate); // a silent stretch of a playing song still counts as playing
    EXPECT_FALSE(gate.atRest(false, false));
}

TEST(TrackWorkerRestGateTest, AResidueBelowTheQuietPeakStillRests) {
    synth::TrackWorkerRestGate gate;
    for (int i = 0; i < kQuietBlocks; ++i)
        gate.noteBlock(false, false, 0.5f * synth::TrackWorkerRestGate::kQuietPeak, kBlock, kRate);
    EXPECT_TRUE(gate.atRest(false, false));
}
