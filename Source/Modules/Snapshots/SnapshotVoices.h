// SnapshotVoices.h -- one ring per voice for a poly module whose notes move the ring: where each voice's note sits on
// the map, and every blended parameter's value there. Audio thread, except prepare() and the dots.
#pragma once

#include "Modules/SchmittTrigger.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Shapes/MorphVoiceCursors.h"
#include "SnapshotBlend.h"

namespace synth {

class SnapshotVoices {
public:
    static constexpr int kVoices = MorphVoiceCursors::kMaxVoices;
    static constexpr double kLeaveGlideSec = 0.1; // turned off under held notes, every ring goes back to the shared one
    static constexpr double kLeaveSettleSec = 0.05; // and the modules' own smoothers catch up before the voices end

    SnapshotVoices(std::vector<juce::RangedAudioParameter*> params, const SnapshotVoicePorts& ports,
                   const juce::AudioParameterBool& poly);

    /** Not while the audio thread runs. */
    void prepare(double sampleRate) noexcept;

    /** What the shared ring did this block. */
    struct Block {
        const SnapshotTable& table;
        bool newTable; // adopted in this block
        std::array<float, 3> ring;
        bool threeD;
        const float* targets; // per parameter
        const juce::AudioBuffer<float>& in;
    };
    /** Moves every voice's ring. False while the notes do not move it: the module then reads its parameters as ever. */
    bool update(const Block& block) noexcept;
    /** Every voice back on the shared ring at once. */
    void stop() noexcept;
    /** The blend owns parameter `slot` this block; `from` and `eased` are its glide after a hand or a lane let go. */
    void drive(int slot, float from, double eased) noexcept;
    /** Something else owns parameter `slot`, for every voice. */
    void yield(int slot) noexcept { driven_[(size_t)slot] = 0; }

    bool isPlaying() const noexcept { return playing_; }
    /** False: the voices play the live parameter. */
    bool drives(int slot) const noexcept { return driven_[(size_t)slot] != 0; }
    /** Voice `voice`'s value of a driven parameter, in the parameter's own range. */
    float value(int slot, int voice) const noexcept { return native_[at(slot, voice)]; }

    /** Any thread. */
    const MorphNoteDots& dots() const noexcept { return dots_; }

private:
    size_t at(int slot, int voice) const noexcept { return (size_t)voice * params_.size() + (size_t)slot; }
    void readInputs(const juce::AudioBuffer<float>& in) noexcept;
    bool isSounding(const MorphVoiceCursors::VoiceInput& in) const noexcept;
    bool stillLeaving(int numSamples) noexcept;
    void followShapes(const std::vector<int>& now) noexcept;

    const std::vector<juce::RangedAudioParameter*> params_;
    const SnapshotVoicePorts ports_;
    const juce::AudioParameterBool& poly_;
    MorphVoiceCursors cursors_;
    std::array<MorphVoiceCursors::VoiceInput, (size_t)kVoices> inputs_{};
    std::array<SchmittTrigger, (size_t)kVoices> gates_{};
    bool gateSeen_ = false;
    bool playing_ = false;
    std::array<int, (size_t)morph::kMaxShapes> ids_{}; // of the snapshots the voices' shape numbers mean
    int idCount_ = 0;
    double leaveLeftSec_ = -1.0; // below 0: not leaving
    double sampleRate_ = 44100.0;
    std::array<std::array<float, 3>, (size_t)kVoices> rings_{};
    bool lastThreeD_ = false;
    // [voice * parameters + slot], sized once.
    std::vector<float> targets_, normalised_, native_;
    std::vector<char> driven_;
    MorphNoteDots dots_;
};

} // namespace synth
