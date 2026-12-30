#include "SnapshotBlend.h"

#include "Modules/Shapes/LockFreeHandoff.h"
#include "Modules/Shapes/MorphShapes.h"
#include "SnapshotVoices.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace synth {

namespace {
float clampUnit(float v) noexcept { return std::isfinite(v) ? juce::jlimit(0.0f, 1.0f, v) : 0.5f; }
} // namespace

int nearestSnapshot(const SnapshotTable& table, const std::array<float, 3>& ring, bool threeD) noexcept {
    int best = -1;
    float bestDistance = std::numeric_limits<float>::max();
    for (int s = 0; s < table.count(); ++s) {
        const float dx = table.xs[(size_t)s] - ring[0];
        const float dy = table.ys[(size_t)s] - ring[1];
        const float dz = threeD ? table.zs[(size_t)s] - ring[2] : 0.0f;
        if (const float d = dx * dx + dy * dy + dz * dz; d < bestDistance) {
            bestDistance = d;
            best = s;
        }
    }
    return best;
}

// Summed as differences from the first snapshot, so a parameter that is the same in all of them stays exactly that.
void blendSnapshots(const SnapshotTable& table, const std::array<float, 3>& ring, bool threeD, float* out) noexcept {
    std::array<float, (size_t)morph::kMaxShapes> weights{};
    const int count = std::min(table.count(), morph::kMaxShapes);
    if (threeD)
        morph::blendWeights3D(table.xs.data(), table.ys.data(), table.zs.data(), count, ring[0], ring[1], ring[2],
                              weights.data());
    else
        morph::blendWeights(table.xs.data(), table.ys.data(), count, ring[0], ring[1], weights.data());
    const size_t numParams = table.stepped.size();
    const float* nearest = table.values.data() + (size_t)nearestSnapshot(table, ring, threeD) * numParams;
    for (size_t p = 0; p < numParams; ++p) {
        if (table.stepped[p] != 0) {
            out[p] = nearest[p];
            continue;
        }
        const float first = table.values[p];
        float sum = 0.0f;
        for (int s = 1; s < count; ++s)
            sum += weights[(size_t)s] * (table.values[(size_t)s * numParams + p] - first);
        out[p] = juce::jlimit(0.0f, 1.0f, first + sum);
    }
}

SnapshotBlend::SnapshotBlend(std::vector<juce::RangedAudioParameter*> params, const Controls& controls)
    : slots_(params.size())
    , targets_(params.size(), 0.0f)
    , controls_(controls)
    , handoff_(std::make_unique<LockFreeHandoff<SnapshotTable>>()) {
    for (size_t i = 0; i < params.size(); ++i) {
        slots_[i].param = params[i];
        slots_[i].stepped = dynamic_cast<const juce::AudioParameterFloat*>(params[i]) == nullptr;
    }
}

SnapshotBlend::~SnapshotBlend() = default;

void SnapshotBlend::addVoices(const SnapshotVoicePorts& ports, const juce::AudioParameterBool& poly) {
    std::vector<juce::RangedAudioParameter*> params;
    for (const auto& slot : slots_)
        params.push_back(slot.param);
    voices_ = std::make_unique<SnapshotVoices>(std::move(params), ports, poly);
}

// The generation goes first: the audio thread may then see it without its table (it plays on with the one it has), but
// never a table it would ignore because it still reads 0.
void SnapshotBlend::publish(std::unique_ptr<SnapshotTable> table) {
    if (!isActive()) // a turn made while nothing blended is over; a hand still on its knob keeps it
        for (auto& slot : slots_)
            slot.touched.store(false, std::memory_order_relaxed);
    generation_.store(table->generation, std::memory_order_release);
    handoff_->publish(std::move(table));
}

// valueNoted falls before the hand goes down, so a hold never replays the value of an earlier one.
void SnapshotBlend::setHandDown(int index, bool down) noexcept {
    auto& slot = slots_[(size_t)index];
    if (down)
        slot.valueNoted.store(false, std::memory_order_relaxed);
    slot.handDown.store(down, std::memory_order_release);
    if (down)
        slot.touched.store(true, std::memory_order_release);
}

bool SnapshotBlend::isHandDown(int index) const noexcept {
    return slots_[(size_t)index].handDown.load(std::memory_order_relaxed);
}

void SnapshotBlend::noteValue(int index, float normalised) noexcept {
    auto& slot = slots_[(size_t)index];
    slot.noted.store(normalised, std::memory_order_relaxed);
    slot.valueNoted.store(true, std::memory_order_release);
}

float SnapshotBlend::notedValue(int index) const noexcept {
    return slots_[(size_t)index].noted.load(std::memory_order_relaxed);
}

std::atomic<bool>* SnapshotBlend::laneStamp(int index) noexcept { return &slots_[(size_t)index].laneWrote; }

std::array<float, 3> SnapshotBlend::currentRing() const noexcept {
    const auto at = [this](const juce::AudioParameterFloat& axis, size_t a) {
        return clampUnit(axis.get() + modulation_[a].load(std::memory_order_relaxed));
    };
    return {at(*controls_.x, 0), at(*controls_.y, 1), at(*controls_.z, 2)};
}

void SnapshotBlend::setHandWaitSeconds(double seconds) noexcept {
    handWaitSec_.store(std::max(0.0, seconds), std::memory_order_relaxed);
}

