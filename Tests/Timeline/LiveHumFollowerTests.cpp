// LiveHumFollowerTests.cpp -- the causal note follower behind the live hum monitor, on synthetic hums (HumSynth.h).
// Every case would fail with the follower absent or wrong: it asserts the note edges the voice should produce, when
// they arrive, and that nothing allocates or differs with the block size.
#include "../Modules/Filter/AllocationCounter.h"
#include "HumSynth.h"
#include "Music/MusicalScale.h"
#include "Music/SongKey.h"
#include "Timeline/Melody/LiveHumFollower.h"
#include "Timeline/Melody/MelodyQuantize.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

using namespace synth::melody;

namespace {

struct Edge {
    long long sample = 0; // absolute input sample
    bool noteOn = false;
    int pitch = 0;
    int velocity = 0;
    bool operator==(const Edge& other) const {
        return sample == other.sample && noteOn == other.noteOn && pitch == other.pitch && velocity == other.velocity;
    }
};

// Feeds `audio` in blocks of `block` samples (0 = one block for everything) and returns every edge with its absolute
// sample position.
std::vector<Edge> follow(LiveHumFollower& follower, const std::vector<float>& audio, int block,
                         const std::int8_t* table = nullptr) {
    std::vector<Edge> edges;
    LiveNoteEvent events[64];
    const int total = (int)audio.size();
    const int step = block > 0 ? block : total;
    for (int position = 0; position < total; position += step) {
        const int n = std::min(step, total - position);
        const int count = follower.process(audio.data() + position, n, table, events, 64);
        for (int i = 0; i < count; ++i)
            edges.push_back(
                {(long long)position + events[i].sampleOffset, events[i].noteOn, events[i].pitch, events[i].velocity});
    }
    return edges;
}

std::vector<Edge> followNew(const std::vector<float>& audio, double rate, int block,
                            const std::int8_t* table = nullptr) {
    LiveHumFollower follower;
    follower.prepare(rate);
    return follow(follower, audio, block, table);
}

std::vector<int> onPitches(const std::vector<Edge>& edges) {
    std::vector<int> pitches;
    for (const auto& edge : edges)
        if (edge.noteOn)
            pitches.push_back(edge.pitch);
    return pitches;
}

int offCount(const std::vector<Edge>& edges) {
    return (int)std::count_if(edges.begin(), edges.end(), [](const Edge& e) { return !e.noteOn; });
}

humsynth::Spec melody(std::vector<int> notes, double rate) {
    humsynth::Spec spec;
    spec.notes = std::move(notes);
    spec.sampleRate = rate;
    return spec;
}

float rmsOf(const std::vector<float>& audio, size_t from, size_t to) {
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += (double)audio[i] * audio[i];
    return (float)std::sqrt(sum / (double)(to - from));
}

void scaleTo(std::vector<float>& audio, size_t from, size_t to, float rms) {
    const float gain = rms / rmsOf(audio, from, to);
    for (auto& v : audio)
        v *= gain;
}

} // namespace

TEST(LiveHumFollowerTests, TheFirstNoteStartsWithinAHundredMillisecondsOfTheHum) {
    for (const double rate : {44100.0, 48000.0}) {
        auto spec = melody({62}, rate);
        spec.leadSec = 0.25;
        spec.scoopSec = 0.0;
        spec.noteSec = 0.6;
        const auto edges = followNew(humsynth::render(spec), rate, 128);
        ASSERT_FALSE(edges.empty()) << rate;
        ASSERT_TRUE(edges.front().noteOn);
        const double latencyMs = ((double)edges.front().sample / rate - spec.leadSec) * 1000.0;
        std::cout << "onset latency at " << rate << " Hz: " << latencyMs << " ms\n";
        EXPECT_GT(latencyMs, 0.0) << "a note cannot start before the voice does";
        EXPECT_LE(latencyMs, 100.0) << rate;
        EXPECT_EQ(edges.front().pitch, 62);
    }
}

TEST(LiveHumFollowerTests, AScoopedFirstNoteStartsSoonAndIsOneNote) {
    for (const double rate : {44100.0, 48000.0}) {
        auto spec = melody({60}, rate); // the default scoop: 80 ms up from a semitone below
        spec.leadSec = 0.25;
        spec.noteSec = 0.8;
        const auto edges = followNew(humsynth::render(spec), rate, 256);
        ASSERT_EQ(onPitches(edges).size(), 1u) << rate;
        const double latencyMs = ((double)edges.front().sample / rate - spec.leadSec) * 1000.0;
        std::cout << "scooped onset latency at " << rate << " Hz: " << latencyMs << " ms\n";
        EXPECT_LE(latencyMs, 150.0);
        EXPECT_EQ(offCount(edges), 1);
    }
}

