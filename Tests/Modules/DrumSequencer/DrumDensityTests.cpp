// The Density rule on its own (which hits sound) and the candidates it picks from.

#include "DrumSequencerTestSupport.h"
#include "Timeline/ClipNoteEvents.h"
#include <set>

using namespace drumseqtest;

namespace {

std::set<std::size_t> sounding(const synth::DrumCandidates& c, double density, double variation = 0.0,
                               std::int64_t pass = 0, std::uint32_t seed = 7) {
    std::set<std::size_t> out;
    for (std::size_t i = 0; i < c.hits.size(); ++i)
        if (synth::drumHitSounds(c.hits[i].rule, density, variation, seed, pass))
            out.insert(i);
    return out;
}

const synth::DrumCandidateHit& hitAt(const synth::DrumCandidates& c, int pitch, double beat) {
    for (const auto& hit : c.hits)
        if (hit.pitch == pitch && std::abs(hit.drawnStart - beat) < 1.0e-6)
            return hit;
    ADD_FAILURE() << "no hit on " << pitch << " at " << beat;
    return c.hits.front();
}

} // namespace

TEST(DrumDensity, HalfIsExactlyTheDrawnPattern) {
    const auto c = synth::buildDrumCandidates(basicBeat(), 4.0);
    int added = 0;
    for (const auto& hit : c.hits) {
        added += hit.drawn ? 0 : 1;
        for (const double density : {0.49, 0.5, 0.51})
            EXPECT_EQ(synth::drumHitSounds(hit.rule, density, 0.0, 1, 0), hit.drawn) << hit.pitch << " " << density;
    }
    EXPECT_GT(added, 0);
}

TEST(DrumDensity, ZeroIsSilentAndFullPlaysEverything) {
    const auto c = synth::buildDrumCandidates(basicBeat(), 4.0);
    EXPECT_TRUE(sounding(c, 0.0).empty());
    EXPECT_TRUE(sounding(c, 0.0, 1.0).empty());
    EXPECT_EQ(sounding(c, 1.0).size(), c.hits.size());
}

TEST(DrumDensity, RaisingItOnlyEverAddsHits) {
    const auto c = synth::buildDrumCandidates(basicBeat(), 4.0);
    for (const double variation : {0.0, 0.4, 1.0})
        for (std::int64_t pass = 0; pass < 4; ++pass) {
            std::set<std::size_t> before;
            for (int step = 0; step <= 50; ++step) {
                const auto now = sounding(c, step / 50.0, variation, pass);
                EXPECT_TRUE(std::includes(now.begin(), now.end(), before.begin(), before.end()))
                    << "density " << step / 50.0 << " variation " << variation;
                before = now;
            }
        }
}

TEST(DrumDensity, ThinningDropsQuietOffBeatsFirstAndAccentsLast) {
    PatternDoc p;
    p.add(0.0, kHat, 90);
    p.add(0.25, kHat, 60); // a quiet sixteenth
    p.add(1.0, kHat, 90);
    p.add(1.75, kHat, 124); // an accent, although off the beat
    const auto c = synth::buildDrumCandidates(p.get(), 4.0);
    const double quiet = hitAt(c, kHat, 0.25).rule.threshold, beat = hitAt(c, kHat, 1.0).rule.threshold,
                 down = hitAt(c, kHat, 0.0).rule.threshold, accent = hitAt(c, kHat, 1.75).rule.threshold;
    EXPECT_GT(quiet, beat);
    EXPECT_GT(beat, down);
    EXPECT_GT(down, accent) << "the lowest threshold is dropped last";
}

TEST(DrumDensity, AddedHitsAreQuieterOnEmptyStepsAndOnlyForDrumsThatPlay) {
    PatternDoc p;
    p.add(0.0, kKick, 100);
    p.add(2.0, kKick, 100);
    const auto silent = p.add(1.0, kSnare, 100);
    ASSERT_TRUE(p.doc.setNoteMuted(silent, true));
    const auto c = synth::buildDrumCandidates(p.get(), 4.0);
    int added = 0;
    for (const auto& hit : c.hits) {
        EXPECT_EQ(hit.pitch, kKick) << "a drum that is only muted hits gets nothing added";
        if (hit.drawn)
            continue;
        ++added;
        EXPECT_NE(hit.drawnStart, 0.0);
        EXPECT_NE(hit.drawnStart, 2.0);
        EXPECT_NEAR(hit.drawnStart * 4.0, std::round(hit.drawnStart * 4.0), 1.0e-9) << "on the sixteenth grid";
        EXPECT_LT(c.events[(std::size_t)hit.firstEvent].velocity, 100);
    }
    EXPECT_EQ(added, 7) << "half of the 14 empty steps";
}

