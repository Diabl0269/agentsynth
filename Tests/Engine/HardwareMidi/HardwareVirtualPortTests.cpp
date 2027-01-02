// The tests with the system's own MIDI service, on virtual ports made by this process: notes arrive there at their
// times, the sender thread does not eat a core, and a synth's own keys do not go back to it. They skip where there is
// no service. The numbers they print are this machine's, not a promise.

#include "AudioEngine/MidiInputSources.h"
#include "HardwareRig.h"
#include "Modules/ExternalMidiModule.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <juce_audio_devices/juce_audio_devices.h>
#include <mutex>
#include <optional>
#include <thread>
#include <time.h>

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

juce::String uniqueName(const char* what) { return juce::String(what) + " " + juce::Uuid().toString().substring(0, 8); }

/** An engine that sees one MIDI input of the system's, so a test never opens the user's own. */
class OneInputEngine final : public AudioEngine {
public:
    explicit OneInputEngine(juce::String name)
        : name_(std::move(name)) {}
    juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const override {
        auto inputs = juce::MidiInput::getAvailableDevices();
        inputs.removeIf([this](const auto& info) { return info.name != name_; });
        return inputs;
    }

private:
    const juce::String name_;
};

// The sender thread's own CPU time, read on that thread each time it writes to the port.
struct SenderCpu {
    void sample() {
        timespec used{};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &used);
        const double cpu = (double)used.tv_sec * 1000.0 + (double)used.tv_nsec * 1.0e-6;
        const double wall = juce::Time::getMillisecondCounterHiRes();
        const std::lock_guard<std::mutex> guard(lock);
        if (const auto* thread = juce::Thread::getCurrentThread())
            realtime = thread->isRealtime();
        if (writes++ == 0) {
            firstCpu = cpu;
            firstWall = wall;
        }
        lastCpu = cpu;
        lastWall = wall;
    }
    int count() {
        const std::lock_guard<std::mutex> guard(lock);
        return writes;
    }
    double percentOfACore() {
        const std::lock_guard<std::mutex> guard(lock);
        return 100.0 * (lastCpu - firstCpu) / (lastWall - firstWall);
    }
    std::mutex lock;
    int writes = 0;
    bool realtime = false;
    double firstCpu = 0.0, firstWall = 0.0, lastCpu = 0.0, lastWall = 0.0;
};

} // namespace