TEST(LiveHumFollowerTests, AThreeNoteMelodyGivesExactlyThreeNotesOnTheSungPitches) {
    for (const double rate : {44100.0, 48000.0}) {
        const auto edges = followNew(humsynth::render(melody({60, 64, 67}, rate)), rate, 256);
        EXPECT_EQ(onPitches(edges), (std::vector<int>{60, 64, 67})) << rate;
        EXPECT_EQ(offCount(edges), 3) << "every note ends once";
        for (size_t i = 0; i + 1 < edges.size(); ++i)
            EXPECT_LE(edges[i].sample, edges[i + 1].sample) << "edges come in time order";
    }
}

TEST(LiveHumFollowerTests, VibratoAndAScoopDoNotAddNotes) {
    for (const double centsOffset : {0.0, 50.0, -50.0}) { // 50 cents is the worst case: halfway between two notes
        auto spec = melody({62}, 44100.0);
        spec.noteSec = 1.5;
        spec.vibCents = 40.0; // +-0.4 semitone
        spec.vibHz = 5.0;
        spec.detuneCents = 0.0;
        spec.centsOffset = centsOffset;
        const auto edges = followNew(humsynth::render(spec), 44100.0, 512);
        EXPECT_EQ(onPitches(edges).size(), 1u) << "offset " << centsOffset;
        EXPECT_EQ(offCount(edges), 1) << "offset " << centsOffset;
    }
}

TEST(LiveHumFollowerTests, ASnapTableLandsEveryNoteOnTheScale) {
    const synth::MusicalScale cMajor = synth::makeScale(0, synth::scalePresetIndex("Major"));
    const auto table = cMajor.snapTable();
    const auto spec = melody({61, 63, 66, 68}, 44100.0); // all off the scale
    const auto edges = followNew(humsynth::render(spec), 44100.0, 256, table.data());
    const auto pitches = onPitches(edges);
    ASSERT_EQ(pitches.size(), 4u);
    for (const int pitch : pitches)
        EXPECT_TRUE(cMajor.contains(pitch)) << pitch;
    EXPECT_EQ(offCount(edges), 4);
}

TEST(LiveHumFollowerTests, AsSungKeepsTheSemitonesTheSnapTableWouldMove) {
    const auto edges = followNew(humsynth::render(melody({61, 63, 66}, 44100.0)), 44100.0, 256);
    EXPECT_EQ(onPitches(edges), (std::vector<int>{61, 63, 66}));
}

TEST(LiveHumFollowerTests, ReleaseOwesExactlyOneNoteOff) {
    auto spec = melody({60}, 44100.0);
    spec.noteSec = 1.0;
    const auto audio = humsynth::render(spec);
    LiveHumFollower follower;
    follower.prepare(44100.0);
    LiveNoteEvent events[8];
    const int half = (int)audio.size() / 2;
    int count = follower.process(audio.data(), half, nullptr, events, 8);
    ASSERT_EQ(count, 1);
    ASSERT_TRUE(events[0].noteOn);
    EXPECT_EQ(follower.soundingPitch(), 60);

    count = follower.release(17, events, 8);
    ASSERT_EQ(count, 1);
    EXPECT_FALSE(events[0].noteOn);
    EXPECT_EQ(events[0].pitch, 60);
    EXPECT_EQ(events[0].sampleOffset, 17);
    EXPECT_EQ(follower.soundingPitch(), -1);
    EXPECT_EQ(follower.release(18, events, 8), 0) << "nothing is owed twice";

    follower.reset();
    EXPECT_EQ(follower.soundingPitch(), -1);
}

TEST(LiveHumFollowerTests, TheEdgesAreTheSameWhateverTheBlockSize) {
    const auto audio = humsynth::render(melody({60, 62, 64, 62}, 48000.0));
    const auto reference = followNew(audio, 48000.0, 0);
    ASSERT_EQ(onPitches(reference).size(), 4u);
    for (const int block : {32, 64, 256, 512, 1024})
        EXPECT_EQ(followNew(audio, 48000.0, block), reference) << "block " << block;
}

