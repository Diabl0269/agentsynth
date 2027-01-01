// A module of its own with voices, played by hand: what each voice gets on its Pitch, Gate and audio inputs.
#pragma once

#include "Modules/NoiseModule.h"
#include "Modules/Shapes/MorphPerNote.h"
#include "SnapshotTestRig.h"
#include <cmath>
#include <map>
#include <vector>

namespace snapshot_test {

using synth::ModuleSnapshot;
using synth::MorphPerNote;

/** The first channel of each eight-voice input; -1 for a module without it. */
struct VoiceInputs {
    int pitch, gate, audio;
};

inline const std::map<juce::String, VoiceInputs>& voiceInputs() {
    static const std::map<juce::String, VoiceInputs> inputs{{"Noise", {13, -1, -1}},    {"Oscillator", {0, 20, -1}},
                                                            {"Wavetable", {0, 23, -1}}, {"Filter", {19, -1, 0}},
                                                            {"VCA", {28, 8, 0}},        {"ADSR", {19, 0, -1}}};
    return inputs;
}

inline float hzOf(int note) { return 440.0f * std::exp2((float)(note - 69) / 12.0f); }

/** Both voices play these, so a voice's sound depends on nothing but its snapshot. */
inline constexpr int kNoteA = 57, kNoteB = 60;

class PolyPlayer {
public:
    explicit PolyPlayer(const juce::String& type)
        : inputs_(voiceInputs().at(type)) {
        auto processor = synth::AIStateMapper::createModule(type);
        module_.reset(dynamic_cast<ModuleBase*>(processor.release()));
        set("poly", 1.0f);
        if (auto* noise = dynamic_cast<NoiseModule*>(module_.get()))
            noise->seedNoise(1);
        if (findParameterByID(module_.get(), "randomPhase") != nullptr)
            set("randomPhase", 0.0f);
        module_->setRateAndBufferSizeDetails(kSampleRate, kBlock);
        buffer_.setSize(juce::jmax(module_->getTotalNumInputChannels(), module_->getTotalNumOutputChannels()), kBlock);
    }

    ModuleBase& module() { return *module_; }
    synth::ModuleSnapshots& snapshots() { return *module_->getSnapshots(); }
    void prepare() { module_->prepareToPlay(kSampleRate, kBlock); }
    void set(const juce::String& id, float normalised) {
        auto* p = findParameterByID(module_.get(), id);
        ASSERT_NE(p, nullptr) << id;
        p->setValueNotifyingHost(normalised);
    }
    float get(const juce::String& id) { return findParameterByID(module_.get(), id)->getValue(); }

    /** "A" at the left edge and "B" at the right, both as the module is now, then changed by `change(a, b, params)`;
        the ring on A. */
    template <typename Change>
    void storePair(Change&& change) {
        ModuleSnapshot a = snapshots().capture("A"), b = snapshots().capture("B");
        a.position = {0.0f, 0.5f, 0.5f};
        b.position = {1.0f, 0.5f, 0.5f};
        change(a, b, snapshots().params());
        snapshots().setList({a, b});
        set("snapX", 0.0f);
    }
    /** kNoteA goes to the first snapshot, kNoteB to the second. */
    void notesByHand(float smoothness = 0.0f) {
        MorphPerNote perNote;
        perNote.mode = MorphPerNote::Mode::ByHand;
        perNote.smoothness = smoothness;
        perNote.keys[kNoteA] = 0;
        perNote.keys[kNoteB] = 1;
        snapshots().setPerNote(perNote);
    }

    /** A voice's note; 0 for none. The pitch heard is always `hz`, so notes on two snapshots differ in nothing else
        where the module sounds its pitch. */
    std::array<int, 8> notes{};
    float gate = 0.5f;
    /** Also on for the modulator inputs (the Wavetable's Sync). */
    int toneChannel = -1;

    void block() {
        buffer_.clear();
        for (int v = 0; v < 8; ++v) {
            const int note = notes[(size_t)v];
            if (note <= 0)
                continue;
            juce::FloatVectorOperations::fill(buffer_.getWritePointer(inputs_.pitch + v), hzOf(note), kBlock);
            if (inputs_.gate >= 0)
                juce::FloatVectorOperations::fill(buffer_.getWritePointer(inputs_.gate + v), gate, kBlock);
            if (inputs_.audio >= 0)
                tone(inputs_.audio + v, 220.0);
        }
        if (toneChannel >= 0)
            tone(toneChannel, 300.0);
        position_ += kBlock;
        module_->processBlock(buffer_, midi_);
    }
    const float* out(int channel) const { return buffer_.getReadPointer(channel); }

private:
    void tone(int channel, double hz) {
        for (int i = 0; i < kBlock; ++i)
            buffer_.setSample(channel, i,
                              0.5f * (float)std::sin(juce::MathConstants<double>::twoPi * hz * (double)(position_ + i) /
                                                     kSampleRate));
    }

    VoiceInputs inputs_;
    std::unique_ptr<ModuleBase> module_;
    juce::AudioBuffer<float> buffer_;
    juce::MidiBuffer midi_;
    juce::int64 position_ = 0;
};

} // namespace snapshot_test
