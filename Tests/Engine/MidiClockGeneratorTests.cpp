// MidiClockGeneratorTests.cpp: the MIDI clock stream derived from the real transport's blocks -- clocks per beat at
// several tempos, sample placement, Start / Song Position + Continue / Stop, tempo changes and loop wraps.
#include "Transport/MidiClockGenerator.h"
#include "Transport/TransportService.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

using synth::BlockTimeInfo;
using synth::MidiClockEvent;
using synth::MidiClockGenerator;
using synth::TransportService;

namespace {
constexpr double kSampleRate = 48000.0;

struct Sent {
    std::int64_t sample = 0; // transport sample position it was placed at (block start + offset)
    int offset = 0;
    std::uint8_t status = 0;
    std::uint8_t d1 = 0;
    std::uint8_t d2 = 0;
};

class MidiClockGeneratorTest : public ::testing::Test {
protected:
    void SetUp() override { prepare(512); }
    void prepare(int block) {
        blockSize = block;
        transport.prepare(kSampleRate, block);
    }

    /** Ticks one block and returns its events, also appended to `all`. */
    std::vector<Sent> block() {
        const auto& info = transport.tick(blockSize);
        std::array<MidiClockEvent, MidiClockGenerator::kMaxEventsPerBlock> events{};
        const int n = generator.generate(info, events.data(), (int)events.size());
        std::vector<Sent> out;
        for (int i = 0; i < n; ++i) {
            const auto& e = events[(std::size_t)i];
            out.push_back({info.blockStartSample + e.sampleOffset, e.sampleOffset, e.data[0], e.data[1], e.data[2]});
            all.push_back(out.back());
        }
        lastInfo = info;
        return out;
    }
    int clocks() const {
        int n = 0;
        for (const auto& s : all)
            n += s.status == 0xF8 ? 1 : 0;
        return n;
    }

    TransportService transport;
    MidiClockGenerator generator;
    int blockSize = 512;
    std::vector<Sent> all;
    BlockTimeInfo lastInfo;
};
} // namespace

TEST_F(MidiClockGeneratorTest, ClocksAreTwentyFourPerBeatAtEveryTempoWithNoneDoubledOrMissedAcrossBlocks) {
    for (const double bpm : {60.0, 93.0, 120.0, 190.0, 300.0}) {
        SCOPED_TRACE(bpm);
        MidiClockGenerator fresh;
        generator = fresh;
        all.clear();
        transport.stop();
        transport.locateBeat(0.0);
        transport.setBpm(bpm);
        block(); // applies stop / locate / tempo while stopped
        transport.play();
        for (int i = 0; i < 3000; ++i) {
            block();
            // Every clock whose beat is before the block's end has been sent, exactly once.
            EXPECT_EQ(clocks(), (int)std::ceil(lastInfo.nextStartPpq * 24.0 - 1.0e-4)) << "block " << i;
        }
        EXPECT_GT(lastInfo.nextStartPpq, 16.0);
    }
}

TEST_F(MidiClockGeneratorTest, PlayFromTheStartSendsStartThenTheFirstClockOnTheSameSample) {
    block();
    EXPECT_TRUE(all.empty()); // stopped: silence
    transport.play();
    const auto events = block();
    ASSERT_GE(events.size(), 2u);
    EXPECT_EQ(events[0].status, 0xFA);
    EXPECT_EQ(events[1].status, 0xF8);
    EXPECT_EQ(events[0].offset, 0);
}

TEST_F(MidiClockGeneratorTest, ClocksLandOnTheirSampleAtOneThousandSamplesApartAt120Bpm) {
    prepare(4800);
    transport.play();
    const auto events = block();
    std::vector<int> offsets;
    for (const auto& e : events)
        if (e.status == 0xF8)
            offsets.push_back(e.offset);
    EXPECT_EQ(offsets, (std::vector<int>{0, 1000, 2000, 3000, 4000})); // 24 per beat, 24000 samples per beat
}

