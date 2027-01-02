// Concern: the MIDI clock output -- the block's clock events, timed, handed to the shared output ports.
#include "AudioEngine/MidiClockOut.h"

namespace synth {

namespace {
std::unique_ptr<MidiOutPorts> portsFor(MidiClockOut::Opener opener) {
    MidiOutPorts::Backend backend;
    backend.open = [opener = std::move(opener)](const MidiPortRef& port) {
        return opener ? opener({port.identifier, port.name}) : MidiClockOut::Sink{};
    };
    return std::make_unique<MidiOutPorts>(std::move(backend));
}
} // namespace

MidiClockOut::MidiClockOut()
    : MidiClockOut(std::make_unique<MidiOutPorts>(MidiOutPorts::systemBackend())) {}

MidiClockOut::MidiClockOut(Opener opener)
    : MidiClockOut(portsFor(std::move(opener))) {}

MidiClockOut::MidiClockOut(std::unique_ptr<MidiOutPorts> ports)
    : owned_(std::move(ports))
    , ports_(*owned_) {}

MidiClockOut::MidiClockOut(MidiOutPorts& ports)
    : ports_(ports) {}

MidiClockOut::~MidiClockOut() = default;

void MidiClockOut::setPorts(const std::vector<MidiClockPort>& ports) {
    std::vector<MidiOutPorts::ClockPort> wanted;
    for (const auto& port : ports)
        wanted.push_back({{port.identifier, port.name}, port.offsetMs});
    ports_.setClockPorts(std::move(wanted));
}

void MidiClockOut::reopen() { ports_.reopenClockPorts(); }

void MidiClockOut::onBlock(const BlockTimeInfo& block, double wallMs, int sampleOffset, double latencyMs) noexcept {
    if (ports_.numClockPorts() == 0) {
        if (wasActive_) {
            generator_.reset();
            wasActive_ = false;
        }
        return;
    }
    wasActive_ = true;
    if (ports_.takeClockResync())
        generator_.resync();
    const int count = generator_.generate(block, scratch_.data(), (int)scratch_.size());
    const double msPerSample = block.sampleRate > 0.0 ? 1000.0 / block.sampleRate : 0.0;
    for (int i = 0; i < count; ++i) {
        const auto& event = scratch_[(std::size_t)i];
        const double dueMs = wallMs + latencyMs + (double)(sampleOffset + event.sampleOffset) * msPerSample;
        ports_.pushClock(event.data, event.size, dueMs, latencyMs);
    }
}

} // namespace synth
