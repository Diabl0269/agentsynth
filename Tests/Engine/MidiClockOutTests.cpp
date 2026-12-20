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
