#include "AutomationApplier.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

using HandPhase = HandSlots::Phase;

// Emptied phase first, so a reader never pairs the next parameter with this one's phase.
void freeSlot(HandSlots::Slot& slot) noexcept {
    slot.phase.store(HandPhase::Idle, std::memory_order_release);
    slot.param.store(nullptr, std::memory_order_release);
}

HandSlots::Slot* slotFor(HandSlots& hands, const juce::AudioProcessorParameter* param) noexcept {
    for (auto& slot : hands.slots)
        if (slot.param.load(std::memory_order_relaxed) == param)
            return &slot;
    return nullptr;
}

// The hand has the parameter: follow where it is, which is where the glide back starts.
void holdHand(HandSlots& hands, const juce::AudioProcessorParameter* param) noexcept {
    auto* slot = slotFor(hands, param);
    if (slot == nullptr)
        slot = slotFor(hands, nullptr);
    if (slot == nullptr)
        return; // every slot is taken: this lane comes back without a glide
    slot->heldNormalized = param->getValue();
    slot->seenThisBlock = true;
    slot->phase.store(HandPhase::Held, std::memory_order_release);
    slot->param.store(param, std::memory_order_release);
}

// The value to play for a parameter whose lane says `laneNormalized`: eased from where the hand left it while its glide
// runs, the lane's own otherwise. Two lanes on one parameter share the slot, and only the first moves its clock.
float glideBack(HandSlots& hands, const juce::AudioProcessorParameter* param, float laneNormalized,
                double blockSec) noexcept {
    auto* slot = slotFor(hands, param);
    if (slot == nullptr)
        return laneNormalized;
    if (slot->phase.load(std::memory_order_relaxed) == HandPhase::Held)
        slot->glideLeftSec = AutomationApplier::kReleaseGlideSec;
    if (!slot->seenThisBlock)
        slot->glideLeftSec = std::max(0.0, slot->glideLeftSec - blockSec);
    slot->seenThisBlock = true;
    const double left = slot->glideLeftSec / AutomationApplier::kReleaseGlideSec;
    slot->glideLeft.store(static_cast<float>(left), std::memory_order_relaxed);
    slot->phase.store(HandPhase::Gliding, std::memory_order_release);
    const double t = 1.0 - left;
    const double eased = t * t * (3.0 - 2.0 * t);
    return static_cast<float>(slot->heldNormalized + (laneNormalized - slot->heldNormalized) * eased);
}

// Ends every glide that has landed and every slot no lane played this block: the transport stopped, the lane was
// deleted or turned Off, or its parameter left the graph.
struct HandSweep {
    explicit HandSweep(HandSlots* h) noexcept
        : hands(h) {
        if (hands != nullptr)
            for (auto& slot : hands->slots)
                slot.seenThisBlock = false;
    }
    ~HandSweep() noexcept {
        if (hands == nullptr)
            return;
        for (auto& slot : hands->slots) {
            const bool landed =
                slot.phase.load(std::memory_order_relaxed) == HandPhase::Gliding && slot.glideLeftSec <= 0.0;
            if (slot.param.load(std::memory_order_relaxed) != nullptr && (landed || !slot.seenThisBlock))
                freeSlot(slot);
        }
    }
    HandSlots* hands;
};

} // namespace

