// MidiClockOutTests.cpp: the clock output's ports (opened once, Stop on switch-off, a failed one skipped), the timed
// hand-off to its sender thread, and the saved-ports text.
#include "../TestWait.h"
#include "AudioEngine/MidiClockOut.h"
#include "AudioEngine/MidiClockPorts.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>
#include <map>
#include <mutex>

using synth::MidiClockOut;
using synth::MidiClockPort;

namespace {
struct Log {
    std::mutex mutex;
    std::vector<std::pair<double, std::vector<std::uint8_t>>> received; // arrival time, bytes
    std::vector<std::uint8_t> statuses() {
        std::lock_guard<std::mutex> lock(mutex);
        std::vector<std::uint8_t> out;
        for (const auto& r : received)
            out.push_back(r.second[0]);
        return out;
    }
};

MidiClockOut::Opener opener(std::map<juce::String, Log>& logs, int* opens = nullptr) {
    return [&logs, opens](const MidiClockPort& port) -> MidiClockOut::Sink {
        if (opens != nullptr)
            ++*opens;
        if (port.name == "Missing")
            return {};
        auto* log = &logs[port.identifier];
        return [log](const std::uint8_t* data, int size) {
            std::lock_guard<std::mutex> lock(log->mutex);
            log->received.push_back({juce::Time::getMillisecondCounterHiRes(), {data, data + size}});
        };
    };
}

const synth::BlockTimeInfo& playBlock(synth::TransportService& transport, int samples) {
    return transport.tick(samples);
}
} // namespace

TEST(MidiClockOutTest, EveryOpenPortGetsTheStreamInOrderNoEarlierThanItsTime) {
    std::map<juce::String, Log> logs;
    MidiClockOut out(opener(logs));
    out.setPorts({{"a", "Synth A"}, {"b", "Synth B"}});
    EXPECT_EQ(out.numOpenPorts(), 2);

    synth::TransportService transport;
    transport.prepare(48000.0, 4800);
    transport.play();
    const double start = juce::Time::getMillisecondCounterHiRes() + 5.0;
    out.onBlock(playBlock(transport, 4800), start, 0, 0.0); // 100 ms of song: Start + five clocks
    synth::test::waitUntil([&] { return logs["a"].statuses().size() >= 6 && logs["b"].statuses().size() >= 6; });

    for (auto* name : {"a", "b"}) {
        EXPECT_EQ(logs[name].statuses(), (std::vector<std::uint8_t>{0xFA, 0xF8, 0xF8, 0xF8, 0xF8, 0xF8})) << name;
        std::lock_guard<std::mutex> lock(logs[name].mutex);
        for (size_t i = 0; i < logs[name].received.size(); ++i) {
            const double due = start + 20.0 * (double)(i == 0 ? 0 : i - 1); // a clock every 20.8 ms at 120 bpm
            EXPECT_GE(logs[name].received[i].first, due - 1.0) << name << " message " << i;
        }
    }
}

TEST(MidiClockOutTest, SwitchingAPortOffSendsItAStopAndAPortThatCannotOpenIsSkipped) {
    std::map<juce::String, Log> logs;
    MidiClockOut out(opener(logs));
    out.setPorts({{"a", "Synth A"}, {"x", "Missing"}});
    EXPECT_EQ(out.numOpenPorts(), 1);
    out.setPorts({});
    EXPECT_EQ(out.numOpenPorts(), 0);
    EXPECT_EQ(logs["a"].statuses(), (std::vector<std::uint8_t>{0xFC}));
}

TEST(MidiClockOutTest, NothingIsQueuedWhileNoPortIsOpen) {
    std::map<juce::String, Log> logs;
    MidiClockOut out(opener(logs));
    synth::TransportService transport;
    transport.prepare(48000.0, 4800);
    transport.play();
    out.onBlock(playBlock(transport, 4800), juce::Time::getMillisecondCounterHiRes(), 0, 0.0);
    out.setPorts({{"a", "Synth A"}});
    synth::test::waitUntil([&] { return !logs["a"].statuses().empty(); }, 200); // nothing may arrive: it times out
    EXPECT_TRUE(logs["a"].statuses().empty());
}

TEST(MidiClockOutTest, ReopenOpensEveryPortAgainAndKeepsASavedOneThatWasMissing) {
    std::map<juce::String, Log> logs;
    int opens = 0;
    MidiClockOut out(opener(logs, &opens));
    out.setPorts({{"a", "Synth A"}, {"x", "Missing"}});
    EXPECT_EQ(opens, 2);
    out.setPorts({{"a", "Synth A"}, {"x", "Missing"}}); // the same set: the open one is kept, the failed one retried
    EXPECT_EQ(opens, 3);
    out.reopen();
    EXPECT_EQ(opens, 5);
    EXPECT_EQ(out.numOpenPorts(), 1);
}

