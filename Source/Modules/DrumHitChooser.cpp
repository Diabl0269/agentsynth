#include "DrumHitChooser.h"
#include <algorithm>

namespace synth {

void DrumHitChooser::link(const std::vector<DrumClipControls::Ptr>& kits) {
    for (const auto& kit : kits)
        if (kit != nullptr && std::find(kept_.begin(), kept_.end(), kit) == kept_.end())
            kept_.push_back(kit);
    for (std::size_t i = 0; i < kits_.size(); ++i)
        kits_[i].store(i < kits.size() ? kits[i].get() : nullptr, std::memory_order_release);
}

int DrumHitChooser::linkedKitCount() const noexcept {
    return (int)std::count_if(kits_.begin(), kits_.end(),
                              [](const auto& kit) { return kit.load(std::memory_order_relaxed) != nullptr; });
}

void DrumHitChooser::beginBlock(std::int64_t pass) noexcept {
    density_ = kDrumDensityAsDrawn;
    variation_ = 0.0;
    for (const auto& slot : kits_)
        if (const auto* kit = slot.load(std::memory_order_acquire)) {
            density_ += (double)kit->density.load(std::memory_order_relaxed) - kDrumDensityAsDrawn;
            variation_ += (double)kit->variation.load(std::memory_order_relaxed);
        }
    shownDensity_.store(density_, std::memory_order_relaxed);
    shownVariation_.store(variation_, std::memory_order_relaxed);
    shownPass_.store(pass, std::memory_order_relaxed);
}

DrumBeatNow DrumHitChooser::now() const noexcept {
    return {shownDensity_.load(std::memory_order_relaxed), shownVariation_.load(std::memory_order_relaxed),
            shownPass_.load(std::memory_order_relaxed)};
}

bool DrumHitChooser::sounds(const TimelineSnapshot::DrumHit& hit, std::int64_t pass) noexcept {
    const auto decide = [&] {
        return drumHitSounds({hit.threshold, hit.key}, combinedDrumDensity(hit.density, density_),
                             std::clamp(hit.variation + variation_, 0.0, 1.0), hit.seed, pass);
    };
    if (!hit.severalEvents)
        return decide();
    // Named by what the hit is, not by where the snapshot holds it: an edit may republish between two of its events.
    const auto id = TimelineSnapshot::mixHash(hit.key ^ ((std::uint64_t)hit.seed << 32), (std::uint64_t)pass) | 1u;
    for (const auto& decision : decisions_)
        if (decision.id == id)
            return decision.sounds;
    auto& slot = decisions_[nextDecision_];
    nextDecision_ = (nextDecision_ + 1) % decisions_.size();
    slot = {id, decide()};
    return slot.sounds;
}

void DrumHitChooser::forgetHits() noexcept {
    decisions_.fill({});
    nextDecision_ = 0;
}

} // namespace synth