TEST(DrumDensity, AMutedOrUnsoloedDrumGetsNoHitsAtAnyDensity) {
    PatternDoc p;
    p.add(0.0, kKick);
    p.add(1.0, kSnare);
    ASSERT_TRUE(p.doc.setClipPitchMuted(p.clip, kKick, true));
    for (const auto& hit : synth::buildDrumCandidates(p.get(), 4.0).hits)
        EXPECT_EQ(hit.pitch, kSnare);
}

TEST(DrumDensity, VariationIsDeterministicAndZeroChangesNothing) {
    const auto c = synth::buildDrumCandidates(basicBeat(), 4.0);
    std::set<std::set<std::size_t>> passes;
    for (std::int64_t pass = 0; pass < 8; ++pass) {
        EXPECT_EQ(sounding(c, 0.5, 0.0, pass), sounding(c, 0.5, 0.0, 0));
        EXPECT_EQ(sounding(c, 0.5, 0.6, pass), sounding(c, 0.5, 0.6, pass));
        passes.insert(sounding(c, 0.5, 0.6, pass));
    }
    EXPECT_GT(passes.size(), 4u) << "the passes must differ from each other";
}

TEST(DrumDensity, MoreVariationKeepsTheHitsItAlreadyChanged) {
    const auto c = synth::buildDrumCandidates(basicBeat(), 4.0);
    const auto drawn = sounding(c, 0.5);
    const auto changedAt = [&](double variation) {
        const auto now = sounding(c, 0.5, variation, 3);
        std::set<std::size_t> changed;
        std::set_symmetric_difference(now.begin(), now.end(), drawn.begin(), drawn.end(),
                                      std::inserter(changed, changed.end()));
        return changed;
    };
    const auto some = changedAt(0.3), more = changedAt(1.0);
    EXPECT_TRUE(std::includes(more.begin(), more.end(), some.begin(), some.end()));
    EXPECT_GT(more.size(), some.size());
}

TEST(DrumDensity, AddedStepsFollowTheHitsAndNeverTheGridOnScreen) {
    PatternDoc straight, triplets;
    straight.add(0.0, kHat);
    straight.add(0.5, kHat);
    triplets.add(0.0, kHat);
    triplets.add(1.0 / 3.0, kHat);
    triplets.add(2.0 / 3.0, kHat);
    EXPECT_DOUBLE_EQ(synth::drumFillStep(straight.get()), 0.25);
    EXPECT_NEAR(synth::drumFillStep(triplets.get()), 1.0 / 6.0, 1.0e-9);

    const auto before = synth::buildDrumCandidates(basicBeat(), 4.0);
    auto viewed = basicBeat();
    viewed.stepsPerBar = 64;
    const auto after = synth::buildDrumCandidates(viewed, 4.0);
    ASSERT_EQ(after.hits.size(), before.hits.size());
    for (std::size_t i = 0; i < before.hits.size(); ++i) {
        EXPECT_EQ(after.hits[i].startBeat, before.hits[i].startBeat);
        EXPECT_EQ(after.hits[i].offBeatCell, before.hits[i].offBeatCell);
        EXPECT_EQ(after.hits[i].rule.threshold, before.hits[i].rule.threshold);
    }
}

TEST(DrumDensity, AFlamAndARollStayOneHit) {
    PatternDoc p;
    p.doc.setNoteRepeat(p.add(1.0, kSnare), 3, true);
    const auto c = synth::buildDrumCandidates(p.get(), 4.0);
    const auto& hit = hitAt(c, kSnare, 1.0);
    EXPECT_EQ(hit.numEvents, 4) << "a grace hit and three repeats";
    EXPECT_LT(hit.startBeat, 1.0) << "it starts with the grace hit";
}

TEST(DrumDensity, CombinedAmountsStayInRange) {
    EXPECT_DOUBLE_EQ(synth::combinedDrumDensity(0.5, 0.5), 0.5);
    EXPECT_DOUBLE_EQ(synth::combinedDrumDensity(0.8, 0.9), 1.0);
    EXPECT_DOUBLE_EQ(synth::combinedDrumDensity(0.2, 0.0), 0.0);
    EXPECT_EQ(synth::combinedDrumChance(100, 1.0, 1.0), 100);
    EXPECT_EQ(synth::combinedDrumChance(80, 0.5, 0.5), 20);
}
