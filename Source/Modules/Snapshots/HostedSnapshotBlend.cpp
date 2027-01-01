#include "HostedSnapshotBlend.h"

#include "MacroSnapshots.h"
#include "Modules/Shapes/LockFreeHandoff.h"
#include "SnapshotHold.h"
#include <algorithm>

namespace synth {

HostedSnapshotBlend::HostedSnapshotBlend(int maxParameters)
    : handoff_(std::make_unique<LockFreeHandoff<HostedSnapshotTable>>())
    , targets_((size_t)maxParameters, 0.0f)
    , modOf_((size_t)maxParameters, nullptr)
    , playing_((size_t)maxParameters) {}

HostedSnapshotBlend::~HostedSnapshotBlend() = default;

// Active stays on once a table went over: an empty one still has parameters to let go of.
void HostedSnapshotBlend::publish(std::unique_ptr<HostedSnapshotTable> table) {
    jassert(table->params.size() <= targets_.size());
    handoff_->publish(std::move(table));
    active_.store(true, std::memory_order_release);
}

void HostedSnapshotBlend::prepare(double sampleRate) noexcept {
    sampleRate_.store(sampleRate > 0.0 ? sampleRate : 44100.0, std::memory_order_relaxed);
    for (int i = 0; i < numPlaying_; ++i)
        playing_[(size_t)i].slot->forget();
    forceAll_ = true;
}

// A parameter that left the blend gets the message thread's value, unless something else has moved it since: this
// thread may have written one more blend after the message thread put the resting value back.
bool HostedSnapshotBlend::adoptTable(juce::AudioPluginInstance& instance, const HostedSnapshotTable& table,
                                     std::span<const ModSlot> modSlots) noexcept {
    ++epoch_;
    bool wrote = false;
    const auto count = table.core.count() > 0 ? table.params.size() : 0;
    for (size_t p = 0; p < count; ++p)
        if (table.core.keptOut[p] == 0)
            table.slots[p]->epoch = epoch_;
    const auto& params = instance.getParameters();
    for (int i = 0; i < numPlaying_; ++i) {
        auto& [slot, index] = playing_[(size_t)i];
        if (slot->epoch == epoch_)
            continue;
        slot->glideLeftSec = slot->waitLeftSec = 0.0;
        slot->yielded = false;
        if (playingBinding_ != table.binding || table.instance != &instance || index >= params.size() ||
            !slot->valueNoted.load(std::memory_order_acquire))
            continue;
        const float noted = slot->noted.load(std::memory_order_relaxed);
        if (slot->writtenTo == nullptr) {
            if (params[index]->getValue() == slot->readBack && slot->lastWritten != noted) {
                params[index]->setValue(noted);
                wrote = true;
            }
            continue;
        }
        for (const auto& mod : modSlots)
            if (mod.param == index && mod.base == slot->writtenTo && mod.base->load() == slot->lastWritten) {
                mod.base->store(noted, std::memory_order_relaxed);
                wrote = true;
            }
    }
    numPlaying_ = 0;
    for (size_t p = 0; p < count; ++p)
        if (table.core.keptOut[p] == 0)
            playing_[(size_t)numPlaying_++] = {table.slots[p], table.params[p]};
    playingBinding_ = table.binding;
    return wrote;
}

bool HostedSnapshotBlend::adopt(juce::AudioPluginInstance& instance, std::span<const ModSlot> modSlots) noexcept {
    if (!isActive() || !handoff_->adopt())
        return false;
    adopted_ = true;
    const auto* table = handoff_->current();
    return table != nullptr && adoptTable(instance, *table, modSlots);
}

// `instance` is the one this block renders; a table made for another is skipped, so an index never reaches a plugin it
// was not looked up in. The retired instance outlives the block that loaded it, so its address is not reused meanwhile.
void HostedSnapshotBlend::process(juce::AudioPluginInstance& instance, std::array<float, 3> ring, bool threeD,
                                  int numSamples, std::span<ModSlot> modSlots) noexcept {
    if (!isActive())
        return;
    const bool adopted = std::exchange(adopted_, false);
    const auto* table = handoff_->current();
    if (table == nullptr || table->instance != &instance || table->core.count() == 0)
        return;
    if (const auto* shared = table->core.ring.get()) {
        ring = shared->at();
        threeD = shared->threeD();
    }

    if (adopted || ring != lastRing_ || threeD != lastThreeD_)
        blendSnapshots(table->core, ring, threeD, targets_.data());
    lastRing_ = ring;
    lastThreeD_ = threeD;

    const size_t count = table->params.size();
    std::fill_n(modOf_.begin(), count, nullptr);
    for (auto& mod : modSlots) {
        const auto found = std::lower_bound(table->byParam.begin(), table->byParam.end(), std::pair{mod.param, -1});
        if (mod.param >= 0 && found != table->byParam.end() && found->first == mod.param)
            modOf_[(size_t)found->second] = &mod;
    }

    const bool drop =
        dropHolds_.load(std::memory_order_relaxed) && dropHolds_.exchange(false, std::memory_order_acquire);
    const bool force = adopted || drop || std::exchange(forceAll_, false);
    const double blockSec = numSamples / sampleRate_.load(std::memory_order_relaxed);
    const auto& params = instance.getParameters();
    bool wrote = false;
    for (size_t p = 0; p < count; ++p) {
        if (table->core.keptOut[p] != 0 || table->params[p] >= params.size())
            continue;
        auto& slot = *table->slots[p];
        if (drop) {
            slot.touched.store(false, std::memory_order_relaxed);
            slot.waitLeftSec = slot.glideLeftSec = 0.0;
            slot.yielded = false;
        }
        wrote = play(*params[table->params[p]], slot, table->core.stepped[p] != 0, targets_[p], blockSec, modOf_[p],
                     force) ||
                wrote;
    }
    if (wrote)
        lastWriteMs_.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
}

// True when the blend or a lane gave the parameter a value. An unchanged value is not written again, so a resting ring
// costs the plugin nothing; the comparison is with what was asked for, since a plugin may round. `force` looks at the
// live value too, for a parameter something else may have moved. A lane writes the parameter itself, and applyModSlots
// takes that for the base as it always did.
bool HostedSnapshotBlend::play(juce::AudioProcessorParameter& param, HostedSlot& slot, bool stepped, float target,
                               double blockSec, ModSlot* mod, bool force) noexcept {
    std::atomic<float>* const base = mod != nullptr ? mod->base : nullptr;
    force = force || slot.yielded || slot.writtenTo != base;
    if (slot.reassert.load(std::memory_order_relaxed) && slot.reassert.exchange(false, std::memory_order_acquire))
        force = true;
    slot.writtenTo = base;
    bool wrote = false;
    const auto read = [&] { return base != nullptr ? base->load(std::memory_order_relaxed) : param.getValue(); };
    const auto write = [&](float value) {
        if (value == slot.lastWritten && (!force || read() == slot.readBack))
            return;
        slot.lastWritten = value;
        slot.played.store(value, std::memory_order_relaxed);
        if (read() != value) {
            if (base != nullptr)
                base->store(value, std::memory_order_relaxed);
            else
                param.setValue(value);
            writes_.fetch_add(1, std::memory_order_release);
            wrote = true;
        }
        slot.readBack = read();
    };
    const auto owner = playHold(slot, stepped, target, blockSec, read, write).first;
    if (mod != nullptr)
        mod->driven = owner != SnapshotBlend::Owner::Lane;
    return wrote || owner == SnapshotBlend::Owner::Lane;
}

} // namespace synth
