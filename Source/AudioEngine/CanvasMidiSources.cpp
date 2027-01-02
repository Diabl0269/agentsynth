// Concern: the notes of canvas modules that tracks record from -- which module has which lane, and what a lane keeps
// of one render pass.
#include "AudioEngine/CanvasMidiSources.h"

#include "Modules/ModuleBase.h"
#include <algorithm>

namespace synth {

namespace {
constexpr const char* kCanvasPrefix = "canvas:";

ModuleBase* moduleWithUuid(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    for (auto* node : graph.getNodes())
        if (node != nullptr && node->properties["uuid"].toString() == uuid)
            return dynamic_cast<ModuleBase*>(node->getProcessor());
    return nullptr;
}
} // namespace

juce::String canvasMidiInputId(const juce::String& nodeUuid) { return kCanvasPrefix + nodeUuid; }

juce::String canvasMidiSourceUuid(const juce::String& midiInputId) {
    return midiInputId.startsWith(kCanvasPrefix) ? midiInputId.fromFirstOccurrenceOf(kCanvasPrefix, false, false)
                                                 : juce::String();
}

// Read on the raw bytes: a juce::MidiMessage longer than a few bytes (SysEx) would allocate here.
void CanvasMidiLane::write(const juce::MidiBuffer& midi) noexcept {
    for (const auto metadata : midi) {
        if (metadata.numBytes != 3)
            continue;
        const int status = metadata.data[0] & 0xf0;
        if (status != 0x80 && status != 0x90)
            continue;
        if (status == 0x90 && metadata.data[2] > 0) {
            const auto channel = static_cast<std::size_t>(metadata.data[0] & 0x0f);
            noteStamps_[channel].store(nextStamp_.fetch_add(1, std::memory_order_relaxed) + 1,
                                       std::memory_order_relaxed);
            noteCounts_[channel].fetch_add(1, std::memory_order_relaxed);
        }
        if (count_ >= kMaxEventsPerPass) {
            overrun_ = true;
            continue;
        }
        auto& event = events_[static_cast<std::size_t>(count_++)];
        event.samplePosition = metadata.samplePosition;
        std::copy(metadata.data, metadata.data + 3, event.bytes);
    }
}

std::uint32_t CanvasMidiLane::getNoteCount(int channel) const noexcept {
    return channel < 1 || channel > kNumChannels
               ? 0
               : noteCounts_[static_cast<std::size_t>(channel - 1)].load(std::memory_order_relaxed);
}

std::uint32_t CanvasMidiLane::getNoteStamp(int channel) const noexcept {
    return channel < 1 || channel > kNumChannels
               ? 0
               : noteStamps_[static_cast<std::size_t>(channel - 1)].load(std::memory_order_relaxed);
}

// By type and not by "sends MIDI": an arpeggiator or a Track In sends notes too, but only the ones it was given.
bool CanvasMidiSources::canRecordFrom(const juce::AudioProcessor* processor) {
    const auto* module = dynamic_cast<const ModuleBase*>(processor);
    if (module == nullptr)
        return false;
    switch (module->getModuleType()) {
    case ModuleType::Sequencer:
    case ModuleType::PolySequencer:
    case ModuleType::DrumSequencer:
    case ModuleType::MidiKeyboard:
        return true;
    default:
        return false;
    }
}

// A lane stays with its module after the last track lets go of it, so a take in progress keeps its source and an undo
// finds the same one; it is handed on only when every lane is taken.
void CanvasMidiSources::setWanted(const std::vector<juce::String>& uuids, juce::AudioProcessorGraph& graph,
                                  const std::function<void()>& drain) {
    const auto wanted = [&](const juce::String& uuid) {
        return std::find(uuids.begin(), uuids.end(), uuid) != uuids.end();
    };
    for (const auto& uuid : uuids) {
        if (uuid.isEmpty() || sourceFor(uuid) != kNoSource)
            continue;
        auto slot = std::find_if(slots_.begin(), slots_.end(), [](const Slot& s) { return s.uuid.isEmpty(); });
        if (slot == slots_.end()) {
            slot = std::find_if(slots_.begin(), slots_.end(), [&](const Slot& s) { return !wanted(s.uuid); });
            if (slot == slots_.end())
                break; // every lane is listened to: the track records nothing from this module
            if (auto* module = moduleWithUuid(graph, slot->uuid))
                module->setMidiOutLane(nullptr);
            slot->source.store(kNoSource, std::memory_order_release);
            drain(); // the pass running now may still be writing into it
        }
        slot->uuid = uuid;
        slot->source.store(nextSource_++, std::memory_order_release);
    }
    attach(graph);
}

void CanvasMidiSources::attach(juce::AudioProcessorGraph& graph) {
    for (auto& slot : slots_)
        if (slot.uuid.isNotEmpty())
            if (auto* module = moduleWithUuid(graph, slot.uuid))
                module->setMidiOutLane(&slot.lane);
}

int CanvasMidiSources::sourceFor(const juce::String& uuid) const {
    if (uuid.isNotEmpty())
        for (const auto& slot : slots_)
            if (slot.uuid == uuid)
                return slot.source.load(std::memory_order_relaxed);
    return kNoSource;
}

const CanvasMidiSources::Slot* CanvasMidiSources::slotOf(int source) const noexcept {
    if (source >= kFirstSource)
        for (const auto& slot : slots_)
            if (slot.source.load(std::memory_order_acquire) == source)
                return &slot;
    return nullptr;
}

std::uint32_t CanvasMidiSources::getNoteCount(int source, int channel) const noexcept {
    const auto* slot = slotOf(source);
    return slot != nullptr ? slot->lane.getNoteCount(channel) : 0;
}

std::uint32_t CanvasMidiSources::getNoteStamp(int source, int channel) const noexcept {
    const auto* slot = slotOf(source);
    return slot != nullptr ? slot->lane.getNoteStamp(channel) : 0;
}

void CanvasMidiSources::beginPass() noexcept {
    for (auto& slot : slots_)
        slot.lane.clear();
}

} // namespace synth
