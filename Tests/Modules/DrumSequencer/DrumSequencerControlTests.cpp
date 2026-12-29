// The whole-beat controls and the per-drum amounts: what they do as the pattern plays, and that they never write to it.

#include "DrumSequencerTestSupport.h"
#include <set>

using namespace drumseqtest;

namespace {

std::size_t onsInOneBar(const std::function<void(Rig&)>& setup, int pitch = -1) {
    Rig rig;
    rig.seq.setPatternClip(0, basicBeat());
    setup(rig);
    rig.renderTo(kBar);
    return onsOf(rig.hits, pitch).size();
}

constexpr std::size_t kDrawn = 14; // of basicBeat

} // namespace

TEST(DrumSequencerControls, DensityThinsAddsAndHalfIsAsDrawn) {
    const auto at = [](float density) { return onsInOneBar([&](Rig& r) { r.set(ids::kDensity, density); }); };
    EXPECT_EQ(at(0.0f), 0u);
    EXPECT_LT(at(0.25f), kDrawn);
    EXPECT_GT(at(0.25f), 0u);
    EXPECT_EQ(at(0.5f), kDrawn);
    EXPECT_GT(at(1.0f), kDrawn);
}

TEST(DrumSequencerControls, HalfDensityPlaysTheVelocitiesAsDrawn) {
    Rig rig;
    const auto clip = basicBeat();
    ASSERT_TRUE(rig.seq.setPatternClip(0, clip));
    rig.renderTo(kBar);
    Hits expected;
    for (const auto& note : clip.notes)
        expected.push_back({(juce::int64)std::llround(note.startBeat * kBeat), note.pitch, note.velocity});
    EXPECT_EQ(sorted(onsOf(rig.hits)), sorted(expected));
}

TEST(DrumSequencerControls, ACableMovesDensityForEveryDrum) {
    EXPECT_EQ(onsInOneBar([](Rig& r) { r.cable(ids::kDensity, -0.5f); }), 0u);
    const auto full = onsInOneBar([](Rig& r) { r.set(ids::kDensity, 1.0f); });
    EXPECT_EQ(onsInOneBar([](Rig& r) { r.cable(ids::kDensity, 0.5f); }), full);
    for (const int drum : {kKick, kSnare, kHat}) {
        const auto drawn = onsInOneBar([](Rig&) {}, drum);
        EXPECT_GT(onsInOneBar([](Rig& r) { r.cable(ids::kDensity, 0.5f); }, drum), drawn) << drum;
    }
}

TEST(DrumSequencerControls, ACableReachesChanceSwingAndPattern) {
    EXPECT_EQ(onsInOneBar([](Rig& r) { r.cable(ids::kChance, -1.0f); }), 0u);

    PatternDoc sixteenths;
    for (int i = 0; i < 16; ++i)
        sixteenths.add(i * 0.25, kHat);
    Rig swung;
    ASSERT_TRUE(swung.seq.setPatternClip(0, sixteenths.get()));
    swung.cable(ids::kSwing, 1.0f);
    swung.renderTo(kBeat / 2 + 10);
    EXPECT_EQ(samplesOf(onsOf(swung.hits)), (std::vector<juce::int64>{0, 3 * kBeat / 8, kBeat / 2}))
        << "full swing is a shuffle: the second sixteenth lands three quarters into the pair";

    Rig picked;
    ASSERT_TRUE(picked.seq.setPatternClip(7, sixteenths.get()));
    picked.cable(ids::kPattern, 1.0f);
    picked.renderTo(kBar);
    EXPECT_EQ(onsOf(picked.hits).size(), 16u);
    EXPECT_EQ(picked.seq.getPlayback().pattern, 7);
}

