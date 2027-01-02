// Concern: the engine's hardware MIDI out -- slots and ports for the Hardware modules, and the hand-over after a pass.
#include "AudioEngine/HardwareMidiOut.h"

#include "AudioEngine/MidiInputSources.h"
#include "Modules/HardwareModule.h"
#include <algorithm>
#include <utility>

namespace synth {

namespace {
// How long ago a key can have been pressed for its message to be in this block: the driver's own delay, and the blocks
// the collector may hold a message back.
constexpr double kEchoWindowMs = 30.0;
constexpr double kEchoWindowBlocks = 3.0;
} // namespace

HardwareMidiOut::HardwareMidiOut(juce::AudioProcessorGraph& graph, MidiInputSources& sources, InputList inputs)
    : graph_(graph)
    , sources_(sources)
    , inputs_(std::move(inputs))
    , ports_(std::make_unique<MidiOutPorts>(guarded(MidiOutPorts::systemBackend())))
    , clock_(std::make_unique<MidiClockOut>(*ports_)) {}

HardwareMidiOut::~HardwareMidiOut() { cancelPendingUpdate(); }

// With the gate shut there are no ports, so nothing a project or a setting asks for can be opened.
MidiOutPorts::Backend HardwareMidiOut::guarded(MidiOutPorts::Backend backend) {
    backend.available = [allowed = allowed_, real = std::move(backend.available)] {
        return allowed->load(std::memory_order_acquire) ? real() : std::vector<MidiPortRef>{};
    };
    return backend;
}

void HardwareMidiOut::setBackendForTest(MidiOutPorts::Backend backend, bool allowed) {
    clock_.reset();
    ports_ = std::make_unique<MidiOutPorts>(guarded(std::move(backend)));
    clock_ = std::make_unique<MidiClockOut>(*ports_);
    allowed_->store(allowed, std::memory_order_release);
    outputs_ = ports_->availablePorts();
}

void HardwareMidiOut::useStandInBackend(MidiOutPorts::Backend backend) {
    setBackendForTest(std::move(backend));
    standIn_ = true;
}

// An input plugged in or out also reaches the engine through its device manager, which says nothing about outputs; this
// connection hears about both.
void HardwareMidiOut::setPortsAllowed(bool allowed) {
    if (standIn_ || allowed_->exchange(allowed, std::memory_order_acq_rel) == allowed)
        return;
    if (allowed)
        deviceList_ = std::make_unique<juce::MidiDeviceListConnection>(
            juce::MidiDeviceListConnection::make([this] { devicesChanged(); }));
    else
        deviceList_.reset();
    devicesChanged();
}

std::vector<MidiPortRef> HardwareMidiOut::offerablePorts() const {
    auto ports = ports_->availablePorts(); // none until allowed
    std::erase_if(ports, [](const MidiPortRef& port) { return isEditorOnlyMidiPort(port.name); });
    return ports;
}

void HardwareMidiOut::devicesChanged() {
    const auto before = std::exchange(outputs_, ports_->availablePorts());
    ports_->devicesChanged();
    refresh();
    if (before != outputs_) // also a card with no port chosen shows what there is to choose
        for (auto* module : hardwareModules())
            module->portChanges().sendChangeMessage();
}

std::vector<HardwareModule*> HardwareMidiOut::hardwareModules() const {
    std::vector<HardwareModule*> modules;
    for (auto* node : graph_.getNodes())
        if (auto* module = dynamic_cast<HardwareModule*>(node->getProcessor()))
            modules.push_back(module);
    return modules;
}

// -- Slots ---------------------------------------------------------------------------------------------------------

int HardwareMidiOut::slotFor(std::uint64_t module) {
    for (int i = 0; i < slotCount_.load(std::memory_order_relaxed); ++i)
        if (owners_[(std::size_t)i].module == module)
            return i;
    int index = slotCount_.load(std::memory_order_relaxed);
    if (index < MidiOutPorts::kMaxSources) {
        ownedSlots_[(std::size_t)index] = std::make_shared<HardwareNoteSlot>();
        ownedSlots_[(std::size_t)index]->inputs = &sources_;
        slots_[(std::size_t)index].store(ownedSlots_[(std::size_t)index].get(), std::memory_order_release);
        slotCount_.store(index + 1, std::memory_order_release);
    } else if (!freeSlots_.empty()) {
        index = freeSlots_.front();
        freeSlots_.pop_front();
    } else {
        return -1;
    }
    owners_[(std::size_t)index] = {module, {}, false};
    return index;
}

void HardwareMidiOut::freeSlot(int index) {
    auto& owner = owners_[(std::size_t)index];
    if (owner.module == 0)
        return;
    owner = {};
    freeSlots_.push_back(index);
}

// Its slot stays taken until the refresh that finds it missing: nobody else may use it while a pass can still hold it.
void HardwareMidiOut::moduleGone(std::uint64_t module) {
    for (int i = 0; i < slotCount_.load(std::memory_order_relaxed); ++i)
        if (owners_[(std::size_t)i].module == module)
            ports_->retireSource(i);
}

std::uint32_t HardwareMidiOut::ownInputsOf(const MidiPortRef& port, const std::vector<MidiPortRef>& inputs) const {
    std::uint32_t mask = 0;
    if (const auto output = resolveMidiPort(outputs_, port))
        for (const int index : inputsPairedWithOutput(*output, outputs_, inputs))
            if (const int source = sources_.findSource(inputs[(std::size_t)index].identifier); source >= 0)
                mask |= 1u << source;
    return mask;
}

void HardwareMidiOut::retireMissing(const std::vector<HardwareModule*>& modules) {
    bool any = false;
    for (int i = 0; i < slotCount_.load(std::memory_order_relaxed); ++i) {
        const auto owner = owners_[(std::size_t)i].module;
        const bool here = std::any_of(modules.begin(), modules.end(),
                                      [&](const auto* module) { return module->getInstanceSerial() == owner; });
        if (owner != 0 && !here) {
            ports_->retireSource(i);
            freeSlot(i);
            any = true;
        }
    }
    if (any)
        ports_->devicesChanged(); // closes what only they were using
}

void HardwareMidiOut::refresh() {
    const auto modules = hardwareModules();
    retireMissing(modules);
    if (modules.empty())
        return;
    const auto inputs = inputs_ ? inputs_() : std::vector<MidiPortRef>{};
    for (auto* module : modules) {
        const int index = slotFor(module->getInstanceSerial());
        if (index < 0)
            continue;
        auto& owner = owners_[(std::size_t)index];
        ownedSlots_[(std::size_t)index]->ownInputs.store(ownInputsOf(module->getPort(), inputs),
                                                         std::memory_order_release);
        if (!owner.started || owner.wanted != module->getPort()) {
            owner.wanted = module->getPort();
            ports_->setNotePort(index, owner.wanted);
            owner.started = true;
        }
        if (module->getSlotIndex() != index)
            module->connect(ownedSlots_[(std::size_t)index], index, weak_from_this());
        module->setPortStatus(module->getPort().isEmpty()     ? HardwareModule::PortStatus::None
                              : ports_->isNotePortOpen(index) ? HardwareModule::PortStatus::Connected
                                                              : HardwareModule::PortStatus::NotConnected);
    }
}

// -- Audio thread --------------------------------------------------------------------------------------------------

void HardwareMidiOut::beginCallback(double wallMs, int numSamples, double sampleRate) noexcept {
    wallMs_ = wallMs;
    windowMs_ = kEchoWindowMs + (sampleRate > 0.0 ? kEchoWindowBlocks * 1000.0 * numSamples / sampleRate : 0.0);
}

// The generation is read here, once, before any module renders: a release that happens while the graph runs then makes
// everything this pass writes out of date.
void HardwareMidiOut::beginPass(bool live) noexcept {
    live_ = live;
    const int count = slotCount_.load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i) {
        auto& slot = *slots_[(std::size_t)i].load(std::memory_order_acquire);
        slot.sending = live;
        slot.generation = ports_->generation(i);
        slot.nowMs = wallMs_;
        slot.windowMs = windowMs_;
        slot.rendered = slot.overflowed = false;
        slot.count = 0;
    }
}

// A module that did not render (its track is frozen, or it just left the graph) cannot let go of its notes itself, and
// one whose slot ran over has lost events that may have been note-offs: the sender lets go for both.
void HardwareMidiOut::finishPass(double passStartMs, double msPerSample) noexcept {
    const int count = slotCount_.load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i) {
        auto& slot = *slots_[(std::size_t)i].load(std::memory_order_acquire);
        const bool rendered = live_ && slot.rendered;
        if (slot.overflowed || (slot.renderedLastPass && !rendered))
            ports_->panic(i);
        else if (rendered)
            for (int e = 0; e < slot.count; ++e) {
                const auto& event = slot.events[(std::size_t)e];
                ports_->pushNote(i, slot.generation, event.data, event.size, passStartMs + event.sample * msPerSample);
            }
        slot.renderedLastPass = rendered;
    }
}

} // namespace synth
