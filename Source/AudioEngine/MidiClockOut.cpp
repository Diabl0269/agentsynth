// Concern: the MIDI clock output's ports, hand-off ring and sender thread.
#include "AudioEngine/MidiClockOut.h"

#include <algorithm>

namespace synth {

namespace {
constexpr int kRingCapacity = 2048;
constexpr double kStaleMs = 1000.0;
constexpr std::uint8_t kStopByte = 0xFC;
} // namespace

MidiClockOut::MidiClockOut()
    : MidiClockOut(&MidiClockOut::openReal) {}

MidiClockOut::MidiClockOut(Opener opener)
    : juce::Thread("MIDI clock out")
    , opener_(std::move(opener))
    , ring_(kRingCapacity) {}

MidiClockOut::~MidiClockOut() { stopThread(2000); }

MidiClockOut::Sink MidiClockOut::openReal(const MidiClockPort& port) {
    std::unique_ptr<juce::MidiOutput> opened = juce::MidiOutput::openDevice(port.identifier);
    if (opened == nullptr) {
        for (const auto& device : juce::MidiOutput::getAvailableDevices())
            if (device.name == port.name) {
                opened = juce::MidiOutput::openDevice(device.identifier);
                break;
            }
    }
    if (opened == nullptr)
        return {};
    std::shared_ptr<juce::MidiOutput> output(std::move(opened));
    return [output](const std::uint8_t* data, int size) { output->sendMessageNow(juce::MidiMessage(data, size, 0.0)); };
}

void MidiClockOut::setPorts(const std::vector<MidiClockPort>& ports) {
    std::vector<Entry> next;
    for (const auto& port : ports) {
        const auto kept = std::find_if(entries_.begin(), entries_.end(),
                                       [&](const Entry& e) { return e.port == port && e.sink != nullptr; });
        next.push_back(kept != entries_.end() ? *kept : Entry{port, opener_ ? opener_(port) : Sink{}});
    }
    // A port switched off while the song ran is told to stop, so its synth does not keep playing on its own.
    for (const auto& old : entries_) {
        const bool stays = std::any_of(next.begin(), next.end(), [&](const Entry& e) { return e.port == old.port; });
        if (!stays && old.sink != nullptr)
            old.sink(&kStopByte, 1);
    }
    entries_ = std::move(next);
    publish();
}

void MidiClockOut::reopen() {
    std::vector<MidiClockPort> ports;
    for (const auto& entry : entries_)
        ports.push_back(entry.port);
    // A cached output may be talking to a device that vanished: open every port afresh.
    for (auto& entry : entries_)
        entry.sink = nullptr;
    setPorts(ports);
}

void MidiClockOut::publish() {
    auto list = std::make_shared<SinkList>();
    for (const auto& entry : entries_)
        if (entry.sink != nullptr)
            list->push_back(entry.sink);
    const int count = (int)list->size();
    const bool any = count > 0;
    {
        const juce::ScopedLock lock(sinksLock_);
        sinks_ = std::move(list);
    }
    resync_.store(true, std::memory_order_release); // a port that just opened learns the song position
    openCount_.store(count, std::memory_order_release);
    if (any && !isThreadRunning())
        startThread(juce::Thread::Priority::highest);
    else if (!any && isThreadRunning())
        stopThread(2000);
}

void MidiClockOut::onBlock(const BlockTimeInfo& block, double wallMs, int sampleOffset, double latencyMs) noexcept {
    if (openCount_.load(std::memory_order_acquire) == 0) {
        if (wasActive_) {
            generator_.reset();
            wasActive_ = false;
        }
        return;
    }
    wasActive_ = true;
    if (resync_.exchange(false, std::memory_order_acq_rel))
        generator_.resync();
    const int count = generator_.generate(block, scratch_.data(), (int)scratch_.size());
    const double msPerSample = block.sampleRate > 0.0 ? 1000.0 / block.sampleRate : 0.0;
    for (int i = 0; i < count; ++i) {
        const auto& event = scratch_[(std::size_t)i];
        Slot slot;
        slot.dueMs = wallMs + latencyMs + (double)(sampleOffset + event.sampleOffset) * msPerSample;
        slot.size = event.size;
        std::copy(std::begin(event.data), std::end(event.data), std::begin(slot.data));
        ring_.push(slot);
    }
}

void MidiClockOut::run() {
    std::vector<Slot> pending;
    pending.reserve((std::size_t)kRingCapacity);
    while (!threadShouldExit()) {
        // What an earlier run left behind is long past due; a message the audio thread queued before this thread got
        // going is not, so staleness is judged by the clock and never by when the thread started.
        const double staleBefore = juce::Time::getMillisecondCounterHiRes() - kStaleMs;
        ring_.drain([&](const Slot& slot) {
            if (slot.dueMs >= staleBefore && pending.size() < pending.capacity())
                pending.push_back(slot);
        });
        std::shared_ptr<const SinkList> sinks;
        {
            const juce::ScopedLock lock(sinksLock_);
            sinks = sinks_;
        }
        std::size_t sent = 0;
        while (sent < pending.size() && pending[sent].dueMs <= juce::Time::getMillisecondCounterHiRes()) {
            for (const auto& sink : *sinks)
                sink(pending[sent].data, pending[sent].size);
            ++sent;
        }
        pending.erase(pending.begin(), pending.begin() + (std::ptrdiff_t)sent);
        // Sleep while the next message is far off; spin the last two milliseconds, where a sleep would overshoot it.
        if (pending.empty() || pending.front().dueMs - juce::Time::getMillisecondCounterHiRes() > 2.0)
            juce::Thread::sleep(1);
        else
            juce::Thread::yield();
    }
}

} // namespace synth
