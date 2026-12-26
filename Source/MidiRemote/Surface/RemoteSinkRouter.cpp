// RemoteSinkRouter: the per-message owner lookup. The table is tiny (one entry per bound surface port,
// at most kMaxRemoteSources), so a linear scan of juce::String compares is both allocation-free and
// faster than anything cleverer.
#include "RemoteSinkRouter.h"

namespace synth::midi {

ProtocolSurface* OwnedSourceTable::find(const juce::String& sourceKey) const noexcept {
    for (const auto& entry : entries)
        if (entry.sourceKey == sourceKey)
            return entry.surface.get();
    return nullptr;
}

// MIDI/AUDIO THREAD. An owned port's every message -- note, CC, sysex, anything -- is consumed here,
// so it never reaches the collector, ExternalMidiModule or a recording take. The ReadGuard
// spans the decode, so the surface (owned by the table) cannot be freed under it.
bool RemoteSinkRouter::handleMessage(const juce::String& sourceKey, const juce::MidiMessage& message) noexcept {
    {
        SnapshotPublisherOf<OwnedSourceTable>::ReadGuard guard(publisher_);
        if (const auto* table = guard.get(); table != nullptr)
            if (auto* surface = table->find(sourceKey); surface != nullptr) {
                if (surface->sharesPort())
                    return handleShared(*surface, sourceKey, message);
                surface->decode(message);
                return true;
            }
    }
    return fallback_.handleMessage(sourceKey, message);
}

// A shared port asks the engine first, so an assignment the user made wins over the surface's automatic job and an
// armed learn moves nothing. The message is consumed unless the user's profile passes mapped messages on: a control
// with nothing assigned drives the mixer, never the patch.
bool RemoteSinkRouter::handleShared(ProtocolSurface& surface, const juce::String& sourceKey,
                                    const juce::MidiMessage& message) noexcept {
    const auto outcome = surface.isDeviceMessage(message)
                             ? SinkOutcome::ignored
                             : fallback_.offerMessage(sourceKey, message, /*skipFollowing=*/surface.jobsActive());
    if (outcome == SinkOutcome::unmapped || outcome == SinkOutcome::ignored)
        surface.decode(message);
    return outcome != SinkOutcome::mappedAndPassed;
}

void RemoteSinkRouter::setOwnedSources(std::vector<OwnedSourceTable::Entry> entries) {
    auto table = std::make_unique<OwnedSourceTable>();
    table->entries = std::move(entries);
    publisher_.publish(std::move(table));
    publisher_.collectRetired();
}

bool RemoteSinkRouter::owns(const juce::String& sourceKey) const noexcept {
    const auto* table = publisher_.live();
    return table != nullptr && table->find(sourceKey) != nullptr;
}

} // namespace synth::midi
