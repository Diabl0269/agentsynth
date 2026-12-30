// Density, Chance and Variation of a drum clip at the Track In: the clip's own settings and the knobs of the Drum Kit
// the track plays choose among the hits the snapshot carries, block by block.
// docs/timeline/drum-machine.md#density-chance-and-variation.

#include "Modules/DrumKit/DrumClipControls.h"
#include "Timeline/DrumCandidates.h"
#include "TimelineMidiSourceTestHelpers.h"
#include <functional>
#include <set>
#include <tuple>

namespace {

constexpr int kKick = 36, kSnare = 38, kHat = 42;
constexpr int kBlocksPerBar = 4 * kSamplesPerBeat / kBlock + 1;

struct Heard {
    std::int64_t sample = 0;
    int pitch = 0;
    int velocity = 0; // 0 = a note-off
    bool operator==(const Heard&) const = default;
};
using Take = std::vector<Heard>;

struct DrumClip : Doc {
    DrumClip()
        : Doc(kMyUuid, 4.0) {
        for (int beat = 0; beat < 4; ++beat)
            add(beat, kKick, beat == 0 ? 127 : 100);
        add(1.0, kSnare, 110);
        add(3.0, kSnare, 110);
        for (int eighth = 0; eighth < 8; ++eighth)
            add(eighth * 0.5, kHat, eighth % 2 == 0 ? 90 : 60);
    }
    synth::NoteId add(double beat, int pitch, int velocity = 100) {
        return doc.addNote(clipId, makeNote(beat, pitch, 0.1, velocity));
    }
    /** As published for a track that plays a kit, or for any other one. */
    std::unique_ptr<TimelineSnapshot> publish(bool playsKit) const {
        return TimelineSnapshot::buildFrom(doc, 4.0, {}, nullptr, [playsKit](const juce::String&) { return playsKit; });
    }
    const synth::Clip& clip() const { return *doc.getClip(clipId); }
};

/** Plays `bars` passes of the clip with the kit's two values as `kit` has them. */
Take play(const TimelineSnapshot& snapshot, const synth::DrumClipControls::Ptr& kit, int bars = 4, int block = kBlock,
          const std::function<void(int)>& beforeBlock = {}) {
    Harness h;
    if (kit != nullptr)
        h.module.linkDrumKits({kit});
    h.transport.setLoop(0.0, 4.0, true);
    h.transport.play();
    Take out;
    std::int64_t position = 0;
    for (int i = 0; position < (std::int64_t)bars * 4 * kSamplesPerBeat; ++i) {
        const int samples = (int)std::min<std::int64_t>(block, (std::int64_t)bars * 4 * kSamplesPerBeat - position);
        if (beforeBlock)
            beforeBlock(i);
        for (const auto& e : h.renderBlock(&snapshot, samples))
            out.push_back({position + e.sample, e.pitch, e.isNoteOn ? e.velocity : 0});
        position += samples;
    }
    return out;
}

synth::DrumClipControls::Ptr controls(float density, float variation = 0.0f) {
    synth::DrumClipControls::Ptr kit = new synth::DrumClipControls();
    kit->density = density;
    kit->variation = variation;
    return kit;
}

int hits(const Take& take, int pitch = -1) {
    return (int)std::count_if(take.begin(), take.end(),
                              [pitch](const Heard& h) { return h.velocity > 0 && (pitch < 0 || h.pitch == pitch); });
}

std::set<std::pair<std::int64_t, int>> places(const Take& take) {
    std::set<std::pair<std::int64_t, int>> out;
    for (const auto& h : take)
        if (h.velocity > 0)
            out.insert({h.sample, h.pitch});
    return out;
}

} // namespace

// The rule that keeps old songs: at 50% and 0% the kit track plays, event for event, what a plain track does.
TEST(TimelineMidiSourceDrumClip, WithEveryAmountAtItsDefaultAKitTrackPlaysExactlyWhatAPlainOneDoes) {
    DrumClip d;
    ASSERT_TRUE(d.doc.setClipSwing(d.clipId, 0.62));
    ASSERT_TRUE(d.doc.setClipHumanise(d.clipId, 0.4));
    ASSERT_TRUE(d.doc.setNoteRepeat(d.add(2.75, kSnare), 3, false));
    ASSERT_TRUE(d.doc.setNoteChance(d.add(3.75, kSnare), 50));
    ASSERT_TRUE(d.doc.setClipRowLength(d.clipId, kHat, 6));
    const auto plain = d.publish(false), kit = d.publish(true);
    EXPECT_TRUE(plain->drumHits.empty()) << "a clip that needs no choice carries none";
    EXPECT_GT(kit->notes.size(), plain->notes.size()) << "the kit track also carries the hits the knobs may add";
    ASSERT_TRUE(kit->selfCheck());
    for (const int block : {512, 441}) {
        const auto expected = play(*plain, nullptr, 8, block);
        ASSERT_GT(hits(expected), 50);
        EXPECT_EQ(play(*kit, controls(0.5f), 8, block), expected);
        EXPECT_EQ(play(*kit, nullptr, 8, block), expected) << "before a kit is linked";
    }
}

