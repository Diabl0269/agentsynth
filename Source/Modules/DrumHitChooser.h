// Which hits of the track's drum clips sound: each hit's own Density and Variation from the snapshot, moved by the
// knobs of the Drum Kits the track plays. Track In asks it at play time, so a knob or its cable is heard at once and
// the clip itself never changes. docs/timeline/drum-machine.md#density-chance-and-variation.
#pragma once

#include "Modules/DrumKit/DrumClipControls.h"
#include "Timeline/DrumDensity.h"
#include "Timeline/TimelineSnapshot.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace synth {

class DrumHitChooser {
public:
    /** Kits past this many on one track do not move its clips. */
    static constexpr int kMaxKits = 4;

    /** Message thread. The kits this track plays, replacing the earlier ones. The audio thread may still be reading a
     *  replaced one, so every kit ever linked is kept until this object goes. */
    void link(const std::vector<DrumClipControls::Ptr>& kits);
    /** Message thread. */
    int linkedKitCount() const noexcept;

    /** Any thread: as of the last block. */
    DrumBeatNow now() const noexcept;

    /** Audio thread, once per block: takes up what the knobs read now. `pass` is only passed on to now(). */
    void beginBlock(std::int64_t pass) noexcept;
    /** Audio thread. Whether the hit sounds on `pass`. A hit of several events keeps the answer its first one got. */
    bool sounds(const TimelineSnapshot::DrumHit& hit, std::int64_t pass) noexcept;
    /** Audio thread. The song starts, jumps or stops: no hit is under way. */
    void forgetHits() noexcept;

private:
    struct Decision {
        std::uint64_t id = 0; // 0 = none
        bool sounds = false;
    };

    std::array<std::atomic<const DrumClipControls*>, kMaxKits> kits_{};
    std::vector<DrumClipControls::Ptr> kept_; // message thread
    std::atomic<double> shownDensity_{kDrumDensityAsDrawn}, shownVariation_{0.0};
    std::atomic<std::int64_t> shownPass_{0};
    // Audio thread only from here on.
    double density_ = kDrumDensityAsDrawn; // of the whole beat; may lie outside 0..1 with a cable
    double variation_ = 0.0;
    std::array<Decision, 64> decisions_{};
    std::size_t nextDecision_ = 0;
};

} // namespace synth