// What the sender costs, from the first write to the last. The curves are as dense as Track In ever sends them: each a
// new value every 32 samples.
TEST(HardwareVirtualPortTest, TheSenderThreadLeavesTheProcessorAlone) {
    const auto name = uniqueName("Hardware Load Test");
    Arrivals arrivals;
    auto device = juce::MidiInput::createNewDevice(name, &arrivals);
    if (device == nullptr)
        GTEST_SKIP() << "no system MIDI service: cannot create a virtual port";
    std::optional<synth::MidiPortRef> port;
    const auto system = synth::MidiOutPorts::systemBackend();
    if (!pumpUntil([&] { return (port = synth::resolveMidiPort(system.available(), {{}, name})).has_value(); }))
        GTEST_SKIP() << "the virtual port was not listed";

    struct Load {
        const char* name;
        double clockMs, curveMs, noteMs; // between two messages; 0 for none
    };
    constexpr double kDenseMs = 32.0 / 48.0;
    for (const auto& load : {Load{"idle open port", 0.0, 0.0, 0.0}, Load{"clock at 190 BPM", 60000.0 / 190 / 24, 0, 0},
                             Load{"clock, two dense curves and notes", 60000.0 / 190 / 24, kDenseMs, 40.0}}) {
        SCOPED_TRACE(load.name);
        SenderCpu cpu;
        auto backend = system;
        backend.open = [&](const synth::MidiPortRef& ref) -> synth::MidiOutPorts::Sink {
            auto sink = system.open(ref);
            if (!sink)
                return {};
            return [&cpu, sink = std::move(sink)](const std::uint8_t* data, int size) {
                cpu.sample();
                sink(data, size);
            };
        };
        synth::MidiOutPorts ports(std::move(backend));
        if (load.clockMs > 0.0)
            ports.setClockPorts({{*port, 0}});
        ports.setNotePort(0, *port);
        ASSERT_TRUE(ports.isNotePortOpen(0));

        constexpr double kLengthMs = 1000.0;
        const double start = juce::Time::getMillisecondCounterHiRes() + 20.0;
        int expected = 0;
        const auto note = [&](int status, int a, int b, double due) {
            const std::uint8_t data[] = {(std::uint8_t)status, (std::uint8_t)a, (std::uint8_t)b};
            ports.pushNote(0, ports.generation(0), data, 3, due);
            ++expected;
        };
        // One message at each end bounds the measurement, so the idle port has one too.
        note(0xB0, 20, 1, start);
        std::array<int, 3> sent{};
        const std::array<double, 3> spacing{load.clockMs, load.curveMs, load.noteMs};
        for (double until = start; until < start + kLengthMs;) {
            until = std::min(start + kLengthMs, juce::Time::getMillisecondCounterHiRes() + 30.0);
            for (std::size_t kind = 0; kind < spacing.size(); ++kind)
                for (; spacing[kind] > 0.0 && start + (sent[kind] + 1) * spacing[kind] < until; ++sent[kind]) {
                    const double due = start + (sent[kind] + 1) * spacing[kind];
                    if (kind == 0) {
                        const std::uint8_t tick = 0xF8;
                        ports.pushClock(&tick, 1, due, 0.0);
                        ++expected;
                    } else if (kind == 1) {
                        note(0xB0, 1, sent[kind] % 128, due);
                        note(0xB0, 11, 127 - sent[kind] % 128, due + kDenseMs * 0.5);
                    } else {
                        note(sent[kind] % 2 == 0 ? 0x90 : 0x80, 60, 99, due);
                    }
                }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        note(0xB0, 20, 2, start + kLengthMs + 1.0);
        ASSERT_TRUE(pumpUntil([&] { return cpu.count() >= expected; }));
        std::cout << "sender thread, " << load.name << ": " << cpu.percentOfACore() << "% of a core, " << expected
                  << " messages" << std::endl;
        if (!cpu.realtime)
            GTEST_SKIP() << "the system refused a real-time thread: the sender spins instead, by design";
        EXPECT_LT(cpu.percentOfACore(), 25.0) << "loose on purpose: it must sleep between messages, not spin";
    }
}

TEST(HardwareVirtualPortTest, NotesArriveAtARealPortOnTime) {
    const auto name = uniqueName("Hardware Out Test");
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

// The whole way round on real ports: a synth whose output and input share one name, opened by the engine itself, its
// keys coming in on the system's driver thread.
TEST(HardwareVirtualPortTest, TheKeysOfARealDeviceGoBackToItOnlyWhenAskedFor) {
    using Message = juce::MidiMessage;
    using namespace synth::test;
    constexpr int kKeysChannel = 3;
    const auto name = uniqueName("Hardware Loop Test");
    Arrivals arrivals;
    auto synthInput = juce::MidiInput::createNewDevice(name, &arrivals);
    auto synthKeys = juce::MidiOutput::createNewDevice(name);
    if (synthInput == nullptr || synthKeys == nullptr)
        GTEST_SKIP() << "no system MIDI service: cannot create virtual ports";
    synthInput->start();

    for (const int round : {0, 1, 2, 3}) {
        const bool sendBack = round % 2 == 1, external = round >= 2;
        SCOPED_TRACE(juce::String(external ? "External MIDI" : "MIDI Input") + (sendBack ? ", send back" : ""));
        OneInputEngine engine(name);
        auto backend = synth::MidiOutPorts::systemBackend();
        std::optional<synth::MidiPortRef> port;
        if (!pumpUntil([&] {
                port = synth::resolveMidiPort(backend.available(), {{}, name});
                return port.has_value() && !engine.availableMidiInputs().isEmpty();
            }))
            GTEST_SKIP() << "the virtual ports were not listed";
        engine.getHardwareMidi().setBackendForTest(std::move(backend));
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(
            HardwareRig::patch({{external ? "External MIDI" : "Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}}),
            engine.getGraph(), true, true));
        FakeAudioIODevice device{0, 2, 0, 0};
        engine.audioDeviceAboutToStart(&device);
        const auto input = engine.availableMidiInputs().getFirst();
        engine.ensureMidiDeviceOpen(name);
        ASSERT_EQ(engine.getOpenMidiInputIdentifiers(), std::vector<juce::String>{input.identifier});
        HardwareModule* hardware = nullptr;
        ExternalMidiModule* externalKeys = nullptr;
        for (auto* node : engine.getGraph().getNodes()) {
            if (auto* module = dynamic_cast<HardwareModule*>(node->getProcessor()))
                hardware = module;
            if (auto* module = dynamic_cast<ExternalMidiModule*>(node->getProcessor()))
                externalKeys = module;
        }
        ASSERT_NE(hardware, nullptr);
        ASSERT_EQ(externalKeys != nullptr, external);
        if (external)
            externalKeys->setMidiDeviceName(name);
        hardware->setPort(*port);
        for (auto* param : hardware->getParameters())
            if (auto* own = dynamic_cast<juce::AudioParameterBool*>(param); own && own->paramID == "sendOwnKeys")
                *own = sendBack;
        engine.changeListenerCallback(&engine.getGraph()); // the graph's own notice, which is still on its way
        ASSERT_EQ(hardware->getPortStatus(), HardwareModule::PortStatus::Connected);

        const auto renderUntil = [&](auto done) {
            return pumpUntil([&] {
                float left[kFakeDeviceBlockSize], right[kFakeDeviceBlockSize];
                float* outputs[] = {left, right};
                engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, kFakeDeviceBlockSize, {});
                return done();
            });
        };
        auto& sources = engine.getMidiInputSources();
        const int lane = sources.findSource(input.identifier);
        ASSERT_GE(lane, 0);

        // The note-on with no velocity is a note-off as many keyboards send it. The last key says all came in.
        for (const auto& message :
             {Message::controllerEvent(kKeysChannel, 1, 64), Message::pitchWheel(kKeysChannel, 12000),
              Message::noteOn(kKeysChannel, 60, (juce::uint8)100), Message(0x92, 60, 0),
              Message::noteOn(kKeysChannel, 62, (juce::uint8)90)})
            synthKeys->sendMessageNow(message);
        ASSERT_TRUE(renderUntil([&] { return sources.getNoteCount(lane, kKeysChannel) >= 2; }));
        int blocks = 0;
        renderUntil([&] { return ++blocks >= 10; });
        // From no input of the synth's: it arrives after everything that was going to.
        auto mark = Message::noteOn(1, 99, (juce::uint8)80);
        mark.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        if (external)
            externalKeys->pushMidiMessage(mark);
        else
            engine.handleIncomingMidiMessageFromSource("Another keyboard", mark, nullptr);
        const auto sent = [&] {
            const std::lock_guard<std::mutex> guard(arrivals.lock);
            std::vector<std::vector<int>> bytes;
            for (const auto& [time, message] : arrivals.all)
                bytes.emplace_back(message.getRawData(), message.getRawData() + message.getRawDataSize());
            return bytes;
        };
        ASSERT_TRUE(renderUntil([&] { return !sent().empty() && sent().back() == std::vector<int>{0x90, 99, 80}; }));

        std::vector<std::vector<int>> expected;
        if (sendBack)
            expected = {
                {0xB0, 1, 64}, {0xE0, 12000 & 0x7F, 12000 >> 7}, {0x90, 60, 100}, {0x80, 60, 64}, {0x90, 62, 90}};
        expected.push_back({0x90, 99, 80});
        EXPECT_EQ(sent(), expected);

        synthKeys->sendMessageNow(Message::noteOff(kKeysChannel, 62));
        engine.audioDeviceStopped();
        engine.shutdown();
        // The held notes end with the engine; they must not arrive in the next round.
        ASSERT_TRUE(pumpUntil([&] {
            const auto all = sent();
            return std::count_if(all.begin(), all.end(), [](const auto& m) { return (m[0] & 0xF0) == 0x80; }) ==
                   (sendBack ? 3 : 1);
        }));
        const std::lock_guard<std::mutex> guard(arrivals.lock);
        arrivals.all.clear();
    }
}

#endif