// A second of song starts at `start`; returns when each port got its first clock, after `start`.
static std::map<juce::String, double> firstClockAt(std::map<juce::String, Log>& logs, MidiClockOut& out,
                                                   double latencyMs, std::initializer_list<const char*> ids) {
    synth::TransportService transport;
    transport.prepare(48000.0, 4800);
    transport.play();
    const double start = juce::Time::getMillisecondCounterHiRes() + 5.0;
    out.onBlock(playBlock(transport, 4800), start, 0, latencyMs);
    synth::test::waitUntil([&] {
        for (auto* id : ids)
            if (logs[id].statuses().size() < 6)
                return false;
        return true;
    });
    std::map<juce::String, double> first;
    for (auto* id : ids) {
        std::lock_guard<std::mutex> lock(logs[id].mutex);
        first[id] = logs[id].received.empty() ? -1.0 : logs[id].received.front().first - start;
    }
    return first;
}

TEST(MidiClockOutTest, EachPortIsSentAtItsOwnOffsetAndNeverEarlierThanTheCallback) {
    std::map<juce::String, Log> logs;
    MidiClockOut out(opener(logs));
    out.setPorts({{"late", "Late", 60}, {"early", "Early", -40}, {"clamped", "Clamped", -90}});
    const auto at = firstClockAt(logs, out, 50.0, {"late", "early", "clamped"});
    EXPECT_GE(at.at("late"), 109.0);   // 50 latency + 60
    EXPECT_GE(at.at("early"), 9.0);    // 50 - 40
    EXPECT_GE(at.at("clamped"), -1.0); // -90 held at -50
    EXPECT_LT(at.at("clamped"), at.at("early"));
    EXPECT_LT(at.at("early"), at.at("late")); // the late port held nobody back
}

TEST(MidiClockOutTest, ChangingAnOffsetKeepsThePortOpen) {
    std::map<juce::String, Log> logs;
    int opens = 0;
    MidiClockOut out(opener(logs, &opens));
    out.setPorts({{"a", "Synth A"}});
    out.setPorts({{"a", "Synth A", -20}});
    EXPECT_EQ(opens, 1);
    EXPECT_TRUE(logs["a"].statuses().empty()); // no Stop, nothing sent
}

TEST(MidiClockOutTest, NothingQueuedForAPortFollowsItsStop) {
    std::map<juce::String, Log> logs;
    MidiClockOut out(opener(logs));
    out.setPorts({{"a", "Synth A", 100}, {"b", "Synth B", 100}});
    synth::TransportService transport;
    transport.prepare(48000.0, 4800);
    transport.play();
    out.onBlock(playBlock(transport, 4800), juce::Time::getMillisecondCounterHiRes(), 0, 0.0);
    out.setPorts({{"b", "Synth B", 100}}); // A goes off with its messages still waiting
    synth::test::waitUntil([&] { return logs["b"].statuses().size() >= 6; });
    EXPECT_EQ(logs["a"].statuses(), (std::vector<std::uint8_t>{0xFC}));
}

TEST(MidiClockPortsTest, OffsetsRoundTripAndZeroDropsTheEntry) {
    auto offsets = synth::withMidiClockOffset({}, "id1", "PolyBrute 12", -10);
    offsets = synth::parseMidiClockPorts(synth::formatMidiClockPorts(offsets));
    EXPECT_EQ(synth::midiClockPortOffset(offsets, "id1", "PolyBrute 12"), -10);
    EXPECT_EQ(synth::midiClockPortOffset(offsets, "id9", "PolyBrute 12"), -10);
    EXPECT_EQ(synth::midiClockPortOffset(offsets, "id2", "Other"), 0);
    EXPECT_TRUE(synth::withMidiClockOffset(offsets, "id1", "PolyBrute 12", 0).empty());
}

TEST(MidiClockPortsTest, SavedPortsRoundTripAndMatchByIdentifierOrName) {
    std::vector<MidiClockPort> saved = {{"id1", "PolyBrute 12"}};
    const auto text = synth::formatMidiClockPorts(saved);
    EXPECT_EQ(synth::parseMidiClockPorts(text), saved);
    EXPECT_TRUE(synth::midiClockPortOn(saved, "id1", "PolyBrute 12"));
    EXPECT_TRUE(synth::midiClockPortOn(saved, "id9", "PolyBrute 12")); // came back under a new identifier
    EXPECT_FALSE(synth::midiClockPortOn(saved, "id2", "Other"));
    saved = synth::withMidiClockPort(saved, "id9", "PolyBrute 12", true);
    ASSERT_EQ(saved.size(), 1u);
    EXPECT_EQ(saved[0].identifier, "id9");
    EXPECT_TRUE(synth::withMidiClockPort(saved, "id9", "PolyBrute 12", false).empty());
    EXPECT_TRUE(synth::parseMidiClockPorts("not json").empty());
}
