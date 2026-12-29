// When the Drum Sequencer's notes sound: on its own BPM, with the transport, across pattern changes and loop wraps, and
// that every way of stopping releases every note.

#include "DrumSequencerTestSupport.h"

using namespace drumseqtest;

namespace {

synth::Clip single(int pitch, double beat, double lengthBeats, double noteLength = 0.1) {
    PatternDoc p(lengthBeats);
    p.add(beat, pitch, 100, noteLength);
    return p.get();
}

using Samples = std::vector<juce::int64>;

} // namespace

TEST(DrumSequencerPlayback, PlaysWithTheSongStoppedAtItsOwnBpm) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.renderTo(2 * kBar);
    EXPECT_EQ(samplesOf(onsOf(rig.hits, kKick)),
              (Samples{0, kBeat, 2 * kBeat, 3 * kBeat, kBar, kBar + kBeat, kBar + 2 * kBeat, kBar + 3 * kBeat}));
    EXPECT_EQ(onsOf(rig.hits, kHat).size(), 16u);

    Rig fast;
    ASSERT_TRUE(fast.seq.setPatternClip(0, basicBeat()));
    fast.set(ids::kBpm, 240.0f);
    fast.renderTo(kBeat);
    EXPECT_EQ(samplesOf(onsOf(fast.hits, kKick)), (Samples{0, kBeat / 2}));
}

TEST(DrumSequencerPlayback, SeveralDrumsSoundOnOneStep) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.renderTo(kBeat + 100);
    int together = 0;
    for (const auto& hit : onsOf(rig.hits))
        together += hit.sample == kBeat ? 1 : 0;
    EXPECT_EQ(together, 3) << "kick, snare and hat on beat 2";
}

TEST(DrumSequencerPlayback, RunOffIsSilentEvenWithFollowTransportOn) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.set(ids::kRun, 0.0f);
    rig.follow();
    rig.transport.play();
    rig.renderTo(kBar);
    EXPECT_TRUE(rig.hits.empty());
}

TEST(DrumSequencerPlayback, FollowsTheTransportAndItsTempo) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.follow();
    rig.set(ids::kBpm, 240.0f); // ignored while following
    rig.renderTo(kBeat);
    EXPECT_TRUE(rig.hits.empty()) << "a stopped transport plays nothing";
    ASSERT_TRUE(rig.transport.setBpm(60.0));
    rig.transport.locateBeat(6.5); // half way through the pattern's second pass
    rig.transport.play();
    const auto start = rig.position;
    rig.renderTo(start + 4 * kBeat);
    EXPECT_EQ(samplesOf(onsOf(rig.hits, kKick)), (Samples{start + kBeat, start + 3 * kBeat}));
    EXPECT_EQ(onsOf(rig.hits, kSnare).size(), 1u) << "beat 8 is the pattern's fourth";
}

TEST(DrumSequencerPlayback, FollowsATempoChangeInsideTheSong) {
    for (const int block : {441, 512}) {
        Rig rig(block);
        ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
        rig.follow();
        synth::TempoChange change;
        change.bar = 1;
        change.bpm = 60.0;
        synth::TempoChangeList changes;
        changes.items[0] = change;
        changes.count = 1;
        ASSERT_TRUE(rig.transport.setTempoChanges(changes));
        rig.transport.play();
        rig.renderTo(kBar + 8 * kBeat);
        const auto kicks = samplesOf(onsOf(rig.hits, kKick));
        ASSERT_EQ(kicks.size(), 8u) << "block " << block;
        for (int i = 0; i < 4; ++i) {
            EXPECT_NEAR((double)kicks[(std::size_t)i], i * kBeat, 1.0);
            EXPECT_NEAR((double)kicks[(std::size_t)i + 4], kBar + i * 2 * kBeat, block)
                << "a block that holds the change plays at its average tempo";
        }
    }
}

TEST(DrumSequencerPlayback, ANewPatternStartsWhereTheOldOneEnds) {
    for (const int block : {512, 500, 441}) { // 500 puts the loop end exactly on a block edge
        Rig rig(block);
        ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
        ASSERT_TRUE(rig.seq.setPatternClip(1, single(60, 0.0, 3.0)));
        rig.renderTo(kBeat);
        rig.set(ids::kPattern, 2.0f);
        rig.renderTo(kBar + 5 * kBeat);
        EXPECT_EQ(onsOf(rig.hits, kKick).size(), 4u) << "the old pattern plays to its end, block " << block;
        EXPECT_EQ(samplesOf(onsOf(rig.hits, 60)), (Samples{kBar, kBar + 3 * kBeat})) << "block " << block;
        EXPECT_EQ(rig.seq.getPlayback().pattern, 1);

        const auto back = rig.position;
        rig.set(ids::kPattern, 1.0f);
        rig.renderTo(back + 4 * kBeat);
        const auto kicks = samplesOf(onsOf(rig.hits, kKick));
        ASSERT_GE(kicks.size(), 5u);
        EXPECT_EQ(kicks[4], kBar + 6 * kBeat) << "from the end of the three-beat pattern, block " << block;
    }
}

