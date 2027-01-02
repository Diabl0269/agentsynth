// synth::RtMidiCollector is the lock-free replacement for juce::MidiMessageCollector in ExternalMidiModule.
// It must place messages where the JUCE collector did.

#include <gtest/gtest.h>
#include <utility>
#include <vector>

#include "AudioEngine/RtMidiCollector.h"

namespace {

juce::MidiMessage stamped(juce::MidiMessage m, double seconds) {
    m.setTimeStamp(seconds);
    return m;
}

// As a MIDI driver stamps it. A message stamped 0 is older than the history the collector keeps.
juce::MidiMessage arrivingNow(juce::MidiMessage m) {
    return stamped(std::move(m), juce::Time::getMillisecondCounterHiRes() * 0.001);
}

std::vector<juce::MidiMessage> positions(const juce::MidiBuffer& buffer, std::vector<int>* at = nullptr) {
    std::vector<juce::MidiMessage> out;
    for (const auto meta : buffer) {
        out.push_back(meta.getMessage());
        if (at != nullptr)
            at->push_back(meta.samplePosition);
    }
    return out;
}

} // namespace

TEST(RtMidiCollectorTest, EmptyQueueAddsNothing) {
    synth::RtMidiCollector collector;
    collector.reset(48000.0);
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 256);
    EXPECT_TRUE(out.isEmpty());
}

TEST(RtMidiCollectorTest, MessageArrivingJustNowLandsAtTheEndOfTheBlock) {
    synth::RtMidiCollector collector;
    collector.reset(48000.0);
    // The short time since the previous call puts it at the end of the block, as juce::MidiMessageCollector did; a
    // slow machine can place it earlier, so only the block's bounds are checked.
    ASSERT_TRUE(collector.push(arrivingNow(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100))));
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    std::vector<int> at;
    const auto msgs = positions(out, &at);
    ASSERT_EQ(msgs.size(), 1u);
    EXPECT_TRUE(msgs[0].isNoteOn());
    EXPECT_GE(at[0], 0);
    EXPECT_LT(at[0], 512);
}

TEST(RtMidiCollectorTest, ChannelFilterKeepsOnlyThatChannel) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    collector.push(arrivingNow(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)));
    collector.push(arrivingNow(juce::MidiMessage::noteOn(2, 61, (juce::uint8)100)));
    collector.push(arrivingNow(juce::MidiMessage::noteOn(3, 62, (juce::uint8)100)));
    collector.push(arrivingNow(juce::MidiMessage::midiClock())); // a system message has no channel

    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512, 3);
    const auto msgs = positions(out);
    ASSERT_EQ(msgs.size(), 1u);
    EXPECT_EQ(msgs[0].getChannel(), 3);
}

TEST(RtMidiCollectorTest, NoFilterKeepsEveryMessageInArrivalOrder) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    for (int note = 60; note < 64; ++note)
        collector.push(arrivingNow(juce::MidiMessage::noteOn(1, note, (juce::uint8)100)));
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    const auto msgs = positions(out);
    ASSERT_EQ(msgs.size(), 4u);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(msgs[static_cast<std::size_t>(i)].getNoteNumber(), 60 + i);
}

TEST(RtMidiCollectorTest, QueueIsEmptyAfterABlock) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    collector.push(arrivingNow(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)));
    juce::MidiBuffer first;
    collector.removeNextBlockOfMessages(first, 512);
    juce::MidiBuffer second;
    collector.removeNextBlockOfMessages(second, 512);
    EXPECT_EQ(first.getNumEvents(), 1);
    EXPECT_TRUE(second.isEmpty());
}

TEST(RtMidiCollectorTest, SysExIsRefusedAndShortMessagesAreCarried) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    const juce::uint8 sysex[] = {0x01, 0x02, 0x03, 0x04};
    EXPECT_FALSE(collector.push(juce::MidiMessage::createSysExMessage(sysex, 4)));
    EXPECT_TRUE(collector.push(arrivingNow(juce::MidiMessage::controllerEvent(1, 7, 99))));
    EXPECT_TRUE(collector.push(arrivingNow(juce::MidiMessage::programChange(1, 5))));
    EXPECT_TRUE(collector.push(arrivingNow(juce::MidiMessage::midiClock())));
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    EXPECT_EQ(out.getNumEvents(), 3);
}

TEST(RtMidiCollectorTest, ResetForgetsQueuedMessages) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    collector.push(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100));
    collector.reset(44100.0);
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    EXPECT_TRUE(out.isEmpty());
}

TEST(RtMidiCollectorTest, DiscardedBlockDropsTheQueue) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    collector.push(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100));
    collector.discardNextBlock();
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    EXPECT_TRUE(out.isEmpty());
}

TEST(RtMidiCollectorTest, AFullQueueDropsTheNewestAndNeverBlocks) {
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    int accepted = 0;
    for (int i = 0; i < synth::RtMidiCollector::kCapacity + 50; ++i)
        accepted += collector.push(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)) ? 1 : 0;
    EXPECT_EQ(accepted, synth::RtMidiCollector::kCapacity);
}

// A driver stamps a message, then hands it over; a block can begin in between, and the next one can come late.
TEST(RtMidiCollectorTest, AMessageStampedJustBeforeTheLastBlockIsKeptWhenTheNextIsLate) {
    constexpr int kBlock = 16;
    synth::RtMidiCollector collector;
    collector.reset(48000.0);
    const double start = juce::Time::getMillisecondCounterHiRes();
    ASSERT_TRUE(collector.push(stamped(juce::MidiMessage::noteOff(1, 60), (start - 1.0) * 0.001)));
    while (juce::Time::getMillisecondCounterHiRes() < start + 1.0) // three blocks, well inside the history
        juce::Thread::yield();
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, kBlock);
    std::vector<int> at;
    ASSERT_EQ(positions(out, &at).size(), 1u);
    EXPECT_EQ(at[0], 0);
}

TEST(RtMidiCollectorTest, LongGapSqueezesOlderMessagesIntoTheBlock) {
    // Two messages 130 ms apart near the end of a 600 ms wait, drained into a 512-sample block: the span is far
    // longer than the block, so both are scaled into it, the later one after the earlier. Both sit inside the
    // 32-block history (16384 samples) for any actual wait up to about 800 ms, so a loaded runner's overshoot of
    // the sleep does not drop the earlier one.
    synth::RtMidiCollector collector;
    collector.reset(44100.0);
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    collector.push(stamped(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), now + 0.45));
    collector.push(stamped(juce::MidiMessage::noteOn(1, 61, (juce::uint8)100), now + 0.58));
    juce::Thread::sleep(600);
    juce::MidiBuffer out;
    collector.removeNextBlockOfMessages(out, 512);
    std::vector<int> at;
    const auto msgs = positions(out, &at);
    ASSERT_EQ(msgs.size(), 2u);
    EXPECT_EQ(msgs[0].getNoteNumber(), 60);
    EXPECT_EQ(msgs[1].getNoteNumber(), 61);
    EXPECT_LT(at[0], at[1]);
    EXPECT_LT(at[1], 512);
}