TEST(TimelineMidiSourceDrumClip, TheKitsDensityThinsAndAddsWithoutTouchingTheClip) {
    DrumClip d;
    const auto before = d.clip().notes;
    const auto snapshot = d.publish(true);
    const auto drawn = places(play(*snapshot, controls(0.5f)));
    const auto less = places(play(*snapshot, controls(0.2f)));
    const auto more = places(play(*snapshot, controls(0.8f)));
    EXPECT_LT(less.size(), drawn.size());
    EXPECT_GT(more.size(), drawn.size());
    EXPECT_TRUE(std::includes(drawn.begin(), drawn.end(), less.begin(), less.end())) << "thinning only drops";
    EXPECT_TRUE(std::includes(more.begin(), more.end(), drawn.begin(), drawn.end())) << "adding only adds";
    EXPECT_TRUE(play(*snapshot, controls(0.0f)).empty()) << "0% is silent";
    EXPECT_EQ(d.clip().notes.size(), before.size());
}

TEST(TimelineMidiSourceDrumClip, EveryChosenHitGetsItsNoteOffAndNothingElseSounds) {
    DrumClip d;
    ASSERT_TRUE(d.doc.setNoteRepeat(d.add(2.75, kSnare), 3, false));
    const auto snapshot = d.publish(true);
    const auto kit = controls(0.5f);
    std::map<int, int> held;
    // The knob moves on every block, also between the repeats of one roll.
    for (const auto& h : play(*snapshot, kit, 8, 64, [&](int i) { kit->density = (float)((i * 37) % 101) / 100.0f; })) {
        held[h.pitch] += h.velocity > 0 ? 1 : -1;
        ASSERT_GE(held[h.pitch], 0);
        ASSERT_LE(held[h.pitch], 1);
    }
    for (const auto& [pitch, count] : held)
        EXPECT_EQ(count, 0) << pitch;
}

// A roll is one hit: its repeats sound together or not at all, whatever the knob does between them.
TEST(TimelineMidiSourceDrumClip, ARollIsKeptOrDroppedWhole) {
    DrumClip d;
    const auto roll = d.add(2.5, 50);
    ASSERT_TRUE(d.doc.setNoteRepeat(roll, 4, false));
    const auto snapshot = d.publish(true);
    const auto kit = controls(0.5f);
    const auto whole = hits(play(*snapshot, controls(0.5f), 1), 50);
    ASSERT_GT(whole, 1);
    int kept = 0, dropped = 0;
    for (int phase = 0; phase < 8; ++phase) {
        const auto take =
            play(*snapshot, kit, 1, 256, [&](int i) { kit->density = (i + phase) % 8 < 4 ? 0.5f : 0.0f; });
        const int heard = hits(take, 50);
        EXPECT_TRUE(heard == 0 || heard == whole) << heard << " of " << whole << " repeats at phase " << phase;
        (heard == 0 ? dropped : kept)++;
    }
    EXPECT_GT(kept, 0);
    EXPECT_GT(dropped, 0);
}

// Only the final sum is clamped: a clip at 100% with the knob at 50% and a cable of -80% ends at 20%.
TEST(TimelineMidiSourceDrumClip, TheClipsDensityTheKnobAndTheCableAddUpBeforeTheClamp) {
    DrumClip own, plain;
    for (const int pitch : {kKick, kSnare, kHat})
        ASSERT_TRUE(own.doc.setClipRowDensity(own.clipId, pitch, 1.0));
    const auto summed = places(play(*own.publish(true), controls(0.5f - 0.8f)));
    const auto direct = places(play(*plain.publish(true), controls(0.2f)));
    EXPECT_EQ(summed, direct);
    EXPECT_FALSE(summed.empty());
}