void AutomationApplier::applyBlock(const AutomationBindingTable& table, const BlockTimeInfo& info,
                                   const AutomationRecordState* recordState, AutomationUiFeed* uiFeed) noexcept {
    HandSlots* hands = recordState != nullptr ? &recordState->hands : nullptr;
    const HandSweep sweep(hands); // every way out of this function, the early ones too

    // Knobs stay free while the transport is stopped — see the header for why.
    if (!info.playing)
        return;

    const TimelineSnapshot* snapshot = table.snapshot;
    if (snapshot == nullptr || table.bindings.empty())
        return;

    // Bounds are re-derived here rather than trusted: a table is built on the message thread from a
    // snapshot that is immutable afterwards, so these can never fire — but the cost is two loads
    // outside the loop and it keeps an out-of-range index from becoming an audio-thread read of
    // arbitrary memory.
    const auto numLanes = snapshot->lanes.size();
    const auto numPoints = snapshot->points.size();

    // One relaxed load for the whole block rather than one per binding.
    const bool recordArmed = recordState != nullptr && recordState->globalRecordEnable.load(std::memory_order_relaxed);

    for (const auto& binding : table.bindings) {
        // Exactly one of these two is populated on a real binding — see the header.
        juce::AudioProcessorParameter* liveParam =
            binding.param != nullptr ? static_cast<juce::AudioProcessorParameter*>(binding.param) : binding.hostedParam;
        if (liveParam == nullptr || binding.laneIndex < 0)
            continue;

        const auto laneIndex = static_cast<std::size_t>(binding.laneIndex);
        if (laneIndex >= numLanes)
            continue;

        const TimelineSnapshot::LaneInfo& lane = snapshot->lanes[laneIndex];
        if (lane.firstPoint < 0 || lane.numPoints < 0 ||
            static_cast<std::size_t>(lane.firstPoint) + static_cast<std::size_t>(lane.numPoints) > numPoints)
            continue;

        // Record modes — the full table is in the header. Everything here is a compare or a
        // scan of a few relaxed atomic loads; no branch reaches memory the message thread can move.
        if (lane.recordMode == static_cast<int>(LaneRecordMode::Off))
            continue;

        if (lane.recordMode == static_cast<int>(LaneRecordMode::Write)) {
            if (recordArmed)
                continue; // the take is overwriting this span — do not play stale data back into it
        }
        // Whatever the mode (Read included, record armed or not), a hand on this knob wins for as long
        // as it is there and a moment after (AutomationRecorder::kHandLingerMs). A Read lane is only
        // suspended, never written: Read does not capture. When the hand lets go the lane eases back
        // from where the hand left the value over kReleaseGlideSec, so neither the take-over nor the
        // hand-back jumps.
        for (auto* stamp : {binding.ownedByLane, binding.ownedByLaneInMacro})
            if (stamp != nullptr)
                stamp->store(true, std::memory_order_relaxed);
        if (hands != nullptr && recordState->claims.isClaimed(liveParam)) {
            holdHand(*hands, liveParam);
            continue;
        }

        const TimelineSnapshot::Point* points = snapshot->points.data() + lane.firstPoint;

        // Denormalised, in the lane's own units. An empty lane falls back to its range default,
        // which is what the kernel's fallbackValue argument is for.
        const double value = AutomationKernel::evaluate(points, lane.numPoints, info.startPpq,
                                                        static_cast<double>(lane.defaultValue), binding.cursor);

        const auto denormalised = static_cast<float>(value);
        if (!std::isfinite(denormalised))
            continue; // never hand a NaN to NormalisableRange — it jasserts, and it would land in live audio

        // convertTo0to1 clamps into [0, 1] itself, so a lane authored against a wider range pins at
        // the parameter's endpoint. setValue and NOT setValueNotifyingHost: a plain store, no
        // listener notification from the audio thread (see the header). A `hostedParam` binding has
        // no NormalisableRange, so the lane's own range IS the denorm -> 0..1 map (see the header) —
        // the same defensive [0, 1] clamp convertTo0to1 does internally.
        float newNormalized;
        if (binding.param != nullptr) {
            newNormalized = binding.param->convertTo0to1(denormalised);
        } else {
            const double span = static_cast<double>(lane.maxValue) - static_cast<double>(lane.minValue);
            newNormalized =
                span > 0.0
                    ? juce::jlimit(0.0f, 1.0f,
                                   static_cast<float>(
                                       (static_cast<double>(denormalised) - static_cast<double>(lane.minValue)) / span))
                    : 0.0f;
        }

        if (hands != nullptr)
            newNormalized = glideBack(*hands, liveParam, newNormalized,
                                      info.sampleRate > 0.0 ? info.numSamples / info.sampleRate : 0.0);
        liveParam->setValue(newNormalized);

        // Reflect into the UI feed, deduped per binding. NaN != NaN is always true, so a
        // binding's very first write always pushes; every write after that only pushes when the
        // value actually moved.
        if (uiFeed != nullptr && newNormalized != binding.lastPushedNormalized) {
            binding.lastPushedNormalized = newNormalized;
            uiFeed->push({binding.nodeID.uid, liveParam, newNormalized});
        }
    }
}

} // namespace synth
