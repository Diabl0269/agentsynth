// Concern: the sender side of the shared MIDI outputs -- the rings, the queues, what each port holds, the thread.
// Opening and closing ports: MidiOutPortsOpen.cpp.
#include "AudioEngine/MidiOutPortsInternal.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>

#if JUCE_MAC
#include <mach/mach_time.h>
#endif

namespace synth {

namespace {
constexpr int kClockRingCapacity = 2048;
constexpr int kNoteRingCapacity = 8192;
constexpr double kStaleMs = 1000.0;
constexpr int kMaxLateMs = 100;
constexpr int kMaxRepeatedOffs = 16;
constexpr double kNever = std::numeric_limits<double>::max();
constexpr int kPedal = 64;
constexpr double kLongestSleepMs = 1.0; // how long a message pushed meanwhile can wait to be seen

#if JUCE_WINDOWS
constexpr bool kExactSleeps = false; // its sleeps are whole milliseconds
#else
constexpr bool kExactSleeps = true;
#endif

void sleepExactly(double ms) {
    if (ms <= 0.0)
        return;
#if JUCE_MAC
    // The one wait the system promises not to round up for a real-time thread; its ticks are JUCE's.
    mach_wait_until(
        (std::uint64_t)(juce::Time::getHighResolutionTicks() + juce::Time::secondsToHighResolutionTicks(ms * 0.001)));
#else
    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
#endif
}
} // namespace

MidiOutPorts::MidiOutPorts(Backend backend)
    : juce::Thread("MIDI out")
    , backend_(std::move(backend))
    , clockRing_(kClockRingCapacity)
    , noteRing_(kNoteRingCapacity) {}

MidiOutPorts::~MidiOutPorts() {
    releaseAllSources();
    stopThread(2000);
}

double MidiOutPorts::now() const {
    return backend_.testClock ? backend_.testClock() : juce::Time::getMillisecondCounterHiRes();
}

// -- Audio thread --------------------------------------------------------------------------------------------------

void MidiOutPorts::pushClock(const std::uint8_t* data, int size, double dueMs, double latencyMs) noexcept {
    Event event;
    event.dueMs = dueMs;
    event.latencyMs = latencyMs;
    event.size = (std::uint8_t)std::clamp(size, 1, 3);
    std::copy(data, data + event.size, event.data);
    clockRing_.push(event);
}

std::uint32_t MidiOutPorts::generation(int source) const noexcept {
    return valid(source) ? generation_[(std::size_t)source].load(std::memory_order_acquire) : 0;
}

void MidiOutPorts::pushNote(int source, std::uint32_t generation, const std::uint8_t* data, int size,
                            double dueMs) noexcept {
    // With no port open nothing drains the ring. Every port that opens starts its sources on a new generation, so
    // what is skipped here is never owed.
    if (!valid(source) || size < 1 || size > 3 || notePorts_.load(std::memory_order_acquire) == 0)
        return;
    Event event;
    event.dueMs = dueMs;
    event.generation = generation;
    event.source = (std::int16_t)source;
    event.size = (std::uint8_t)size;
    std::copy(data, data + size, event.data);
    if (!noteRing_.push(event))
        panic(source);
}

void MidiOutPorts::panic(int source) noexcept {
    if (!valid(source))
        return;
    panic_[(std::size_t)source].store(true, std::memory_order_release);
    anyPanic_.store(true, std::memory_order_release);
}

// -- Letting go ----------------------------------------------------------------------------------------------------

// A receiver may stack notes of one pitch, so it gets as many note-offs as it got note-ons.
void MidiOutPorts::letGo(Port& port, int source, int channel, int pitch, std::uint8_t velocity) {
    auto& key = port.keys[(std::size_t)(channel * 128 + pitch)];
    if (!key.holders.test((std::size_t)source))
        return;
    key.holders.reset((std::size_t)source);
    if (key.holders.any())
        return;
    const std::uint8_t off[3] = {(std::uint8_t)(0x80 | channel), (std::uint8_t)pitch, velocity};
    for (int i = 0; i < key.noteOns; ++i)
        port.sink(off, 3);
    key.noteOns = 0;
}

void MidiOutPorts::liftPedal(Port& port, int source, int channel) {
    auto& holders = port.pedals[(std::size_t)channel];
    if (!holders.test((std::size_t)source))
        return;
    holders.reset((std::size_t)source);
    const std::uint8_t up[3] = {(std::uint8_t)(0xB0 | channel), (std::uint8_t)kPedal, 0};
    if (holders.none())
        port.sink(up, 3);
}

void MidiOutPorts::releaseLocked(int source) {
    const auto index = (std::size_t)source;
    generation_[index].fetch_add(1, std::memory_order_acq_rel);
    panic_[index].store(false, std::memory_order_release);
    sources_[index].lastDueMs = 0.0;
    auto* port = sources_[index].port.get();
    if (port == nullptr)
        return;
    auto& queue = port->notes;
    queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Event& e) { return e.source == source; }),
                queue.end());
    for (int channel = 0; channel < 16; ++channel) {
        for (int pitch = 0; pitch < 128; ++pitch)
            letGo(*port, source, channel, pitch, 64);
        liftPedal(*port, source, channel);
    }
}