TEST(TimelineMidiSourceDrumClip, ADrumsOwnDensityAndChanceReachThatDrumAloneOnAnyTrack) {
    DrumClip d;
    const auto drawn = play(*d.publish(false), nullptr);
    ASSERT_TRUE(d.doc.setClipRowDensity(d.clipId, kHat, 0.0));
    const auto noHats = play(*d.publish(false), nullptr);
    EXPECT_EQ(hits(noHats, kHat), 0);
    EXPECT_EQ(hits(noHats, kKick), hits(drawn, kKick));
    EXPECT_EQ(hits(noHats, kSnare), hits(drawn, kSnare));

    ASSERT_TRUE(d.doc.setClipRowDensity(d.clipId, kHat, 0.5));
    ASSERT_TRUE(d.doc.setClipRowChance(d.clipId, kHat, 0.5));
    const auto some = play(*d.publish(false), nullptr, 32);
    const double share = hits(some, kHat) / (32.0 * 8.0);
    EXPECT_NEAR(share, 0.5, 0.15);
    EXPECT_EQ(hits(some, kKick), 32 * 4);
}

TEST(TimelineMidiSourceDrumClip, VariationSwapsHitsFromPassToPassAndTheSameSongAlwaysPlaysTheSame) {
    DrumClip d;
    ASSERT_TRUE(d.doc.setClipVariation(d.clipId, 0.6));
    const auto snapshot = d.publish(false);
    const auto take = play(*snapshot, nullptr, 8);
    EXPECT_EQ(play(*snapshot, nullptr, 8), take);
    std::set<std::set<std::pair<std::int64_t, int>>> bars;
    constexpr std::int64_t bar = 4 * kSamplesPerBeat;
    for (int i = 0; i < 8; ++i) {
        std::set<std::pair<std::int64_t, int>> one;
        for (const auto& [sample, pitch] : places(take))
            if (sample / bar == i)
                one.insert({sample % bar, pitch});
        bars.insert(one);
    }
    EXPECT_GT(bars.size(), 1u) << "not every pass is the same";
    // The knob alone does it too, and the two add up.
    DrumClip plain;
    EXPECT_NE(places(play(*plain.publish(true), controls(0.5f, 0.6f), 8)),
              places(play(*plain.publish(true), controls(0.5f), 8)));
}

TEST(TimelineMidiSourceDrumClip, AuditionedNotesAreNeverThinned) {
    DrumClip d;
    const auto snapshot = d.publish(true);
    Harness h;
    h.module.linkDrumKits({controls(0.0f)});
    ASSERT_TRUE(h.module.pushAuditionNote(kSnare, 100, true));
    const auto events = h.renderBlock(snapshot.get());
    ASSERT_EQ(events.size(), 1u);
    EXPECT_TRUE(events[0].isNoteOn);
    EXPECT_EQ(events[0].pitch, kSnare);
}

// The grid's marks and the sound answer from the same hits: every hit heard on a pass is one the display counts as
// sounding, and no other.
TEST(TimelineMidiSourceDrumClip, TheHitsTheGridMarksAreTheOnesThatSound) {
    DrumClip d;
    ASSERT_TRUE(d.doc.setClipVariation(d.clipId, 0.3));
    ASSERT_TRUE(d.doc.setClipRowDensity(d.clipId, kKick, 0.7));
    const auto kit = controls(0.65f, 0.2f);
    const auto take = places(play(*d.publish(true), kit, 4));
    const auto shown = synth::drumClipHits(d.clip(), 4.0, nullptr);
    std::set<std::pair<std::int64_t, int>> marked;
    for (int pass = 0; pass < 4; ++pass)
        for (const auto& hit : shown.hits) {
            const double own = hit.pitch == kKick ? 0.7 : 0.5;
            if (synth::drumHitSounds(hit.rule, synth::combinedDrumDensity(own, (double)kit->density.load()),
                                     0.3 + (double)kit->variation.load(), synth::drumClipSeed(d.clipId), pass))
                marked.insert({std::llround((pass * 4.0 + hit.startBeat) * kSamplesPerBeat), hit.pitch});
        }
    EXPECT_EQ(marked, take);
}

TEST(TimelineMidiSourceDrumClip, TheReadoutTellsWhatTheKnobsAndThePassAreNow) {
    DrumClip d;
    const auto snapshot = d.publish(true);
    Harness h;
    h.module.linkDrumKits({controls(0.8f, 0.25f)});
    h.transport.setLoop(0.0, 4.0, true);
    h.transport.play();
    h.renderBlock(snapshot.get());
    EXPECT_NEAR(h.module.drumBeatNow().density, 0.8, 1.0e-6);
    EXPECT_NEAR(h.module.drumBeatNow().variation, 0.25, 1.0e-6);
    EXPECT_EQ(h.module.drumBeatNow().pass, 0);
    h.renderBlocks(snapshot.get(), kBlocksPerBar + 1);
    EXPECT_EQ(h.module.drumBeatNow().pass, 1);
}