TEST(LiveHumFollowerTests, ProcessAndReleaseAllocateNothing) {
    const auto audio = humsynth::render(melody({60, 64, 67}, 48000.0));
    LiveHumFollower follower;
    follower.prepare(48000.0);
    LiveNoteEvent events[16];
    int total = 0;
    {
        synth::test::AllocationScope scope;
        for (size_t position = 0; position + 512 <= audio.size(); position += 512)
            total += follower.process(audio.data() + position, 512, nullptr, events, 16);
        total += follower.release(0, events, 16);
        follower.reset();
        EXPECT_EQ(scope.count(), 0);
    }
    EXPECT_GT(total, 3) << "the hum was actually followed";
}

TEST(LiveHumFollowerTests, AQuietHumStillTracksAndOneBelowTheGateDoesNot) {
    auto spec = melody({60, 64}, 44100.0);
    auto audio = humsynth::render(spec);
    scaleTo(audio, (size_t)(0.1 * 44100.0), (size_t)(0.7 * 44100.0), std::pow(10.0f, -40.0f / 20.0f));
    EXPECT_EQ(onPitches(followNew(audio, 44100.0, 256)), (std::vector<int>{60, 64})) << "-40 dBFS";

    scaleTo(audio, (size_t)(0.1 * 44100.0), (size_t)(0.7 * 44100.0), std::pow(10.0f, -50.0f / 20.0f));
    EXPECT_EQ(onPitches(followNew(audio, 44100.0, 256)), (std::vector<int>{60, 64})) << "-50 dBFS";

    scaleTo(audio, (size_t)(0.1 * 44100.0), (size_t)(0.7 * 44100.0), std::pow(10.0f, -65.0f / 20.0f));
    EXPECT_TRUE(followNew(audio, 44100.0, 256).empty()) << "-65 dBFS is room, not a voice";
}

TEST(LiveHumFollowerTests, SilenceAndNoiseGiveNoNotes) {
    const std::vector<float> silence(44100 * 2, 0.0f);
    EXPECT_TRUE(followNew(silence, 44100.0, 256).empty());

    humsynth::PortableGauss gauss(7);
    std::vector<float> noise(44100 * 3);
    for (auto& v : noise)
        v = (float)(0.03 * gauss());
    EXPECT_TRUE(followNew(noise, 44100.0, 256).empty());
}

// Regression test for FRO2392: a legato scale lost both half steps (E to F, B to C) because the sung centre glided
// after the voice, so C D E F G A B C was heard as six notes and suggested E minor.
TEST(LiveHumFollowerTests, ALegatoScaleKeepsItsHalfStepsAndSuggestsItsKey) {
    const std::vector<int> scale{60, 62, 64, 65, 67, 69, 71, 72};
    for (const double rate : {22050.0, 44100.0, 48000.0}) {
        LiveHumFollower follower;
        follower.prepare(rate);
        auto spec = melody(scale, rate);
        spec.noteSec = 0.5;
        spec.detuneCents = 8.0;
        const auto edges = follow(follower, humsynth::render(spec), 256);
        EXPECT_EQ(onPitches(edges), scale) << rate;
        LiveNoteEvent last[1];
        follower.release(0, last, 1);
        const auto key = detectKeyFromWeights(follower.keyWeights());
        EXPECT_EQ(key.rootPitchClass, 0) << rate;
        EXPECT_EQ(key.snapPitch(65), 65) << "F is in the key, " << rate;
        EXPECT_EQ(key.snapPitch(71), 71) << "B is in the key, " << rate;
    }
}

TEST(LiveHumFollowerTests, KeyWeightsCountOnlyNotesHeldLongEnough) {
    LiveHumFollower follower;
    follower.prepare(44100.0);
    auto spec = melody({60, 64, 67}, 44100.0);
    spec.noteSec = 0.5;
    follow(follower, humsynth::render(spec), 256);
    const auto& weights = follower.keyWeights();
    EXPECT_GT(weights[0], 0.3) << "C";
    EXPECT_GT(weights[4], 0.3) << "E";
    EXPECT_GT(weights[7], 0.3) << "G";
    EXPECT_EQ(weights[1], 0.0);
    EXPECT_EQ(detectKeyFromWeights(weights).rootPitchClass, 0) << "C major";

    follower.clearKeyWeights();
    auto quick = melody({62, 65, 69}, 44100.0);
    quick.noteSec = 0.1; // too short to say anything about a key
    follow(follower, humsynth::render(quick), 256);
    double total = 0.0;
    for (const double w : follower.keyWeights())
        total += w;
    EXPECT_EQ(total, 0.0);
}
