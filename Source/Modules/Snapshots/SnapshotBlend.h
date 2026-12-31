// SnapshotBlend.h -- the audio-thread half of module snapshots: once per block it blends the stored parameter values by
// where the ring sits on the map and writes them into the live parameters.
#pragma once

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

namespace synth {

template <class Table>
class LockFreeHandoff; // Modules/Shapes/LockFreeHandoff.h; not included, this header is wide

/** What the audio thread reads of a module's snapshots. Immutable once published. */
struct SnapshotTable {
    int generation = 0;
    std::vector<float> xs, ys, zs;
    std::vector<float> values; // [snapshot * parameters + parameter], normalised
    std::vector<char> stepped; // per parameter: 1 takes the nearest snapshot's value instead of a blend
    std::vector<char> keptOut; // per parameter: 1 leaves it to its own knob
    int count() const noexcept { return (int)xs.size(); }
};

/** The index of the snapshot nearest to `ring`; without `threeD` the depth does not count. -1 for an empty table. */
int nearestSnapshot(const SnapshotTable& table, const std::array<float, 3>& ring, bool threeD) noexcept;

/** Every parameter's value with the ring at `ring`, into `out` (one per parameter). Needs one snapshot or more. */
void blendSnapshots(const SnapshotTable& table, const std::array<float, 3>& ring, bool threeD, float* out) noexcept;

class SnapshotBlend {
public:
    static constexpr double kReleaseGlideSec = 0.3;
    static constexpr double kMinHandHoldSec = 0.12;

    /** The map controls; `cv` is what the Snap jacks add to them this block. */
    struct Controls {
        juce::AudioParameterFloat* x = nullptr;
        juce::AudioParameterFloat* y = nullptr;
        juce::AudioParameterFloat* z = nullptr;
        juce::AudioParameterBool* threeD = nullptr;
    };

    SnapshotBlend(std::vector<juce::RangedAudioParameter*> params, const Controls& controls);
    ~SnapshotBlend();

    // -- message thread ------------------------------------------------------------------------------------
    /** An empty table hands the parameters back to their knobs. */
    void publish(std::unique_ptr<SnapshotTable> table);
    /** A hand took (`down`) or let go of parameter `index`. */
    void setHandDown(int index, bool down) noexcept;
    bool isHandDown(int index) const noexcept;
    /** The value the message thread last gave parameter `index`. */
    void noteValue(int index, float normalised) noexcept;
    float notedValue(int index) const noexcept;
    /** Set by AutomationApplier each block a lane owns parameter `index`. */
    std::atomic<bool>* laneStamp(int index) noexcept;
    /** The ring where its parameters are now, moved by the modulation of the last block: a ring set by hand reads back
     *  at once, also while no audio runs. */
    std::array<float, 3> currentRing() const noexcept;
    /** The parameters jump to the blend instead of finishing a wait or a glide: a restore just moved them. */
    void dropHolds() noexcept { dropHolds_.store(true, std::memory_order_release); }
    /** How long a released knob keeps its value before it glides back; every module shares it. */
    static void setHandWaitSeconds(double seconds) noexcept;
    static double getHandWaitSeconds() noexcept { return handWaitSec_.load(std::memory_order_relaxed); }

    /** Not while the audio thread runs: forgets holds and glides. */
    void prepare(double sampleRate) noexcept;

    // -- audio thread --------------------------------------------------------------------------------------
    /** One relaxed load while the module has no snapshots. */
    bool isActive() const noexcept { return generation_.load(std::memory_order_relaxed) != 0; }
    void process(const std::array<float, 3>& cv, int numSamples) noexcept;

private:
    struct Slot {
        juce::RangedAudioParameter* param = nullptr;
        bool stepped = false;
        std::atomic<bool> handDown{false};
        std::atomic<bool> touched{false}; // went down since the last block, perhaps already up again
        std::atomic<bool> laneWrote{false};
        std::atomic<bool> valueNoted{false}; // since the hand went down
        std::atomic<float> noted{0.0f};
        // Audio thread only.
        float lastWritten = -1.0f;
        float glideFrom = 0.0f;
        double glideLeftSec = 0.0;
        double waitLeftSec = 0.0;
        bool yielded = false;
    };

    void retire(const SnapshotTable& table) noexcept;
    void play(Slot& slot, float target, double blockSec) noexcept;

    std::vector<Slot> slots_;
    std::vector<float> targets_; // one per slot, audio thread only
    Controls controls_;
    const std::unique_ptr<LockFreeHandoff<SnapshotTable>> handoff_;
    std::atomic<int> generation_{0}; // of the newest table; 0 once the audio thread has let go of the parameters
    std::atomic<bool> dropHolds_{false};
    std::array<std::atomic<float>, 3> modulation_{}; // what the Snap jacks added in the last block
    std::array<float, 3> lastRing_{-1.0f, -1.0f, -1.0f};
    bool lastThreeD_ = false;
    double sampleRate_ = 44100.0;
    inline static std::atomic<double> handWaitSec_{0.25};
};

} // namespace synth
