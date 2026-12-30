// SamplerGrainFeedTests.cpp
// What the Granular engine tells the card's grain picture: a birth per spawn (where, how long, pitch, side), one per
// Unison set, one voice per held note, a queue that drops when full without allocating, and a sound that is bit for
// bit the same whether anyone reads it.

#include "../Filter/AllocationCounter.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <atomic>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

namespace {

using synth::sampler::GrainBirth;
using synth::sampler::GrainFeed;

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr int kFrames = 441000; // 10 s

void setParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

struct Rig {
    SamplerModule module;
    std::shared_ptr<GrainFeed> feed;
    std::vector<float> out;

    Rig() {
        module.prepareToPlay(kRate, kBlock);
        module.seedGrainRandom(7);
        setParam(module, "playMode", (float)SamplerModule::kModeGranular);
        setParam(module, "spray", 0.0f);
        setParam(module, "density", 40.0f);
        setParam(module, "grainSize", 50.0f);
        module.installSample(
            sampler_test::makeSample(kFrames, 1, kRate, [](int, int i) { return std::sin((float)i * 0.0627f); }),
            false);
        feed = module.getGrainFeed();
    }
    void block(std::initializer_list<int> notes = {}) {
        juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, kBlock);
        buffer.clear();
        juce::MidiBuffer midi;
        for (const int note : notes)
            midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
        module.processBlock(buffer, midi);
        for (int i = 0; i < kBlock; ++i) {
            out.push_back(buffer.getSample(0, i));
            out.push_back(buffer.getSample(1, i));
        }
    }
    std::vector<GrainBirth> births() {
        std::vector<GrainBirth> all;
        feed->drain([&](const GrainBirth& b) { all.push_back(b); });
        return all;
    }
    std::vector<GrainBirth> listen(int blocks) {
        feed->attach();
        std::vector<GrainBirth> all;
        for (int i = 0; i < blocks; ++i) {
            block();
            for (const auto& b : births())
                all.push_back(b);
        }
        return all;
    }
};

} // namespace

TEST(SamplerGrainFeed, NothingIsQueuedWhileNobodyListens) {
    Rig rig;
    for (int i = 0; i < 40; ++i)
        rig.block();
    EXPECT_EQ(rig.feed->getNumReady(), 0);
}

TEST(SamplerGrainFeed, ABirthSaysWhereTheGrainReadsAndForHowLong) {
    Rig rig;
    setParam(rig.module, "start", 0.4f);
    setParam(rig.module, "end", 0.5f);
    const auto births = rig.listen(40);
    ASSERT_GT(births.size(), 10u);
    for (const auto& b : births) {
        EXPECT_NEAR(b.start, 0.4f, 0.001f);
        EXPECT_NEAR(b.seconds, 0.05f, 0.001f);
        EXPECT_NEAR(b.span, 0.05f / 10.0f, 0.0001f);
        EXPECT_NEAR(b.semitones, 0.0f, 0.01f);
        EXPECT_FLOAT_EQ(b.pan, 0.0f);
        EXPECT_FLOAT_EQ(b.gain, 1.0f);
        EXPECT_EQ(b.copies, 1);
        EXPECT_EQ(b.voice, 0);
    }
    for (size_t i = 1; i < births.size(); ++i)
        EXPECT_GT(births[i].time, births[i - 1].time);
    EXPECT_EQ(rig.feed->getClock(), 40 * kBlock);
}

TEST(SamplerGrainFeed, SprayStaysInsideItsReach) {
    Rig rig;
    setParam(rig.module, "start", 0.25f);
    setParam(rig.module, "end", 0.5f);
    setParam(rig.module, "spray", 0.2f);
    float lowest = 1.0f, highest = 0.0f;
    for (const auto& b : rig.listen(200)) {
        lowest = std::min(lowest, b.start);
        highest = std::max(highest, b.start);
    }
    EXPECT_GE(lowest, 0.25f - 0.1f - 0.001f); // spray x End
    EXPECT_LE(highest, 0.25f + 0.1f + 0.001f);
    EXPECT_GT(highest - lowest, 0.1f);
    EXPECT_NEAR(rig.feed->getSpray(), 0.2f, 0.001f);
    EXPECT_NEAR(rig.feed->getRegionEnd(), 0.5f, 0.001f);
}

TEST(SamplerGrainFeed, AReversedGrainCoversBackwards) {
    Rig rig;
    setParam(rig.module, "start", 0.5f);
    setParam(rig.module, "reverse", 1.0f);
    const auto births = rig.listen(20);
    ASSERT_FALSE(births.empty());
    EXPECT_LT(births.front().span, 0.0f);
    EXPECT_NEAR(births.front().semitones, 0.0f, 0.01f);
}

TEST(SamplerGrainFeed, UnisonIsOneBirthForTheSetWithItsSpread) {
    Rig rig;
    const auto single = rig.listen(20).size();
    Rig stacked;
    setParam(stacked.module, "unison", 3.0f);
    setParam(stacked.module, "detune", 30.0f);
    setParam(stacked.module, "width", 1.0f);
    const auto births = stacked.listen(20);
    ASSERT_FALSE(births.empty());
    EXPECT_EQ(births.size(), single);
    EXPECT_EQ(births.front().copies, 3);
    EXPECT_GT(births.front().detune, 0.0f);
    EXPECT_GT(births.front().spread, 0.0f);
    EXPECT_GT(births.front().gain, 0.0f);
}