TEST(DrumSequencerControls, VariationChangesHitsFromPassToPass) {
    Rig rig;
    auto bank = synth::DrumSequencerBank::empty(5);
    bank.patterns[0].clip = basicBeat();
    rig.seq.setExtraState(bank.toVar());
    rig.cable(ids::kVariation, 0.8f);
    std::set<std::vector<std::pair<juce::int64, int>>> bars;
    for (int bar = 0; bar < 6; ++bar) {
        const auto from = rig.hits.size();
        const auto start = rig.position;
        rig.renderTo(start + kBar);
        std::vector<std::pair<juce::int64, int>> played;
        for (auto i = from; i < rig.hits.size(); ++i)
            if (rig.hits[i].velocity > 0)
                played.emplace_back(rig.hits[i].sample - start, rig.hits[i].pitch);
        std::sort(played.begin(), played.end());
        bars.insert(played);
    }
    EXPECT_GT(bars.size(), 3u);
}

TEST(DrumSequencerControls, ADrumsOwnAmountsLeaveTheOthersAlone) {
    const auto thin = [](Rig& r) { r.seq.setDrumAmounts(0, kHat, {0.0f, 1.0f}); };
    EXPECT_EQ(onsInOneBar(thin, kHat), 0u);
    EXPECT_EQ(onsInOneBar(thin, kKick), 4u);
    const auto never = [](Rig& r) { r.seq.setDrumAmounts(0, kKick, {0.5f, 0.0f}); };
    EXPECT_EQ(onsInOneBar(never, kKick), 0u);
    EXPECT_EQ(onsInOneBar(never, kHat), 8u);
}

TEST(DrumSequencerControls, NothingThatPlaysChangesTheDrawnPattern) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    const auto before = juce::JSON::toString(rig.seq.getExtraState());
    const int generation = rig.seq.patternGeneration();
    rig.set(ids::kDensity, 0.9f);
    rig.set(ids::kChance, 0.5f);
    rig.set(ids::kVariation, 1.0f);
    rig.set(ids::kSwing, 1.0f);
    rig.cable(ids::kDensity, -0.2f);
    rig.renderTo(3 * kBar);
    EXPECT_EQ(juce::JSON::toString(rig.seq.getExtraState()), before);
    EXPECT_EQ(rig.seq.patternGeneration(), generation);
}

// A control that moves every block may change which hits play and how late, but a hit is decided once.
TEST(DrumSequencerControls, MovingCablesNeitherRepeatNorHangAHit) {
    PatternDoc sixteenths;
    for (int i = 0; i < 16; ++i)
        for (const int drum : {kKick, kHat})
            sixteenths.add(i * 0.25, drum);
    for (const int block : {441, 480, 512}) {
        Rig rig(block);
        ASSERT_TRUE(rig.seq.setPatternClip(0, sixteenths.get()));
        juce::Random random(block);
        rig.renderTo(8 * kBar, [&] {
            rig.cable(ids::kSwing, random.nextFloat());
            rig.cable(ids::kDensity, random.nextFloat() - 0.3f);
        });
        for (const int drum : {kKick, kHat}) {
            const auto ons = samplesOf(onsOf(rig.hits, drum));
            ASSERT_GT(ons.size(), 40u);
            for (std::size_t i = 1; i < ons.size(); ++i)
                EXPECT_GE(ons[i] - ons[i - 1], kBeat / 8 - 1) << "the same hit twice, block " << block;
        }
        rig.set(ids::kRun, 0.0f);
        rig.renderBlock();
        rig.expectNothingHangs();
    }
}

TEST(DrumSequencerControls, PlaybackTellsTheCardWhereItIs) {
    Rig rig;
    ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
    rig.cable(ids::kDensity, 0.25f);
    rig.renderTo(kBar + kBeat);
    const auto playing = rig.seq.getPlayback();
    EXPECT_TRUE(playing.playing);
    EXPECT_EQ(playing.pass, 1);
    EXPECT_NEAR(playing.beat, 1.0, 1.0e-6);
    EXPECT_NEAR(playing.density, 0.75, 1.0e-4);
    rig.set(ids::kRun, 0.0f);
    rig.renderBlock();
    EXPECT_FALSE(rig.seq.getPlayback().playing);
}
