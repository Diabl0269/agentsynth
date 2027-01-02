// The one test with the system's own MIDI service: notes sent to a virtual port made by this process arrive there, at
// their times. Skips where there is none. The numbers it prints are this machine's, not a promise.

#include "AudioEngine/HardwareMidiOut.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <juce_audio_devices/juce_audio_devices.h>
#include <mutex>
#include <optional>
#include <thread>

#if JUCE_MAC

namespace {

struct Arrivals : juce::MidiInputCallback {
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const std::lock_guard<std::mutex> guard(lock);
        all.emplace_back(now, message);
    }
    size_t count() {
        const std::lock_guard<std::mutex> guard(lock);
        return all.size();
    }
    std::mutex lock;
    std::vector<std::pair<double, juce::MidiMessage>> all;
};

/** Pumps the message loop, which CoreMIDI refreshes its lists from, until `done` or five seconds have passed. */
template <typename Done>
bool pumpUntil(Done done) {
    const auto deadline = juce::Time::getMillisecondCounter() + 5000;
    while (!done()) {
        if (juce::Time::getMillisecondCounter() > deadline)
            return false;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    }
    return true;
}

} // namespace

TEST(HardwareVirtualPortTest, NotesArriveAtARealPortOnTime) {
    const auto name = "Hardware Out Test " + juce::Uuid().toString().substring(0, 8);
    Arrivals arrivals;
    auto device = juce::MidiInput::createNewDevice(name, &arrivals);
    if (device == nullptr)
        GTEST_SKIP() << "no system MIDI service: cannot create a virtual port";
    device->start();

    synth::MidiOutPorts ports(synth::MidiOutPorts::systemBackend());
    std::optional<synth::MidiPortRef> port;
    const bool listed = pumpUntil([&] {
        port = synth::resolveMidiPort(ports.availablePorts(), {{}, name});
        return port.has_value();
    });
    if (!listed)
        GTEST_SKIP() << "the virtual port was not listed";
    ports.setNotePort(0, *port);
    ASSERT_TRUE(ports.isNotePortOpen(0));

    // Blocks of 10 ms, each pushed when its callback would run, with notes spread over them.
    constexpr int kNotes = 200;
    constexpr double kSpacingMs = 7.3;
    std::vector<double> due;
    const double start = juce::Time::getMillisecondCounterHiRes() + 20.0;
    for (int i = 0; i < kNotes; ++i)
        due.push_back(start + i * kSpacingMs);
    for (int i = 0; i < kNotes;) {
        for (const double blockEnd = juce::Time::getMillisecondCounterHiRes() + 20.0;
             i < kNotes && due[(size_t)i] < blockEnd; ++i) {
            const std::uint8_t data[] = {(std::uint8_t)(i % 2 == 0 ? 0x90 : 0x80), (std::uint8_t)(40 + i / 2 % 60), 99};
            ports.pushNote(0, ports.generation(0), data, 3, due[(size_t)i]);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    pumpUntil([&] { return arrivals.count() >= (size_t)kNotes; });

    const std::lock_guard<std::mutex> guard(arrivals.lock);
    ASSERT_EQ(arrivals.all.size(), (size_t)kNotes);
    std::vector<double> late;
    for (int i = 0; i < kNotes; ++i) {
        EXPECT_EQ(arrivals.all[(size_t)i].second.isNoteOn(), i % 2 == 0);
        late.push_back(arrivals.all[(size_t)i].first - due[(size_t)i]);
    }
    std::sort(late.begin(), late.end());
    const double median = late[late.size() / 2];
    std::cout << "virtual port: arrival after due time, ms: min " << late.front() << ", median " << median << ", p95 "
              << late[late.size() * 95 / 100] << ", max " << late.back() << std::endl;
    EXPECT_GT(late.front(), -3.0) << "a note must not be early";
    EXPECT_LT(median, 50.0) << "loose on purpose: a loaded machine only makes it later";
}

#endif
