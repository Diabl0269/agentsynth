// Concern: the automation launch's made-up MIDI outputs and the file their messages are written to.
#include "TestMode/StandInMidiOut.h"

#include <memory>
#include <string>

namespace synth::testmode {

namespace {
constexpr int kFlushIntervalMs = 100;
constexpr std::size_t kBufferBytes = 64 * 1024;

// The sender thread is a real-time one, so it only appends to a buffer; this thread writes the buffer out.
class MidiLog final : private juce::Thread {
public:
    explicit MidiLog(const juce::File& file)
        : juce::Thread("Stand-in MIDI log")
        , file_(file)
        , startMs_(juce::Time::getMillisecondCounterHiRes()) {
        file_.replaceWithText({});
        pending_.reserve(kBufferBytes);
        writing_.reserve(kBufferBytes);
        startThread();
    }

    ~MidiLog() override {
        stopThread(2000);
        flush();
    }

    void append(const std::uint8_t* data, int size) {
        char line[64];
        int length = std::snprintf(line, sizeof(line), "%.3f", juce::Time::getMillisecondCounterHiRes() - startMs_);
        for (int i = 0; i < size && i < 3; ++i)
            length += std::snprintf(line + length, sizeof(line) - (std::size_t)length, " %02X", (unsigned)data[i]);
        const juce::SpinLock::ScopedLockType lock(lock_);
        pending_.append(line, (std::size_t)length);
        pending_ += '\n';
    }

private:
    void run() override {
        while (!threadShouldExit()) {
            wait(kFlushIntervalMs);
            flush();
        }
    }

    void flush() {
        {
            const juce::SpinLock::ScopedLockType lock(lock_);
            writing_.swap(pending_);
        }
        if (!writing_.empty())
            file_.appendData(writing_.data(), writing_.size());
        writing_.clear();
    }

    const juce::File file_;
    const double startMs_;
    juce::SpinLock lock_;
    std::string pending_; // under lock_
    std::string writing_; // the writer's
};
} // namespace

std::vector<MidiPortRef> standInMidiPorts() {
    return {{"test-synth", "Test synth"}, {"test-synth-editor", "Test synth VST"}};
}

MidiOutPorts::Backend standInMidiBackend(const juce::File& log) {
    auto written = std::make_shared<MidiLog>(log);
    MidiOutPorts::Backend backend;
    backend.available = [] { return standInMidiPorts(); };
    backend.open = [written](const MidiPortRef& port) -> MidiOutPorts::Sink {
        if (port.identifier != standInMidiPorts().front().identifier)
            return {};
        return [written](const std::uint8_t* data, int size) { written->append(data, size); };
    };
    return backend;
}

} // namespace synth::testmode
