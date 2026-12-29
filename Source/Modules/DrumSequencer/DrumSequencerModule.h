#pragma once

#include "DrumSequencerBank.h"
#include "DrumSequencerPlayer.h"
#include "Modules/ModTargetList.h"
#include "Modules/ModuleBase.h"
#include "Modules/Shapes/LockFreeHandoff.h"
#include <array>
#include <atomic>
#include <memory>

namespace synth {

/** Parameter ids shared by the card, the tools and the tests. */
namespace drum_sequencer_ids {
inline constexpr const char* kRun = "run";
inline constexpr const char* kBpm = "bpm";
inline constexpr const char* kSync = "syncToTransport";
inline constexpr const char* kPattern = "pattern";
inline constexpr const char* kDensity = "density";
inline constexpr const char* kChance = "chance";
inline constexpr const char* kVariation = "variation";
inline constexpr const char* kSwing = "swing";
} // namespace drum_sequencer_ids

/** Eight drum patterns played into a kit's Midi In, on its own BPM or with the transport. Density, Chance, Variation
 *  and Swing act as it plays and never change a drawn pattern. docs/modules/drum-sequencer.md. */
class DrumSequencerModule : public ModuleBase {
public:
    /** The knobs that take a cable, one input channel each. Append only: saved cables keep their channel. */
    static constexpr std::array<ModTargetSpec, 6> kModTargets{{{drum_sequencer_ids::kBpm, ModRead::Live},
                                                               {drum_sequencer_ids::kDensity, ModRead::NoteOn},
                                                               {drum_sequencer_ids::kChance, ModRead::NoteOn},
                                                               {drum_sequencer_ids::kVariation, ModRead::NoteOn},
                                                               {drum_sequencer_ids::kSwing, ModRead::NoteOn},
                                                               {drum_sequencer_ids::kPattern, ModRead::Live}}};

    DrumSequencerModule();

    // -- Patterns. Message thread; `index` is 0..7. ----------------------------------------------------------------

    const DrumSequencerBank& getBank() const noexcept { return bank_; }
    const DrumSequencerPattern& getPattern(int index) const;
    /** Replaces one pattern's clip, made fit by clipAsDrumPattern; its drums keep their amounts. False, and nothing
     *  changes, when the clip cannot be a pattern. Playback goes on from where it is. */
    bool setPatternClip(int index, const Clip& clip);
    /** One drum's own Density and Chance in one pattern. */
    void setDrumAmounts(int index, int pitch, DrumAmounts amounts);
    /** Bumps on every pattern change; the card polls it to know when to redraw. */
    int patternGeneration() const noexcept { return generation_.load(std::memory_order_acquire); }
    /** The hits the pattern may play, drawn and added, for a card that shows which of them sound (drumHitSounds). */
    std::shared_ptr<const DrumCandidates> getCandidates(int index) const;

    /** What is playing, for the card. Any thread; the fields are read one by one, so they may span two blocks. */
    struct Playback {
        bool playing = false;
        int pattern = 0;
        std::int64_t pass = 0;
        double beat = 0.0;    ///< into the pattern
        double density = 0.5; ///< the whole beat's, cable included, like the rest
        double variation = 0.0;
    };
    Playback getPlayback() const noexcept;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    int getVisibleInputPortCount() const override { return 0; }
    juce::String getInputPortLabel(int i) const override { return mods_.label(i); }
    LogicalPort mapInputChannel(int raw) const override { return mods_.portOf(raw); }
    std::vector<ModulationTarget> getModulationTargets() const override { return mods_.targets(); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    ModuleType getModuleType() const override { return ModuleType::DrumSequencer; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Sequencer; }

    juce::var getExtraState() const override { return bank_.toVar(); }
    void setExtraState(const juce::var& state) override;

private:
    class Reader;
    void publish();
    void stopOutput(juce::MidiBuffer& midi);
    void renderPattern(const juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);
    void storePlayback(const DrumSequencerControls& controls) noexcept;

    DrumSequencerBank bank_;
    std::array<std::shared_ptr<const DrumCandidates>, kDrumSequencerPatterns> candidates_;
    std::atomic<int> generation_{0};
    LockFreeHandoff<DrumSequencerTables> handoff_;

    SequencerClock clock_;
    DrumSequencerPlayer player_;
    bool flushOnNextBlock_ = false; // prepared since the last block: the player still owes its note-offs
    double sampleRate_ = 44100.0;

    std::atomic<bool> playing_{false};
    std::atomic<int> playingPattern_{0};
    std::atomic<std::int64_t> playingPass_{0};
    std::atomic<double> playingBeat_{0.0};
    std::atomic<double> playingDensity_{0.5};
    std::atomic<double> playingVariation_{0.0};

    ModTargetList mods_{kModTargets};
    juce::AudioParameterBool* runParam_ = nullptr;
    juce::AudioParameterFloat* bpmParam_ = nullptr;
    juce::AudioParameterBool* syncParam_ = nullptr;
    juce::AudioParameterInt* patternParam_ = nullptr;
    juce::AudioParameterFloat* densityParam_ = nullptr;
    juce::AudioParameterFloat* chanceParam_ = nullptr;
    juce::AudioParameterFloat* variationParam_ = nullptr;
    juce::AudioParameterFloat* swingParam_ = nullptr;
};

} // namespace synth