void MidiOutPorts::releaseSource(int source) {
    if (!valid(source))
        return;
    const juce::ScopedLock lock(lock_);
    releaseLocked(source);
}

void MidiOutPorts::releaseAllSources() {
    const juce::ScopedLock lock(lock_);
    for (int source = 0; source < kMaxSources; ++source)
        releaseLocked(source);
}

void MidiOutPorts::retireSource(int source) {
    if (!valid(source))
        return;
    const juce::ScopedLock lock(lock_);
    releaseLocked(source);
    auto& entry = sources_[(std::size_t)source];
    entry.active = false;
    entry.wanted = {};
    entry.port = nullptr;
}

// -- Sender thread -------------------------------------------------------------------------------------------------

// A note-off or pedal-up finds out here whether anything is still owed: its source may have been released since.
void MidiOutPorts::writeNote(Port& port, const Event& event) {
    const int channel = event.data[0] & 0x0f;
    const int status = event.data[0] & 0xf0;
    const auto source = (std::size_t)event.source;
    if (status == 0x80 || (status == 0x90 && event.data[2] == 0)) {
        letGo(port, event.source, channel, event.data[1] & 0x7f, status == 0x80 ? event.data[2] : 64);
        return;
    }
    if (status == 0x90) {
        auto& key = port.keys[(std::size_t)(channel * 128 + (event.data[1] & 0x7f))];
        key.holders.set(source);
        key.noteOns = (std::uint8_t)std::min(key.noteOns + 1, kMaxRepeatedOffs);
    } else if (status == 0xB0 && event.data[1] == kPedal) {
        if (event.data[2] == 0 && port.pedals[(std::size_t)channel].test(source)) {
            liftPedal(port, event.source, channel);
            return;
        }
        if (event.data[2] == 0 && port.pedals[(std::size_t)channel].any())
            return; // another source still holds it down
        if (event.data[2] != 0)
            port.pedals[(std::size_t)channel].set(source);
    }
    port.sink(event.data, event.size);
}

// Sorts what the audio thread pushed into the queues. A block's start time is read from the clock on every callback
// and can step back a little, so a source's events are held to the order it pushed them in: an "off" overtaking its
// own "on" would leave the note sounding. Only a note-on can be too old to send; whatever ends a note always goes out.
void MidiOutPorts::drainLocked() {
    const double staleBefore = now() - kStaleMs;
    clockRing_.drain([&](const Event& event) {
        if (event.dueMs < staleBefore)
            return;
        for (auto& port : ports_)
            if (port->wantsClock && port->clock.size() < (std::size_t)kClockRingCapacity) {
                port->clock.push_back(event);
                port->clock.back().dueMs += std::max((double)std::min(port->offsetMs, kMaxLateMs), -event.latencyMs);
            }
    });
    noteRing_.drain([&](const Event& event) {
        auto& source = sources_[(std::size_t)event.source];
        if (!source.active || source.port == nullptr ||
            event.generation != generation_[(std::size_t)event.source].load(std::memory_order_relaxed))
            return;
        auto queued = event;
        queued.dueMs = source.lastDueMs = std::max(event.dueMs, source.lastDueMs);
        const bool noteOn = (event.data[0] & 0xf0) == 0x90 && event.data[2] != 0;
        if (noteOn && queued.dueMs < staleBefore)
            return;
        auto& queue = source.port->notes;
        queue.insert(std::upper_bound(queue.begin(), queue.end(), queued,
                                      [](const Event& a, const Event& b) { return a.dueMs < b.dueMs; }),
                     queued);
    });
}

// Each port has its own queues, so one that is late never holds back one that is early, and the clock's offset never
// moves a note. A queue is sent from its front only: an offset lowered mid-song cannot make a newer message overtake
// an older one.
double MidiOutPorts::service() {
    const juce::ScopedLock lock(lock_);
    drainLocked();
    if (anyPanic_.exchange(false, std::memory_order_acq_rel))
        for (int source = 0; source < kMaxSources; ++source)
            if (panic_[(std::size_t)source].load(std::memory_order_acquire))
                releaseLocked(source);

    double next = kNever;
    const auto sendDue = [&](std::vector<Event>& queue, auto&& write) {
        std::size_t sent = 0;
        while (sent < queue.size() && queue[sent].dueMs <= now())
            write(queue[sent++]);
        queue.erase(queue.begin(), queue.begin() + (std::ptrdiff_t)sent);
        if (!queue.empty())
            next = std::min(next, queue.front().dueMs);
    };
    for (auto& port : ports_) {
        sendDue(port->clock, [&](const Event& event) { port->sink(event.data, event.size); });
        sendDue(port->notes, [&](const Event& event) { writeNote(*port, event); });
    }
    return next;
}

void MidiOutPorts::run() {
    while (!threadShouldExit()) {
        const double gapMs = service() - now();
        // A dense curve has a message due every fraction of a millisecond, so a thread that spins up to each one never
        // stops. A real-time thread is woken on time, and sleeps right up to the message.
        if (kExactSleeps && isRealtime())
            sleepExactly(std::clamp(gapMs, 0.0, kLongestSleepMs));
        // An ordinary thread oversleeps, so it spins the last two milliseconds.
        else if (gapMs > 2.0)
            juce::Thread::sleep(1);
        else
            juce::Thread::yield();
    }
}

} // namespace synth
