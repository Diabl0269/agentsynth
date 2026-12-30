#pragma once

#include "Modules/ModTargetList.h"
#include "Modules/ModuleBase.h"
#include "Modules/Shapes/LockFreeHandoff.h"
#include "SequencerCables.h"
#include "SequencerClock.h"
#include "SequencerLanes.h"
#include "SequencerPattern.h"
#include "SequencerPlayer.h"
#include "SequencerPreview.h"
#include "SequencerScaleSnap.h"
#include <array>
#include <atomic>
#include <optional>

namespace synth {

/** Parameter ids shared by the card, the tools and the tests. */
namespace sequencer_ids {
inline constexpr const char* kRun = "run";
inline constexpr const char* kBpm = "bpm";
inline constexpr const char* kSync = "syncToTransport";
inline constexpr const char* kSteps = "steps";
inline constexpr const char* kRate = "rate";
inline constexpr const char* kTranspose = "transpose";
inline constexpr const char* kGate = "gate";
inline constexpr const char* kVelocity = "velocity";
inline constexpr const char* kChance = "chance";
inline constexpr const char* kScaleRoot = "scaleRoot";
inline constexpr const char* kScale = "scale";
inline constexpr const char* kFollowSongKey = "followSongKey";
} // namespace sequencer_ids

/** What Sequencer and Poly Sequencer share: the whole-pattern parameters, the pattern as module state, and the
 *  playback. The subclasses only choose mono or poly and their name. */
class SequencerModuleBase : public ModuleBase {
public:
    /** The step the playhead last reached (UI). */
    std::atomic<int> currentActiveStep{0};

    /** The knobs that take a cable, one input channel each (no jack on the card). BPM is read every block; the
        others on the sample each step hits. Append only: saved cables keep their channel. */
    static constexpr std::array<ModTargetSpec, 5> kModTargets{{{sequencer_ids::kBpm, ModRead::Live},
                                                               {sequencer_ids::kTranspose, ModRead::NoteOn},
                                                               {sequencer_ids::kGate, ModRead::NoteOn},
                                                               {sequencer_ids::kVelocity, ModRead::NoteOn},
                                                               {sequencer_ids::kChance, ModRead::NoteOn}}};

    bool isPoly() const noexcept { return poly_; }

    /** Message thread: the authoritative pattern. */
    const SequencerPattern& getPattern() const noexcept { return pattern_; }
    /** Message thread: replaces the pattern and hands a copy to the audio thread. */
    void setPattern(const SequencerPattern& pattern);
    /** Bumps on every setPattern(); the card polls it to know when to redraw. */
    int patternGeneration() const noexcept { return generation_.load(std::memory_order_acquire); }
    /** Steps, Rate and the whole-pattern knobs as they are set; a cable's push is not in them. Any thread. */
    SequencerSettings readSettings() const;

    /** Message thread: plays these notes (at most 8) through the output for about 300 ms, whether Run is on or off,
     *  replacing any earlier preview. Does nothing while the module is bypassed. */
    void previewNotes(const int* notes, int count, float velocity) noexcept {
        preview_.request(notes, count, velocity);
    }
    /** Message thread: ends the preview now. */
    void stopPreview() noexcept { preview_.request(nullptr, 0, 0.0f); }

    /** Plays in the song key (true) or in its own Key and Scale. */
    bool followsSongKey() const noexcept { return followParam_->get(); }
    /** Its own key from Key, Scale and the custom mask; nullopt for "No scale". Named after the preset, or "Custom". */
    std::optional<MusicalScale> getOwnKey() const;
    /** The scale the steps play through, given the song key now (nullopt = No key, which plays every note). */
    MusicalScale resolvedScale(const std::optional<MusicalScale>& songKey) const;

    /** The Key and Scale values (and custom mask, for a scale that is not a preset) that store `key` as own key. */
    struct OwnKeyValues {
        int root = 0;
        int scaleIndex = 0;
        std::optional<std::uint16_t> customMask;
    };
    static OwnKeyValues ownKeyValuesFor(const std::optional<MusicalScale>& key);

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    /** The mono Sequencer's one output channel: the Filter lane as a stepped CV, 0..1, changing on the sample each
       played step's note-on fires. Appended below any later output; the Poly Sequencer has none. */
    static constexpr int kFilterOutputChannel = 0;

    int getVisibleInputPortCount() const override { return 0; }
    int getVisibleOutputPortCount() const override { return poly_ ? 0 : 1; }
    juce::String getOutputPortLabel(int) const override { return kSequencerModLaneName; }
    LogicalPort mapOutputChannel(int raw) const override;
    bool isModSourceBipolar() const override { return false; }
    juce::String getInputPortLabel(int i) const override { return mods_.label(i); }
    LogicalPort mapInputChannel(int raw) const override { return mods_.portOf(raw); }
    std::vector<ModulationTarget> getModulationTargets() const override { return mods_.targets(); }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Sequencer; }

    juce::var getExtraState() const override;
    void setExtraState(const juce::var& state) override;
    void setUntrustedExtraState(const juce::var& state) override;
    void adoptLegacyParams(const juce::NamedValueSet& params) override;
    void applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) override;
    bool isLegacyParamId(const juce::String& id) const override;

protected:
    SequencerModuleBase(const char* name, bool poly);

private:
    void renderPattern(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);
    void writeFilterJack(juce::AudioBuffer<float>& buffer);
    void stopOutput(juce::MidiBuffer& midi);
    void updateSnap(const SequencerPattern& pattern);

    const bool poly_;
    SequencerPattern pattern_;
    std::atomic<int> generation_{0};
    LockFreeHandoff<SequencerPattern> handoff_;

    SequencerClock clock_;
    SequencerPlayer player_;
    bool flushOnNextBlock_ = false; // prepared since the last block: the player still owes its note-offs
    SequencerScaleSnap snap_;
    ModTargetList mods_{kModTargets};
    std::optional<SequencerCables> cables_;
    SequencerPreview preview_;
    double sampleRate_ = 44100.0;

    juce::AudioParameterBool* runParam_ = nullptr;
    juce::AudioParameterFloat* bpmParam_ = nullptr;
    juce::AudioParameterBool* syncParam_ = nullptr;
    juce::AudioParameterInt* stepsParam_ = nullptr;
    juce::AudioParameterChoice* rateParam_ = nullptr;
    juce::AudioParameterInt* transposeParam_ = nullptr;
    juce::AudioParameterFloat* gateParam_ = nullptr;
    juce::AudioParameterFloat* velocityParam_ = nullptr;
    juce::AudioParameterFloat* chanceParam_ = nullptr;
    juce::AudioParameterChoice* scaleRootParam_ = nullptr;
    juce::AudioParameterChoice* scaleParam_ = nullptr;
    juce::AudioParameterBool* followParam_ = nullptr;
};

} // namespace synth