TEST(DrumSequencerPlayback, APatternOf256StepsPlaysToItsLastStep) {
    PatternDoc p(64.0);
    p.add(0.0, kKick);
    p.add(63.75, kSnare);
    Rig rig(4096);
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    EXPECT_DOUBLE_EQ(rig.seq.getPattern(0).clip.lengthBeats, 64.0);
    rig.renderTo(64 * kBeat + 100);
    EXPECT_EQ(samplesOf(onsOf(rig.hits, kSnare)), (Samples{63 * kBeat + 3 * kBeat / 4}));
    EXPECT_EQ(samplesOf(onsOf(rig.hits, kKick)), (Samples{0, 64 * kBeat}));
}

TEST(DrumSequencerPlayback, ATransportLoopWrapRestartsEachHitOnceAndCountsPasses) {
    for (const double bpm : {120.0, 133.0})
        for (const double loopStart : {0.0, 4.0})
            for (const int block : {512, 441, 480, 500}) {
                PatternDoc p;
                p.add(0.0, kKick, 100, 4.0); // held to the very end of the pattern
                const auto second = p.add(1.0, kSnare);
                ASSERT_TRUE(p.doc.setNoteCondition(second, 2, 2));
                Rig rig(block);
                ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
                rig.follow();
                rig.transport.setBpm(bpm);
                rig.transport.setLoop(loopStart, loopStart + 4.0, true);
                rig.transport.locateBeat(loopStart);
                rig.transport.play();
                const double beat = 60.0 / bpm * kRate;
                rig.renderTo((juce::int64)(15.5 * beat));
                const auto kicks = samplesOf(onsOf(rig.hits, kKick));
                const auto where =
                    juce::String(bpm) + " bpm, loop from " + juce::String(loopStart) + ", block " + juce::String(block);
                ASSERT_EQ(kicks.size(), 4u) << where;
                for (int i = 0; i < 4; ++i)
                    EXPECT_NEAR((double)kicks[(std::size_t)i], 4.0 * i * beat, 3.0) << where;
                const auto snares = samplesOf(onsOf(rig.hits, kSnare));
                // Pass numbers count from the song's start, so a loop over the second bar starts on pass 2 of 2.
                const int first = loopStart > 0.0 ? 0 : 1;
                ASSERT_EQ(snares.size(), 2u) << where;
                EXPECT_NEAR((double)snares[0], (4.0 * first + 1.0) * beat, 3.0) << where;
                EXPECT_NEAR((double)snares[1], (4.0 * first + 9.0) * beat, 3.0) << where;
                EXPECT_LE(rig.numHeld(), 1) << where;
                rig.transport.stop();
                rig.renderBlock();
                rig.expectNothingHangs();
            }
}

TEST(DrumSequencerPlayback, EditingWhileANoteSoundsKeepsThePlaceAndTheNote) {
    PatternDoc p;
    p.add(0.0, kKick, 100, 2.0);
    p.add(3.0, kSnare);
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.renderTo(kBeat);
    p.add(2.5, kHat);
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.renderTo(kBeat + 5000);
    rig.seq.setDrumAmounts(0, kSnare, {0.6f, 1.0f});
    rig.renderTo(kBar);
    EXPECT_EQ(sorted(rig.hits), (Hits{{0, kKick, 100},
                                      {2 * kBeat, kKick, 0},
                                      {2 * kBeat + kBeat / 2, kHat, 100},
                                      {2 * kBeat + kBeat / 2 + kBeat / 10, kHat, 0},
                                      {3 * kBeat, kSnare, 100},
                                      {3 * kBeat + kBeat / 10, kSnare, 0}}));
}

TEST(DrumSequencerPlayback, ShorteningThePlayingPatternHangsNothing) {
    PatternDoc p(8.0);
    p.add(5.0, kKick, 100, 2.0);
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.renderTo(5 * kBeat + 1000);
    EXPECT_EQ(rig.numHeld(), 1);
    ASSERT_TRUE(rig.seq.setPatternClip(0, single(kSnare, 0.0, 1.0)));
    rig.renderTo(8 * kBeat - 100);
    rig.expectNothingHangs();
    EXPECT_EQ(onsOf(rig.hits, kSnare).size(), 2u) << "beats 6 and 7";
}