TEST_F(MidiClockGeneratorTest, PlayFromBarFiveSendsSongPositionInSixteenthsThenContinue) {
    transport.locateBeat(16.0); // bar 5 in 4/4
    block();
    transport.play();
    const auto events = block();
    ASSERT_GE(events.size(), 3u);
    EXPECT_EQ(events[0].status, 0xF2);
    EXPECT_EQ(events[0].d1 | (events[0].d2 << 7), 64); // 16 beats * 4 sixteenths
    EXPECT_EQ(events[1].status, 0xFB);
    EXPECT_EQ(events[2].status, 0xF8);
}

TEST_F(MidiClockGeneratorTest, StopSendsOneStopAndThenNothing) {
    transport.play();
    for (int i = 0; i < 10; ++i)
        block();
    transport.stop();
    all.clear();
    const auto stopBlock = block();
    ASSERT_EQ(stopBlock.size(), 1u);
    EXPECT_EQ(stopBlock[0].status, 0xFC);
    for (int i = 0; i < 5; ++i)
        EXPECT_TRUE(block().empty());
}

TEST_F(MidiClockGeneratorTest, ALocateDuringPlaybackAnnouncesTheNewPosition) {
    transport.play();
    for (int i = 0; i < 10; ++i)
        block();
    transport.locateBeat(8.0);
    const auto events = block();
    ASSERT_GE(events.size(), 3u);
    EXPECT_EQ(events[0].status, 0xF2);
    EXPECT_EQ(events[0].d1 | (events[0].d2 << 7), 32);
    EXPECT_EQ(events[1].status, 0xFB);
}

TEST_F(MidiClockGeneratorTest, ATempoChangeMidSongKeepsTheClockCountOnTheBeat) {
    transport.play();
    for (int i = 0; i < 200; ++i)
        block();
    transport.setBpm(190.0);
    for (int i = 0; i < 400; ++i) {
        block();
        EXPECT_EQ(clocks(), (int)std::ceil(lastInfo.nextStartPpq * 24.0 - 1.0e-4));
    }
    // After the change the clocks are 60 / (190 * 24) s apart.
    std::vector<std::int64_t> late;
    for (const auto& s : all)
        if (s.status == 0xF8 && s.sample > lastInfo.blockStartSample - 20000)
            late.push_back(s.sample);
    ASSERT_GT(late.size(), 4u);
    const double expected = kSampleRate * 60.0 / (190.0 * 24.0);
    EXPECT_NEAR((double)(late.back() - late.front()) / (double)(late.size() - 1), expected, 1.0);
}

TEST_F(MidiClockGeneratorTest, ALoopWrapSendsSongPositionAndContinueAtTheWrapSample) {
    transport.setLoop(4.0, 8.0, true);
    transport.locateBeat(7.0);
    block();
    transport.play();
    bool sawWrap = false;
    for (int i = 0; i < 400 && !sawWrap; ++i) {
        const auto events = block();
        if (lastInfo.loopWrapSample < 0)
            continue;
        sawWrap = true;
        const auto position =
            std::find_if(events.begin(), events.end(), [](const Sent& s) { return s.status == 0xF2; });
        ASSERT_NE(position, events.end());
        EXPECT_EQ(position->offset, lastInfo.loopWrapSample);
        EXPECT_EQ(position->d1 | (position->d2 << 7), 16); // the loop start, beat 4
        EXPECT_EQ((position + 1)->status, 0xFB);
    }
    EXPECT_TRUE(sawWrap);
}

TEST_F(MidiClockGeneratorTest, ALoopThatWrapsToTheSongStartSendsStartAgain) {
    transport.setLoop(0.0, 2.0, true);
    transport.play();
    int starts = 0;
    for (int i = 0; i < 700; ++i)
        for (const auto& s : block())
            starts += s.status == 0xFA ? 1 : 0;
    EXPECT_GE(starts, 3); // the first play and a restart per two beats (1 s each at 120 bpm)
}

TEST_F(MidiClockGeneratorTest, ResyncReannouncesTheSongPositionOnTheNextBlock) {
    transport.play();
    for (int i = 0; i < 100; ++i)
        block();
    generator.resync();
    const auto events = block();
    ASSERT_GE(events.size(), 2u);
    EXPECT_EQ(events[0].status, 0xF2);
    EXPECT_EQ(events[1].status, 0xFB);
}
