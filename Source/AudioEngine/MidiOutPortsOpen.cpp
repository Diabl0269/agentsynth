// Concern: which MIDI outputs are open -- opening what the clock and the note sources ask for, each device once, and
// closing what nobody asks for. Message thread. A device is opened and destroyed outside the lock, so the sender
// thread is never held up by the system.
#include "AudioEngine/MidiOutPortsInternal.h"

#include <algorithm>

namespace synth {

namespace {
constexpr std::uint8_t kStopByte = 0xFC;
}

MidiOutPorts::Backend MidiOutPorts::systemBackend() {
    Backend backend;
    backend.available = [] {
        std::vector<MidiPortRef> ports;
        for (const auto& device : juce::MidiOutput::getAvailableDevices())
            ports.push_back({device.identifier, device.name});
        return ports;
    };
    backend.open = [](const MidiPortRef& port) -> Sink {
        std::shared_ptr<juce::MidiOutput> output(juce::MidiOutput::openDevice(port.identifier));
        if (output == nullptr)
            return {};
        return [output](const std::uint8_t* data, int size) {
            output->sendMessageNow(juce::MidiMessage(data, size, 0.0));
        };
    };
    return backend;
}

std::vector<MidiPortRef> MidiOutPorts::availablePorts() const {
    return backend_.available ? backend_.available() : std::vector<MidiPortRef>{};
}

void MidiOutPorts::setClockPorts(std::vector<ClockPort> ports) {
    clockWanted_ = std::move(ports);
    applyPorts(false);
}

void MidiOutPorts::reopenClockPorts() { applyPorts(true); }

void MidiOutPorts::devicesChanged() { applyPorts(false); }

void MidiOutPorts::setNotePort(int source, const MidiPortRef& port) {
    if (!valid(source))
        return;
    {
        const juce::ScopedLock lock(lock_);
        auto& entry = sources_[(std::size_t)source];
        if (!entry.active)
            releaseLocked(source); // a fresh generation: an event of the slot's last owner is never taken
        entry.active = true;
        entry.wanted = port;
    }
    applyPorts(false);
}

bool MidiOutPorts::isNotePortOpen(int source) const {
    const juce::ScopedLock lock(lock_);
    return valid(source) && sources_[(std::size_t)source].port != nullptr;
}

// Two saved choices can mean one device (an old identifier and a new one), so they meet on the device they resolve to.
std::vector<MidiOutPorts::Wish> MidiOutPorts::collectWishes(const std::vector<MidiPortRef>& available) const {
    std::vector<Wish> wishes;
    const auto wishFor = [&](const MidiPortRef& wanted) -> Wish* {
        const auto found = backend_.available ? resolveMidiPort(available, wanted) : std::optional<MidiPortRef>(wanted);
        if (!found || found->isEmpty() || isEditorOnlyMidiPort(found->name))
            return nullptr;
        for (auto& wish : wishes)
            if (backend_.available ? wish.ref.identifier == found->identifier : wish.ref == *found)
                return &wish;
        wishes.push_back({*found, false, 0, {}, nullptr});
        return &wishes.back();
    };
    for (const auto& clock : clockWanted_)
        if (auto* wish = wishFor(clock.port)) {
            wish->clock = true;
            wish->offsetMs = clock.offsetMs;
        }
    const juce::ScopedLock lock(lock_);
    for (int source = 0; source < kMaxSources; ++source)
        if (sources_[(std::size_t)source].active)
            if (auto* wish = wishFor(sources_[(std::size_t)source].wanted))
                wish->sources.push_back(source);
    return wishes;
}

// Three steps: let go of what is no longer wanted (notes released, a lost clock stopped), open what is missing with
// the lock free, then hand the ports to those who asked. A port that stays is never touched, so a note it holds
// carries on.
void MidiOutPorts::applyPorts(bool reopenClock) {
    auto wishes = collectWishes(availablePorts());
    std::vector<std::shared_ptr<Port>> closed;
    {
        const juce::ScopedLock lock(lock_);
        drainLocked(); // what was queued for a port that now goes, before the rings serve the next set
        for (auto it = ports_.begin(); it != ports_.end();) {
            auto& port = *it;
            const auto wish = std::find_if(wishes.begin(), wishes.end(), [&](const Wish& w) {
                return w.ref.identifier == port->ref.identifier && w.ref.name == port->ref.name;
            });
            const bool stays = wish != wishes.end() && !(reopenClock && port->wantsClock);
            for (int source = 0; source < kMaxSources; ++source) {
                auto& entry = sources_[(std::size_t)source];
                const bool same =
                    stays && std::find(wish->sources.begin(), wish->sources.end(), source) != wish->sources.end();
                if (entry.port == port && !same) {
                    releaseLocked(source);
                    entry.port = nullptr;
                }
            }
            // A synth that was following is told to stop; nothing still queued may start it counting again.
            if (port->wantsClock && (wish == wishes.end() || !wish->clock)) {
                port->clock.clear();
                port->wantsClock = false;
                port->sink(&kStopByte, 1);
            }
            if (stays) {
                wish->port = port;
                ++it;
            } else {
                closed.push_back(port);
                it = ports_.erase(it);
            }
        }
    }
    closed.clear(); // before anything opens: some systems give a port to one owner at a time

    for (auto& wish : wishes)
        if (wish.port == nullptr)
            if (auto sink = backend_.open ? backend_.open(wish.ref) : Sink{}) {
                wish.port = std::make_shared<Port>();
                wish.port->ref = wish.ref;
                wish.port->sink = std::move(sink);
            }
    {
        const juce::ScopedLock lock(lock_);
        int clocks = 0, notes = 0;
        ports_.clear();
        for (auto& wish : wishes) {
            if (wish.port == nullptr)
                continue;
            ports_.push_back(wish.port);
            if (wish.clock && !wish.port->wantsClock)
                clockResync_.store(true, std::memory_order_release); // it learns the song position
            wish.port->wantsClock = wish.clock;
            wish.port->offsetMs = wish.offsetMs;
            clocks += wish.clock ? 1 : 0;
            for (const int source : wish.sources) {
                auto& entry = sources_[(std::size_t)source];
                if (!entry.active)
                    continue;
                ++notes;
                if (entry.port != wish.port) {
                    entry.port = wish.port;
                    generation_[(std::size_t)source].fetch_add(1, std::memory_order_acq_rel);
                }
            }
        }
        clockPorts_.store(clocks, std::memory_order_release);
        notePorts_.store(notes, std::memory_order_release);
    }
    startOrStopSender();
}

void MidiOutPorts::startOrStopSender() {
    if (backend_.testClock)
        return;
    bool any = false;
    {
        const juce::ScopedLock lock(lock_);
        any = !ports_.empty();
    }
    // On a busy machine an ordinary thread can wait a whole scheduler turn, about 10 ms: late enough to hear.
    // The times say what run() does at most: spin for two milliseconds before a message.
    if (any && !isThreadRunning()) {
        const auto options =
            RealtimeOptions{}.withPeriodMs(4.0).withProcessingTimeMs(2.0).withMaximumProcessingTimeMs(4.0);
        if (!startRealtimeThread(options))
            startThread(juce::Thread::Priority::highest);
    } else if (!any && isThreadRunning())
        stopThread(2000);
}

} // namespace synth