// Every way of going quiet with a note down.
class DrumSequencerStops : public ::testing::TestWithParam<int> {};

TEST_P(DrumSequencerStops, ReleaseEveryHeldNote) {
    Rig rig;
    PatternDoc p;
    p.add(0.0, kKick, 100, 4.0);
    p.add(0.0, kSnare, 100, 3.0);
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.follow();
    rig.transport.play();
    rig.renderTo(kBeat);
    ASSERT_EQ(rig.numHeld(), 2);
    switch (GetParam()) {
    case 0:
        rig.set(ids::kRun, 0.0f);
        break;
    case 1:
        rig.transport.stop();
        break;
    case 2:
        rig.seq.setBypassed(true);
        break;
    case 3:
        rig.transport.locateBeat(1.5);
        break;
    case 4: // a device restart at another rate and block size, with Run going off while it was down
        rig.seq.prepareToPlay(96000.0, 128);
        rig.set(ids::kRun, 0.0f);
        break;
    case 5:
        rig.seq.prepareToPlay(kRate, rig.block);
        rig.transport.locateBeat(1.0);
        break;
    case 6:
        rig.set(ids::kSync, 0.0f); // to its own clock, which starts the pattern again
        break;
    default:
        FAIL();
    }
    const auto events = rig.renderBlock();
    ASSERT_GE(events.size(), 2u);
    EXPECT_EQ(events[0].velocity, 0);
    EXPECT_EQ(events[1].velocity, 0);
    EXPECT_EQ(rig.strayOffs, 0);
    EXPECT_EQ(rig.numHeld(), GetParam() == 6 ? 2 : 0);
}

INSTANTIATE_TEST_SUITE_P(All, DrumSequencerStops, ::testing::Range(0, 7));

TEST(DrumSequencerPlayback, MutingADrumWhileItSoundsLetsItEndAndStartsItNoMore) {
    PatternDoc p;
    p.add(0.0, kKick, 100, 2.0);
    p.add(0.0, kSnare, 100, 2.0);
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.renderTo(kBeat);
    auto muted = p.get();
    muted.mutedPitches = {kKick};
    ASSERT_TRUE(rig.seq.setPatternClip(0, muted));
    rig.renderTo(kBar - 100);
    rig.expectNothingHangs();
    rig.renderTo(2 * kBar);
    EXPECT_EQ(onsOf(rig.hits, kKick).size(), 1u);
    EXPECT_EQ(onsOf(rig.hits, kSnare).size(), 2u);
}

TEST(DrumSequencerPlayback, ARestartAtAnotherRateKeepsTheTempo) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.renderTo(kBeat / 2);
    rig.seq.prepareToPlay(96000.0, 256);
    rig.block = 256;
    const auto start = rig.position;
    rig.renderTo(start + 2 * kBeat + 10);
    const auto kicks = samplesOf(onsOf(rig.hits, kKick));
    ASSERT_EQ(kicks.size(), 3u);
    EXPECT_EQ(kicks[1], start);
    EXPECT_EQ(kicks[2], start + 2 * kBeat) << "a beat is twice as many samples at 96 kHz";
}

TEST(DrumSequencerPlayback, TheBlockSizeNeverMovesAHit) {
    const auto play = [](int block, bool follow) {
        Rig rig(block);
        auto bank = synth::DrumSequencerBank::empty(99);
        bank.patterns[0].clip = basicBeat();
        rig.seq.setExtraState(bank.toVar());
        rig.set(ids::kDensity, 0.8f);
        rig.set(ids::kVariation, 0.5f);
        rig.set(ids::kChance, 0.7f);
        rig.set(ids::kSwing, 0.4f);
        if (follow) {
            rig.follow();
            rig.transport.play();
        }
        rig.renderTo(4 * kBar + 100);
        return sorted(rig.hits);
    };
    for (const bool follow : {false, true}) {
        const auto reference = play(512, follow);
        ASSERT_GT(reference.size(), 40u);
        for (const int block : {32, 441, 480, 4096}) {
            const auto other = play(block, follow);
            ASSERT_EQ(other.size(), reference.size()) << "block " << block;
            for (std::size_t i = 0; i < other.size(); ++i) {
                EXPECT_EQ(other[i].pitch, reference[i].pitch);
                EXPECT_EQ(other[i].velocity, reference[i].velocity);
                EXPECT_NEAR((double)other[i].sample, (double)reference[i].sample, 1.0) << "block " << block;
            }
        }
    }
}
