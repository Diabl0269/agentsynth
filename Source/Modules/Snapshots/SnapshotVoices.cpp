#include "SnapshotVoices.h"

#include <algorithm>

namespace synth {

namespace {
constexpr float kAudibleLevel = 1.0e-4f; // about -80 dBFS
constexpr float kGateThreshold = 0.1f;   // the oscillators' restart level, so both see the same notes
const MorphPerNote kNotesOff;
} // namespace

SnapshotVoices::SnapshotVoices(std::vector<juce::RangedAudioParameter*> params, const SnapshotVoicePorts& ports,
                               const juce::AudioParameterBool& poly)
    : params_(std::move(params))
    , ports_(ports)
    , poly_(poly)
    , targets_(params_.size() * (size_t)kVoices, 0.0f)
    , normalised_(targets_.size(), -1.0f)
    , native_(targets_.size(), 0.0f)
    , driven_(params_.size(), 0) {}

void SnapshotVoices::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    cursors_.prepare(sampleRate);
    stop();
}

void SnapshotVoices::stop() noexcept {
    cursors_.reset();
    for (auto& gate : gates_)
        gate.reset();
    gateSeen_ = false;
    playing_ = false;
    leaveLeftSec_ = -1.0;
    dots_.clear();
}

// A gate that never opened may just as well be unpatched. That only matters where audio can show the notes instead: a
// module with no audio input goes by its pitch either way.
void SnapshotVoices::readInputs(const juce::AudioBuffer<float>& in) noexcept {
    const int numSamples = in.getNumSamples();
    const auto channel = [&](int base, int v) {
        return base >= 0 && base + v < in.getNumChannels() ? in.getReadPointer(base + v) : nullptr;
    };
    for (int v = 0; v < kVoices; ++v) {
        auto& voice = inputs_[(size_t)v];
        const float* pitch = channel(ports_.pitch, v);
        voice.pitchStartHz = pitch != nullptr ? pitch[0] : 0.0f;
        voice.pitchEndHz = pitch != nullptr ? pitch[numSamples - 1] : 0.0f;
        voice.audible = false;
        for (const int base : {ports_.audio, ports_.audioRight})
            if (!voice.audible && channel(base, v) != nullptr)
                voice.audible = in.getMagnitude(base + v, 0, numSamples) > kAudibleLevel;
        voice.gateRose = false;
        if (const float* gate = channel(ports_.gate, v); gate != nullptr)
            for (int s = 0; s < numSamples; ++s)
                voice.gateRose |= gates_[(size_t)v].process(gate[s], kGateThreshold) == SchmittTrigger::Edge::Rising;
        voice.gateHigh = gates_[(size_t)v].high;
        gateSeen_ = gateSeen_ || voice.gateRose;
    }
    for (auto& voice : inputs_)
        voice.hasGate = ports_.gate >= 0 && (gateSeen_ || ports_.audio < 0);
}

// Turned off while notes play, the voices go back to the shared ring in a glide of their own and stay until the
// module's smoothers have caught up, so the module can leave its per-voice path without a step.
bool SnapshotVoices::stillLeaving(int numSamples) noexcept {
    if (leaveLeftSec_ < 0.0) {
        leaveLeftSec_ = kLeaveGlideSec + kLeaveSettleSec;
        cursors_.glideToShared();
        return true;
    }
    leaveLeftSec_ -= numSamples / sampleRate_;
    return leaveLeftSec_ > 0.0;
}

// The list changed under held notes: each keeps its snapshot wherever it went, by its id.
void SnapshotVoices::followShapes(const std::vector<int>& now) noexcept {
    std::array<int, (size_t)morph::kMaxShapes> movedTo{};
    for (int i = 0; i < idCount_; ++i) {
        const auto found = std::find(now.begin(), now.end(), ids_[(size_t)i]);
        movedTo[(size_t)i] = found != now.end() ? (int)(found - now.begin()) : -1;
    }
    cursors_.remapShapes(movedTo.data(), idCount_);
}

bool SnapshotVoices::isSounding(const MorphVoiceCursors::VoiceInput& in) const noexcept {
    if (in.hasGate && gateSeen_)
        return in.gateHigh;
    return ports_.audio >= 0 ? in.audible : in.pitchEndHz > 0.0f;
}

bool SnapshotVoices::update(const Block& block) noexcept {
    const auto& table = block.table;
    const int numSamples = block.in.getNumSamples();
    const bool wanted = table.perNote != nullptr && table.perNote->mode != MorphPerNote::Mode::Off && poly_.get();
    if (numSamples <= 0 || (!wanted && !playing_))
        return playing_;
    if (!wanted && (!poly_.get() || !stillLeaving(numSamples))) {
        stop();
        return false;
    }
    if (wanted)
        leaveLeftSec_ = -1.0;
    const bool starting = !playing_;
    playing_ = true;
    if (block.newTable && !starting)
        followShapes(table.ids);
    if (block.newTable || starting) {
        idCount_ = std::min((int)table.ids.size(), (int)ids_.size());
        std::copy_n(table.ids.begin(), idCount_, ids_.begin());
    }

    if (wanted)
        readInputs(block.in);
    else
        inputs_ = {}; // a note that starts while the voices leave would hold them back
    MorphVoiceCursors::Settings settings;
    const auto& perNote = table.perNote != nullptr ? *table.perNote : kNotesOff;
    settings.mode = perNote.mode;
    settings.smoothness =
        wanted ? perNote.smoothness : (float)(kLeaveGlideSec / (double)MorphPerNote::kMaxGlideSeconds);
    settings.keys = perNote.keys.data();
    const MorphVoiceCursors::ShapeMap map{table.count(),         table.xs.data(), table.ys.data(),
                                          table.orderByX.data(), table.zs.data(), {}};
    cursors_.update(inputs_.data(), kVoices, numSamples, settings, map, block.ring[0], block.ring[1], block.ring[2]);

    const bool redo = starting || block.newTable || block.threeD != lastThreeD_;
    lastThreeD_ = block.threeD;
    for (int v = 0; v < kVoices; ++v) {
        const std::array<float, 3> ring{cursors_.getX(v), cursors_.getY(v), cursors_.getZ(v)};
        float* targets = targets_.data() + at(0, v);
        if (ring == block.ring)
            std::copy_n(block.targets, params_.size(), targets);
        else if (redo || ring != rings_[(size_t)v])
            blendSnapshots(table, ring, block.threeD, targets);
        rings_[(size_t)v] = ring;
        const auto& in = inputs_[(size_t)v];
        dots_.store(v, cursors_, isSounding(in));
    }
    return true;
}

// convertFrom0to1 is what the parameter's own setValue does, so a voice at the shared value reads the same number.
void SnapshotVoices::drive(int slot, float from, double eased) noexcept {
    driven_[(size_t)slot] = 1;
    const auto& param = *params_[(size_t)slot];
    for (int v = 0; v < kVoices; ++v) {
        const size_t i = at(slot, v);
        const float value = eased < 1.0 ? SnapshotBlend::glided(from, targets_[i], eased) : targets_[i];
        if (value == normalised_[i])
            continue;
        normalised_[i] = value;
        native_[i] = param.convertFrom0to1(value);
    }
}

} // namespace synth
