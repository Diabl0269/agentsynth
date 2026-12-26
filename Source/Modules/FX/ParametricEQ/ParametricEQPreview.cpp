// ParametricEQPreview.cpp -- hearing suggested bands before they are added.
// docs/modules/fx-modules.md#trying-a-suggestion.
#include "ParametricEQPreview.h"

#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include <algorithm>

namespace synth::eq {

namespace {
constexpr double kRingSeconds = 0.25;

bool sameShape(const EqSuggestedBand& a, const EqSuggestedBand& b) noexcept {
    return a.type == b.type && a.freqHz == b.freqHz && a.q == b.q;
}
} // namespace

bool EqPreview::set(const void* owner, const std::vector<EqSuggestedBand>& bands, float amount) {
    if (owner_ != nullptr && owner_ != owner)
        return false;
    owner_ = owner;
    // A band that already has a slot keeps it, so dragging Amount or dropping one band never restarts the others.
    std::array<bool, kMaxSuggestedBands> used{};
    std::vector<EqSuggestedBand> added;
    for (const auto& band : bands) {
        size_t slot = 0;
        while (slot < wanted_.size() && (used[slot] || !sameShape(wanted_[slot], band)))
            ++slot;
        if (slot == wanted_.size()) {
            added.push_back(band);
            continue;
        }
        used[slot] = true;
        wanted_[slot].gainDb = band.gainDb * amount;
    }
    for (size_t slot = 0; slot < wanted_.size(); ++slot) {
        if (used[slot])
            continue;
        wanted_[slot].gainDb = 0.0f;
        if (!added.empty()) {
            wanted_[slot] = added.front();
            wanted_[slot].gainDb *= amount;
            added.erase(added.begin());
        }
    }
    publish();
    return true;
}

void EqPreview::clear(const void* owner) {
    if (owner_ == nullptr || owner_ != owner)
        return;
    owner_ = nullptr;
    for (auto& band : wanted_)
        band.gainDb = 0.0f;
    publish();
}

void EqPreview::publish() {
    handoff_.publish(std::make_unique<Bands>(wanted_));
    requested_.store(true, std::memory_order_release);
}

void EqPreview::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    const juce::dsp::ProcessSpec mono{sampleRate, 1, 1};
    for (auto& slot : slots_) {
        slot.coefficients = new Coefs(1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        for (auto& filter : slot.filters) {
            filter.coefficients = slot.coefficients;
            filter.prepare(mono);
            filter.reset();
        }
        slot.gainDb.reset(sampleRate, kFadeSeconds);
        slot.gainDb.setCurrentAndTargetValue(0.0f);
        slot.ringing = 0;
    }
    sounding_ = false;
}

void EqPreview::advance(int numSamples) noexcept {
    if (!isActive() || slots_.front().coefficients == nullptr)
        return;
    // Taken down before the bands are read: a set() that lands during this block raises it again and is not lost.
    requested_.exchange(false, std::memory_order_acquire);
    handoff_.adopt();
    const auto* wanted = handoff_.current();
    if (wanted == nullptr)
        return;
    bool more = false;
    sounding_ = false;
    for (size_t i = 0; i < slots_.size(); ++i) {
        auto& slot = slots_[i];
        const auto& next = (*wanted)[i];
        const bool atRest = !slot.gainDb.isSmoothing() && slot.gainDb.getCurrentValue() == 0.0f;
        if (!sameShape(slot.band, next) && atRest) {
            slot.band = next;
            slot.ringing = 0;
            for (auto& filter : slot.filters)
                filter.reset();
        }
        slot.gainDb.setTargetValue(sameShape(slot.band, next) ? next.gainDb : 0.0f);
        slot.gainDb.skip(numSamples);
        const float gain = slot.gainDb.getCurrentValue();
        if (gain != 0.0f || slot.gainDb.isSmoothing())
            slot.ringing = (int)(kRingSeconds * sampleRate_);
        else
            slot.ringing = std::max(0, slot.ringing - numSamples);
        writeBiquad(slot.band.type, slot.band.freqHz, gain, slot.band.q, sampleRate_,
                    slot.coefficients->getRawCoefficients());
        sounding_ = sounding_ || slot.ringing > 0;
        more = more || next.gainDb != 0.0f || !sameShape(slot.band, next);
    }
    if (more)
        requested_.store(true, std::memory_order_relaxed);
}

void EqPreview::silence() noexcept {
    for (auto& slot : slots_) {
        slot.gainDb.setCurrentAndTargetValue(0.0f);
        slot.ringing = 0;
        for (auto& filter : slot.filters)
            if (filter.coefficients != nullptr)
                filter.reset();
    }
    sounding_ = false;
}

void EqPreview::process(float* samples, int channel, int numSamples) noexcept {
    if (!sounding_)
        return;
    for (auto& slot : slots_) {
        if (slot.ringing == 0)
            continue;
        auto& filter = slot.filters[(size_t)channel];
        for (int i = 0; i < numSamples; ++i)
            samples[i] = filter.processSample(samples[i]);
        filter.snapToZero();
    }
}

} // namespace synth::eq
