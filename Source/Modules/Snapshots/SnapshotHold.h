// SnapshotHold.h -- who owns a blended parameter for one block. Shared by a module's own parameters (SnapshotBlend) and
// a hosted plugin's (HostedSnapshotBlend), which only differ in how a value is read and written. Audio thread.
#pragma once

#include "SnapshotBlend.h"
#include <algorithm>
#include <utility>

namespace synth {

// First match wins: a hand on it (and the wait after), an automation lane, the blend. Coming back to the blend is a
// glide from where the value was left, as AutomationApplier does for a lane; a stepped parameter has nothing between
// its values and switches. The second value is how far that glide has come, 1 when there is none.
template <class Read, class Write>
std::pair<SnapshotBlend::Owner, double> playHold(SnapshotBlend::Hold& slot, bool stepped, float target, double blockSec,
                                                 const Read& read, const Write& write) noexcept {
    using Owner = SnapshotBlend::Owner;
    const bool lane =
        slot.laneWrote.load(std::memory_order_relaxed) && slot.laneWrote.exchange(false, std::memory_order_relaxed);
    const bool down = slot.handDown.load(std::memory_order_acquire);
    const bool touched =
        slot.touched.load(std::memory_order_relaxed) && slot.touched.exchange(false, std::memory_order_acquire);
    if (touched && !down) // a key or wheel step ends inside its own call; with no wait it would be undone unheard
        slot.waitLeftSec = std::max(SnapshotBlend::kMinHandHoldSec, SnapshotBlend::getHandWaitSeconds());
    else if (down)
        slot.waitLeftSec = SnapshotBlend::getHandWaitSeconds();
    else
        slot.waitLeftSec = std::max(0.0, slot.waitLeftSec - blockSec);
    if (lane) {
        slot.yielded = true;
        return {Owner::Lane, 1.0};
    }
    if (down || slot.waitLeftSec > 0.0) {
        // Written again only when a blend this thread was finishing landed on top of the hand's value.
        if (slot.valueNoted.load(std::memory_order_acquire)) {
            const float held = slot.noted.load(std::memory_order_relaxed);
            if (read() != held)
                write(held);
        }
        slot.yielded = true;
        return {Owner::Hand, 1.0};
    }
    if (slot.yielded) {
        slot.yielded = false;
        slot.glideFrom = read();
        slot.glideLeftSec = stepped ? 0.0 : SnapshotBlend::kReleaseGlideSec;
    }
    float value = target;
    double eased = 1.0;
    if (slot.glideLeftSec > 0.0) {
        slot.glideLeftSec = std::max(0.0, slot.glideLeftSec - blockSec);
        const double t = 1.0 - slot.glideLeftSec / SnapshotBlend::kReleaseGlideSec;
        eased = t * t * (3.0 - 2.0 * t);
        value = SnapshotBlend::glided(slot.glideFrom, target, eased);
    }
    write(value);
    return {Owner::Blend, eased};
}

} // namespace synth