TEST(SamplerGrainFeed, EveryHeldNoteReportsAsItsOwnVoice) {
    Rig rig;
    rig.module.setMidiInputWired(true);
    rig.feed->attach();
    rig.block({60, 67});
    for (int i = 0; i < 10; ++i)
        rig.block();
    bool first = false, second = false;
    for (const auto& b : rig.births()) {
        ASSERT_GT(b.voice, 0);
        first = first || (b.voice == 1 && std::abs(b.semitones) < 0.01f);
        second = second || (b.voice == 2 && std::abs(b.semitones - 7.0f) < 0.01f);
    }
    EXPECT_TRUE(first);
    EXPECT_TRUE(second);
    EXPECT_GT(rig.feed->getVoice(1).level, 0.99f);
    EXPECT_GT(rig.feed->getVoice(2).level, 0.99f);

    const auto generation = rig.feed->getVoice(1).generation;
    juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, kBlock);
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    buffer.clear();
    rig.module.processBlock(buffer, off);
    for (int i = 0; i < 40; ++i)
        rig.block();
    EXPECT_FLOAT_EQ(rig.feed->getVoice(1).level, 0.0f);
    EXPECT_NE(rig.feed->getVoice(1).generation, generation) << "its grains were thrown away";
}

TEST(SamplerGrainFeed, ABypassedSamplerIsSilentToThePictureAndTheClockRuns) {
    Rig rig;
    rig.listen(10);
    ASSERT_GT(rig.feed->getVoice(0).level, 0.0f);
    rig.module.setBypassed(true);
    for (int i = 0; i < 10; ++i)
        rig.block();
    EXPECT_FLOAT_EQ(rig.feed->getVoice(0).level, 0.0f);
    EXPECT_EQ(rig.feed->getClock(), 20 * kBlock);
}

TEST(SamplerGrainFeed, AFullQueueKeepsTheOldestAndDropsWithoutAllocating) {
    Rig rig;
    setParam(rig.module, "density", 200.0f);
    setParam(rig.module, "grainSize", 10.0f);
    rig.feed->attach();
    rig.block();
    {
        const synth::test::AllocationScope allocations;
        juce::AudioBuffer<float> buffer(SamplerModule::kNumChannels, kBlock);
        const int before = allocations.count(); // the buffer's own
        juce::MidiBuffer midi;
        for (int i = 0; i < 600; ++i) {
            buffer.clear(); // ch0 and ch1 are Trigger and Pitch CV inputs
            rig.module.processBlock(buffer, midi);
        }
        EXPECT_EQ(allocations.count(), before);
    }
    EXPECT_EQ(rig.feed->getNumReady(), GrainFeed::kCapacity);
    const auto births = rig.births();
    ASSERT_EQ((int)births.size(), GrainFeed::kCapacity);
    EXPECT_EQ(births.front().time, 0);
    EXPECT_EQ(rig.feed->getNumReady(), 0);
    rig.block();
    rig.block();
    EXPECT_GT(rig.feed->getNumReady(), 0) << "room again once read";
}

TEST(SamplerGrainFeed, TheSoundIsTheSameReadOrUnread) {
    const auto play = [](int listening, int unison, bool chord) {
        Rig rig;
        setParam(rig.module, "spray", 0.3f);
        setParam(rig.module, "pitchSpread", 3.0f);
        setParam(rig.module, "stereoSpread", 0.8f);
        setParam(rig.module, "unison", (float)unison);
        if (chord)
            rig.module.setMidiInputWired(true);
        if (listening > 0)
            rig.feed->attach();
        for (int i = 0; i < 200; ++i) {
            if (chord && i == 0)
                rig.block({60, 64});
            else
                rig.block();
            if (listening == 2)
                rig.births();
        }
        return rig.out;
    };
    for (const int unison : {1, 4})
        for (const bool chord : {false, true}) {
            const auto unheard = play(0, unison, chord);
            EXPECT_EQ(unheard, play(1, unison, chord)) << "queued and never read, unison " << unison;
            EXPECT_EQ(unheard, play(2, unison, chord)) << "read every block, unison " << unison;
        }
}

// The thread contract, for ThreadSanitizer: the audio thread writes while another thread reads.
TEST(SamplerGrainFeed, OneWriterAndOneReaderThread) {
    Rig rig;
    rig.module.setMidiInputWired(true);
    rig.feed->attach();
    std::atomic<bool> done{false};
    std::thread audio([&] {
        rig.block({60, 67, 72});
        for (int i = 0; i < 200; ++i)
            rig.block();
        done.store(true);
    });
    std::int64_t last = -1;
    bool ordered = true;
    float levels = 0.0f;
    const auto read = [&] {
        rig.feed->drain([&](const GrainBirth& b) {
            ordered = ordered && b.time >= last;
            last = b.time;
        });
        for (int v = 0; v < GrainFeed::kVoices; ++v)
            levels += rig.feed->getVoice(v).level + rig.feed->getVoice(v).centre;
        levels += rig.feed->getSpray() + (float)rig.feed->getClock();
    };
    while (!done.load())
        read();
    audio.join();
    read();
    EXPECT_TRUE(ordered);
    EXPECT_GE(last, 0);
    EXPECT_GT(levels, 0.0f);
}

TEST(SamplerGrainFeed, AOneFrameSamplePublishesNothingUndefined) {
    Rig rig;
    rig.module.installSample(sampler_test::makeSample(1, 1, kRate, [](int, int) { return 0.5f; }), false);
    rig.feed->attach();
    for (int i = 0; i < 4; ++i)
        rig.block();
    EXPECT_TRUE(std::isfinite(rig.feed->getRegionEnd()));
    EXPECT_FLOAT_EQ(rig.feed->getVoice(0).level, 0.0f);
    EXPECT_EQ(rig.feed->getNumReady(), 0);
}