void SnapshotBlend::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (auto& slot : slots_) {
        slot.laneWrote.store(false, std::memory_order_relaxed);
        slot.touched.store(false, std::memory_order_relaxed);
        slot.glideLeftSec = slot.waitLeftSec = 0.0;
        slot.yielded = false;
    }
    if (voices_ != nullptr)
        voices_->prepare(sampleRate_);
}

void SnapshotBlend::process(const std::array<float, 3>& cv, int numSamples,
                            const juce::AudioBuffer<float>* in) noexcept {
    if (!isActive())
        return;
    const bool adopted = handoff_->adopt();
    const auto* table = handoff_->current();
    if (table == nullptr)
        return;
    if (table->count() == 0) {
        if (adopted)
            retire(*table);
        return;
    }

    const juce::AudioParameterFloat* axes[] = {controls_.x, controls_.y, controls_.z};
    std::array<float, 3> ring{};
    for (size_t a = 0; a < ring.size(); ++a) {
        const float moved = std::isfinite(cv[a]) ? cv[a] : 0.0f;
        ring[a] = clampUnit(axes[a]->get() + moved);
        modulation_[a].store(moved, std::memory_order_relaxed);
    }
    const bool threeD = controls_.threeD->get();
    if (adopted || ring != lastRing_ || threeD != lastThreeD_)
        blendSnapshots(*table, ring, threeD, targets_.data());
    lastRing_ = ring;
    lastThreeD_ = threeD;
    if (dropHolds_.load(std::memory_order_relaxed) && dropHolds_.exchange(false, std::memory_order_acquire))
        for (auto& slot : slots_) {
            slot.touched.store(false, std::memory_order_relaxed);
            slot.waitLeftSec = slot.glideLeftSec = 0.0;
            slot.yielded = false;
        }

    const bool perNote =
        voices_ != nullptr && in != nullptr && voices_->update({*table, adopted, ring, threeD, targets_.data(), *in});
    auto* voices = perNote ? voices_.get() : nullptr;
    const double blockSec = numSamples / sampleRate_;
    for (size_t p = 0; p < slots_.size(); ++p) {
        if (table->keptOut[p] == 0)
            play((int)p, blockSec, voices);
        else if (voices != nullptr)
            voices->yield((int)p);
    }
}

// The last snapshot went: this thread may have written one more blend after the message thread put the resting values
// back, so a parameter that still reads what this thread wrote gets the message thread's value. The exchange keeps a
// table published meanwhile alive.
void SnapshotBlend::retire(const SnapshotTable& table) noexcept {
    for (auto& slot : slots_) {
        const float noted = slot.noted.load(std::memory_order_relaxed);
        if (slot.valueNoted.load(std::memory_order_acquire) && slot.param->getValue() == slot.lastWritten &&
            slot.lastWritten != noted)
            slot.param->setValue(noted);
        slot.glideLeftSec = slot.waitLeftSec = 0.0;
        slot.yielded = false;
    }
    if (voices_ != nullptr)
        voices_->stop();
    int expected = table.generation;
    generation_.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
}

// Who owns a parameter this block, first match wins: a hand on it (and the wait after), an automation lane, the blend.
// Coming back to the blend is a glide from where the value was left, as AutomationApplier does for a lane; a stepped
// parameter has nothing between its values and switches. The owner is the same for every voice; only the blend gives
// each its own value, and after a glide back each arrives at its own.
void SnapshotBlend::play(int index, double blockSec, SnapshotVoices* voices) noexcept {
    auto& slot = slots_[(size_t)index];
    const float target = targets_[(size_t)index];
    if (voices != nullptr)
        voices->yield(index);
    const bool lane =
        slot.laneWrote.load(std::memory_order_relaxed) && slot.laneWrote.exchange(false, std::memory_order_relaxed);
    const bool down = slot.handDown.load(std::memory_order_acquire);
    const bool touched =
        slot.touched.load(std::memory_order_relaxed) && slot.touched.exchange(false, std::memory_order_acquire);
    if (touched && !down) // a key or wheel step ends inside its own call; with no wait it would be undone unheard
        slot.waitLeftSec = std::max(kMinHandHoldSec, handWaitSec_.load(std::memory_order_relaxed));
    else if (down)
        slot.waitLeftSec = handWaitSec_.load(std::memory_order_relaxed);
    else
        slot.waitLeftSec = std::max(0.0, slot.waitLeftSec - blockSec);
    if (lane) {
        slot.yielded = true;
        return;
    }
    if (down || slot.waitLeftSec > 0.0) {
        // Written again only when a blend this thread was finishing landed on top of the hand's value.
        if (slot.valueNoted.load(std::memory_order_acquire)) {
            const float held = slot.noted.load(std::memory_order_relaxed);
            if (slot.param->getValue() != held)
                slot.param->setValue(held);
        }
        slot.yielded = true;
        return;
    }
    if (slot.yielded) {
        slot.yielded = false;
        slot.glideFrom = slot.param->getValue();
        slot.glideLeftSec = slot.stepped ? 0.0 : kReleaseGlideSec;
    }
    float value = target;
    double eased = 1.0;
    if (slot.glideLeftSec > 0.0) {
        slot.glideLeftSec = std::max(0.0, slot.glideLeftSec - blockSec);
        const double t = 1.0 - slot.glideLeftSec / kReleaseGlideSec;
        eased = t * t * (3.0 - 2.0 * t);
        value = glided(slot.glideFrom, target, eased);
    }
    slot.param->setValue(value);
    slot.lastWritten = slot.param->getValue();
    if (voices != nullptr)
        voices->drive(index, slot.glideFrom, eased);
}

} // namespace synth
