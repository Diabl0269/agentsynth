#pragma once

#include "ModuleBase.h"
#include "ModuleFileStateKeys.h"
#include "Modules/Oscillator/PitchGlide.h"
#include "Modules/ParameterText.h"
#include "Modules/Sampler/SamplerInstrumentHost.h"
#include "Modules/Sampler/SamplerInstrumentSlot.h"
#include "Modules/Sampler/SamplerSampleData.h"
#include "Modules/Sampler/SamplerUnison.h"
#include "Modules/VoiceCountSource.h"
#include "Project/DeferredAssetLoads.h"
#include <array>
#include <bitset>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace synth::sampler {
class ChordVoices;
class GrainCloud;
class GrainFeed;
struct GrainSpawn;
struct GrainUnison;
} // namespace synth::sampler

/**
 * Sample player / granular source / multi-sample instrument.
 *
 * Loads an audio file and plays it back one of two ways, selected by `playMode`, or plays a multi-sample
 * instrument from MIDI (third mode):
 *
 *   • **Sample**   — classic one-shot / looping playback of the region from `start` to `end`.
 *                    `pitch` (± 24 semitones), `fine` (± 100 cents) and MIDI note number set the
 *                    playback rate; `loop` wraps back to `start` at `end`; `reverse` plays the
 *                    region backwards (from `end` down to `start`, looping backwards).
 *   • **Granular** — scatters short windowed grains read from around the `start` position, never
 *                    from or past `end`. `grainSize`, `density`, `spray`, `grainShape`, `pitchSpread` and
 *                    `stereoSpread` shape the cloud; `scan` moves its read centre; `reverse` plays each grain
 *                    backwards; with `chords` on, each held MIDI note plays its own cloud (up to 8).
 *                    See docs/modules/sampler-granular.md.
 *   • **Instrument** — polyphonic, MIDI-only playback of the loaded multi-sample instrument (an SFZ, a sound
 *                    pack entry or dropped files; see docs/modules/sampler-instruments.md). `pitch`, `fine`,
 *                    the Pitch / Fine / Level CV inputs and `level` apply; `attack`, `release`, `tone`, `feel`,
 *                    `voices`, `releaseSound`, `glide` and `mono` apply in this mode only. Trigger (ch0) is ignored.
 *
 * Channel layout (mono module — there is no poly mode):
 *
 *   | raw ch | in                | out                        |
 *   | :----- | :---------------- | :------------------------- |
 *   | 0      | Trigger / Gate *  | Audio L                    |
 *   | 1      | Pitch CV          | Audio R                    |
 *   | 2      | Position CV       | silent pass-through        |
 *   | 3      | Grain Size CV     | silent pass-through        |
 *   | 4      | Density CV        | silent pass-through        |
 *   | 5      | Spray CV          | silent pass-through        |
 *   | 6      | Level CV          | silent pass-through        |
 *   | 7      | Root Note CV      | silent pass-through        |
 *   | 8      | End CV            | silent pass-through        |
 *   | 9      | Fine CV           | silent pass-through        |
 *   | 10     | Attack CV (**)    | silent pass-through        |
 *   | 11     | Release CV (**)   | silent pass-through        |
 *   | 12     | Tone CV (**)      | silent pass-through        |
 *   | 13     | Feel CV (**)      | silent pass-through        |
 *   | 14     | Voices CV (**)    | silent pass-through        |
 *   | 15     | Glide CV (**)     | silent pass-through        |
 *   | 16     | Pitch Spread CV   | silent pass-through        |
 *   | 17     | Stereo Spread CV  | silent pass-through        |
 *   | 18     | Scan CV           | silent pass-through        |
 *   | 19     | Unison CV         | silent pass-through        |
 *   | 20     | Detune CV         | silent pass-through        |
 *   | 21     | Blend CV          | silent pass-through        |
 *   | 22     | Width CV          | silent pass-through        |
 *   | 23     | Note Glide CV     | silent pass-through        |
 *
 * (*) ignored in Instrument mode (MIDI only). (**) Instrument mode only: read once per block over the knob's span.
 *
 * As many outputs as inputs (kNumChannels) are declared though only 0-1 carry audio: JUCE's AudioProcessorGraph
 * copies an input channel only when `inputChan < numOutputs`, so fewer outputs than the highest CV channel read would
 * let our post-cache clear scribble on a buffer another node needs (see OscillatorModule). Root Note, End, Fine, the
 * Instrument CVs and the Granular motion CVs were APPENDED, not inserted, so no saved routing shifts.
 *
 * Thread safety: the sample is owned by a reference-counted SampleData. loadSampleFile() (message
 * thread) publishes a new one under a SpinLock; processBlock() takes the *try*-lock, so the audio
 * thread never blocks — a block that races a load renders silence. Replaced samples stay alive in
 * `retainedSamples` so the audio thread's refcount release can never run a destructor. The instrument is
 * published the same way by synth::sampler::InstrumentPlayer.
 */
class SamplerModule
    : public ModuleBase
    , public synth::VoiceCountSource
    , public synth::sampler::InstrumentHost {
public:
    // ---- Channel indices -----------------------------------------------------
    static constexpr int kTriggerCh = 0;
    static constexpr int kPitchCVCh = 1;
    static constexpr int kPositionCVCh = 2;
    static constexpr int kGrainSizeCVCh = 3;
    static constexpr int kDensityCVCh = 4;
    static constexpr int kSprayCVCh = 5;
    static constexpr int kLevelCVCh = 6;
    static constexpr int kRootNoteCVCh = 7; // Appended last, see the class comment above
    static constexpr int kEndCVCh = 8;
    static constexpr int kFineCVCh = 9;
    static constexpr int kAttackCVCh = 10; // the Instrument-mode CVs, read only there
    static constexpr int kReleaseCVCh = 11;
    static constexpr int kToneCVCh = 12;
    static constexpr int kFeelCVCh = 13;
    static constexpr int kVoicesCVCh = 14;
    static constexpr int kGlideCVCh = 15;
    static constexpr int kPitchSpreadCVCh = 16; // the Granular motion CVs
    static constexpr int kStereoSpreadCVCh = 17;
    static constexpr int kScanCVCh = 18;
    static constexpr int kUnisonCVCh = 19; // the unison CVs and Note Glide's, read once per block in every mode
    static constexpr int kDetuneCVCh = 20;
    static constexpr int kBlendCVCh = 21;
    static constexpr int kWidthCVCh = 22;
    static constexpr int kNoteGlideCVCh = 23;
    static constexpr int kNumChannels = 24;

    // ---- Limits --------------------------------------------------------------
    static constexpr int kMaxGrains = 24; ///< Grains one cloud holds at once; a spawn past it is dropped.
    /** Longest file we will pull into RAM: a multi-gigabyte file would hang the UI thread; truncate and say so. */
    static constexpr double kMaxSampleSeconds = 120.0;
    /** Largest block we cache CV for; longer blocks reuse the last cached value. */
    static constexpr int kMaxBlock = 4096;
    /** ~1.5 ms at 44.1 kHz — long enough to kill the click, short enough to feel instant. */
    static constexpr int kFadeSamples = 64;

    // ---- Parameter ranges (shared by the ctor and by the CV scaling) ---------
    static constexpr float kMinGrainMs = 5.0f;
    static constexpr float kMaxGrainMs = 500.0f;
    static constexpr float kGrainMsSpan = kMaxGrainMs - kMinGrainMs;
    static constexpr float kMinDensity = 1.0f;
    static constexpr float kMaxDensity = 100.0f;
    static constexpr float kDensitySpan = kMaxDensity - kMinDensity;
    static constexpr float kMaxPitchSpread = 12.0f;  // semitones either way
    static constexpr float kMaxScanPercent = 200.0f; // of the recorded speed, either way

    // ---- Play modes (the `playMode` choice index; Instrument is appended so saved Sample/Granular stay valid) ----
    static constexpr int kModeSample = 0;
    static constexpr int kModeGranular = 1;
    static constexpr int kModeInstrument = 2;

    using SampleData = synth::sampler::SampleData;

    SamplerModule()
        // StereoAudio::Declared: its legs ARE the contiguous ch0/ch1 pair, but the module declares
        // kNumChannels channels (CV inputs), so the Auto shape test cannot see it. Ships SPLIT.
        : ModuleBase("Sampler", kNumChannels, kNumChannels, StereoAudio::Declared) {
        addParameter(playModeParam =
                         new juce::AudioParameterChoice("playMode", "Mode", {"Sample", "Granular", "Instrument"}, 0));
        addParameter(pitchParam = synth::newRangedParameter("pitch", "Pitch", -24.0f, 24.0f, 0.0f,
                                                            synth::semitonesAttributes()));
        addParameter(rootNoteParam =
                         new juce::AudioParameterInt(juce::ParameterID("rootNote", 1), "Root Note", 0, 127, 60));
        addParameter(loopParam = new juce::AudioParameterBool("loop", "Loop", true));
        addParameter(startParam = synth::newFractionParameter("start", "Start", 0.0f));
        addParameter(grainSizeParam = synth::newRangedParameter("grainSize", "Grain Size", kMinGrainMs, kMaxGrainMs,
                                                                80.0f, synth::millisecondsAttributes()));
        addParameter(densityParam = synth::newRangedParameter("density", "Density", kMinDensity, kMaxDensity, 20.0f,
                                                              synth::frequencyAttributes()));
        addParameter(sprayParam = synth::newFractionParameter("spray", "Spray", 0.1f));
        addParameter(levelParam = synth::newFractionParameter("level", "Level", 0.8f));
        // End of the played region, as a fraction of the sample like `start`. 1 = to the end of the file.
        addParameter(endParam = synth::newFractionParameter("end", "End", 1.0f));
        // Fine tune in cents on top of `pitch`; a playback-rate change, so it is not smoothed.
        addParameter(fineParam =
                         synth::newRangedParameter("fine", "Fine", -100.0f, 100.0f, 0.0f, synth::centsAttributes()));
        addParameter(reverseParam = new juce::AudioParameterBool("reverse", "Reverse", false));
        // Dual I/O comes from the ctor's StereoAudio::Declared above, defaulting to split — this
        // module has always emitted a real stereo pair. Collapsing uses the FX helpers rather than
        // the split-block ones: one "Audio" jack that owns both raw legs.
        addMuteParameter();
        addInstrumentParameters();
        addGranularMotionParameters();
        addUnisonParameters();
        enableVisualBuffer(true);
    }

    /** A trusted stored node or state blob without `chords` predates it and keeps one cloud, as it played then. */
    void applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) override;
    /** The same for a binary state blob without the key. */
    void setStateInformation(const void* data, int sizeInBytes) override;

    /** Reseeds the grain position, pitch and pan draws, so a render repeats. Message thread, before rendering. */
    void seedGrainRandom(juce::int64 seed) {
        random.setSeed(seed);
        motionRandom.setSeed(seed + 1);
    }

    // =========================================================================
    // Sample loading (message thread only)
    // =========================================================================

    /** File-chooser wildcard covering every format JUCE's basic readers handle. */
    static juce::String getSupportedFormatWildcard() {
        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();
        return formatManager.getWildcardForAllFormats();
    }

    /** True when some registered format claims this file's extension. Used by the drag-and-drop
     *  targets to decide whether a dropped file is ours *before* opening it — a cheap extension
     *  check, deliberately not a read, so hovering a folder full of files stays free. */
    static bool isSupportedAudioFile(const juce::File& file) {
        const juce::String extension = file.getFileExtension();
        if (extension.isEmpty())
            return false;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();
        return formatManager.findFormatForFileExtension(extension) != nullptr;
    }

    /** Reads `file` into memory and publishes it to the audio thread.
     *  Returns false (leaving any previously loaded sample in place) when the file is missing or
     *  no registered format can read it. `fromRestoredState` marks a restore from saved state: a project open,
     * undo/redo, paste or a snippet (see gateAt). */
    bool loadSampleFile(const juce::File& file, bool fromRestoredState = false) {
        ++fileLoadSerial; // a decode still pending for an earlier file no longer applies
        pendingPath.clear();
        const bool installed = installSample(decodeSampleFile(file), fromRestoredState);
        if (!installed && fromRestoredState)
            missingPath = file.getFullPathName();
        return installed;
    }

    /** Reads `file` into memory; null when it is missing, unreadable or too short. Any thread: it touches no module. */
    static SampleData::Ptr decodeSampleFile(const juce::File& file) {
        return synth::sampler::decodeSampleFile(file, kMaxSampleSeconds);
    }

    /** Publishes a decoded sample to the audio thread: the one install path of a picked file, a restore and a
     *  deferred project-open decode. False (keeping any loaded sample) for null. Message thread only. */
    bool installSample(SampleData::Ptr loaded, bool fromRestoredState);

    /** Drops the loaded sample; the module then renders silence. */
    void clearSample() {
        ++fileLoadSerial;
        pendingPath.clear();
        publishSample(nullptr);
    }

    /** Absolute path of the loaded file, or an empty string. Message thread only. */
    juce::String getSampleFilePath() const { return loadedPath; }

    /** File name of the loaded file, or an empty string. Message thread only. */
    juce::String getSampleName() const { return loadedName; }

    /** Bumped on every successful load / clear so UI peak caches know to rebuild. */
    int getSampleGeneration() const noexcept { return sampleGeneration.load(); }

    /** Thread-safe handle on the current sample, for drawing. nullptr when none is loaded or one is publishing. */
    SampleData::Ptr getSample() const {
        const juce::SpinLock::ScopedTryLockType lock(sampleLock);
        return lock.isLocked() ? activeSample : SampleData::Ptr();
    }

    /** Normalised playhead (Sample mode) or grain read centre (Granular: Start moved on by the scan, the newest
     *  held note's while chords play), 0-1, updated once per block for the UI. */
    float getPlayheadPosition() const noexcept { return playheadNorm.load(); }

    /** MESSAGE THREAD. Tells the module whether any cable feeds its MIDI input. While true the gate
     *  stays low until a Note-On arrives instead of free-running (see gateAt). Published by
     *  AudioEngine::refreshMidiWiring, not a parameter and not saved. */
    void setMidiInputWired(bool wired) noexcept { midiInputWired.store(wired, std::memory_order_relaxed); }
    bool isMidiInputWired() const noexcept { return midiInputWired.load(std::memory_order_relaxed); }

    /** True while playback is running (a sample is loaded and the gate is open). */
    bool isPlaying() const noexcept { return playingFlag.load(); }
    /** What the card's grain picture reads (SamplerGrainFeed.h); shared so a view can outlive the module. */
    std::shared_ptr<synth::sampler::GrainFeed> getGrainFeed() const noexcept { return grainFeed; }

    // =========================================================================
    // Instrument mode (message thread only unless noted)
    // =========================================================================

    /** Each load* decodes now and, on success, replaces the instrument and selects Instrument mode. False keeps the
     *  loaded instrument; getInstrumentMessages() says why. Loading never makes a sound by itself. */
    bool loadInstrumentFromSfz(const juce::File& sfz) override;
    bool loadInstrumentFromPack(const juce::String& packId, const juce::String& instrumentId) override;
    /** As above, with `gainDb` added to every recording's volume (0 plays the pack as recorded). */
    bool loadInstrumentFromPack(const juce::String& packId, const juce::String& instrumentId, float gainDb);
    bool loadInstrumentFromFiles(const juce::StringArray& absolutePaths) override;

    /** The loaded instrument's recordings, to edit and hand back to editInstrumentRegions (empty when none). */
    const std::vector<synth::sampler::RegionSpec>& getInstrumentRegions() const;

    /** Replaces the instrument by `specs` (keeping decoded samples) and saves it as the module's own list of
     *  recordings, whatever it was loaded from. False keeps the loaded instrument; getInstrumentMessages() says why. */
    bool editInstrumentRegions(const std::vector<synth::sampler::RegionSpec>& specs);

    /** What the loaded instrument came from (None when nothing is loaded). */
    synth::sampler::InstrumentSource::Kind getInstrumentKind() const;
    bool isDrumKitInstrument() const; // a sound pack instrument in the Drums category

    /** Drops the instrument; Instrument mode then renders silence. */
    void clearInstrument() override { instrumentSlot.clear(); }

    juce::String getInstrumentName() const override { return instrumentPlayer.name(); }
    /** Bumped on every publish or clear so UI caches know to rebuild. */
    int getInstrumentGeneration() const noexcept override { return instrumentPlayer.generation(); }

    /** For drawing: null when none is loaded or a publish is in flight. */
    synth::sampler::Instrument::Ptr getInstrument() const { return instrumentPlayer.current(); }

    /** Bumped on every instrument load attempt (success or failure) and clear. */
    int getInstrumentLoadSerial() const noexcept override { return instrumentSlot.loadSerial(); }

    /** Errors and "warning: " lines of the last load. */
    juce::StringArray getInstrumentMessages() const override { return instrumentSlot.messages(); }

    /** True while a project open is still decoding this module's instrument. */
    bool isInstrumentLoadPending() const noexcept override { return instrumentSlot.isPending(); }

    /** Any thread. The notes sounding at the end of the last block. */
    std::bitset<128> getSoundingNotes() const { return instrumentPlayer.getSoundingNotes(); }

    /** Any thread. The notes a keyboard lights: held, or releasing and still above -30 dB (not the whole fade-out). */
    std::bitset<128> getLitNotes() const { return instrumentPlayer.getLitNotes(); }

    int displayVoiceCount() const noexcept override { return voiceCountLatch.value(); }

    // =========================================================================
    // Non-parameter state (survives undo / preset load — see ModuleBase::getExtraState)
    // =========================================================================

    juce::var getExtraState() const override;

    void setExtraState(const juce::var& state) override;

    /** True while a project open is still decoding this module's file. Message thread only. */
    bool isSampleLoadPending() const noexcept { return pendingPath.isNotEmpty(); }

    // =========================================================================
    // AudioProcessor
    // =========================================================================

    void prepareToPlay(double sampleRate, int /*samplesPerBlock*/) override {
        currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
        // Level multiplies the rendered output, so a per-block automation write is a click.
        // Snapped to the knob at prepare so a static render is unchanged.
        smoothedLevel.reset(currentSampleRate, 0.01);
        smoothedLevel.setCurrentAndTargetValue(levelParam->get());
        instrumentPlayer.prepare(currentSampleRate, levelParam->get());
        resetPlayback();
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    // =========================================================================
    // Graph / UI metadata
    // =========================================================================

    std::vector<ModulationTarget> getModulationTargets() const override;
    float cvForModulatedValue(const juce::RangedAudioParameter&, float base, float value) const override;

    juce::String getInputPortLabel(int i) const override;

    juce::String getOutputPortLabel(int i) const override {
        return isDualIO() ? (i == 1 ? "Audio R" : "Audio L") : "Audio";
    }

    int getVisibleInputPortCount() const override { return kNumChannels; }
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    // processBlock consumes note-on/off (see "MIDI: note-on retriggers and transposes" above)
    // but never writes to the MIDI buffer.
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Oscillator; }
    ModuleType getModuleType() const override { return ModuleType::Sampler; }

    LogicalPort mapInputChannel(int raw) const override;

    /** Contiguous ch0/ch1 pair, so this is the FX-style collapse: one "Audio" jack owning both raw
        legs (polyVoiceSpan 2) when Dual I/O is off, separate jacks when it is on. */
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }

private:
    struct CvPatched {
        bool trigger = false, pitch = false, position = false, grainSize = false, density = false, spray = false,
             level = false, rootNote = false, end = false, fine = false, pitchSpread = false, stereoSpread = false,
             scan = false;
    };
    struct SampleBlock;

    bool isGranularMode() const { return playModeParam->getIndex() == kModeGranular; }
    bool isInstrumentMode() const { return playModeParam->getIndex() == kModeInstrument; }

    void addInstrumentParameters();
    void addGranularMotionParameters();
    void addUnisonParameters();

    // ---- Unison and Note Glide (SamplerModuleUnison.cpp) ----
    /** The knobs after their CV, into `blockUnison` and `blockGlideSeconds`. Call before the outputs are cleared. */
    void readUnisonInputs(const juce::AudioBuffer<float>& buffer);
    /** Advances the Sample-mode copies' gains for a block and, in Granular, fills what each new grain copies. */
    void beginUnisonBlock(SampleBlock& block, int numSamples);
    /** One frame of the Sample-mode read heads; sets the gate closing when the last one-shot head has ended. */
    void renderSampleHeads(SampleBlock& block, int i, double increment, double regionStart, double regionEnd,
                           float& left, float& right);
    /** `increment` slid towards the newest note by Note Glide; unchanged when nothing is gliding. */
    double glidedIncrement(double increment);
    void retargetGlide();

    bool loadInstrument(const synth::sampler::InstrumentSource& source) {
        if (!instrumentSlot.load(source))
            return false;
        playModeParam->setValueNotifyingHost(playModeParam->convertTo0to1((float)kModeInstrument));
        return true;
    }

    // ---- Sample / Granular render (SamplerModuleRender.cpp) ----
    void cacheSampleInputs(const juce::AudioBuffer<float>& buffer, int ns, int numSamples);
    SampleBlock beginSampleBlock(const SampleData& sample, int ns);
    void renderSampleFrame(SampleBlock& block, int i, const juce::MidiBuffer& midiMessages, float* outL, float* outR);
    bool chordsWanted(const SampleBlock& block) const;
    void updateChordState(const SampleBlock& block, bool midiEventThisSample);
    synth::sampler::GrainSpawn granularSpawnAt(const SampleBlock& block, int idx, float position, double regionEnd,
                                               double regionLength);
    float densityAt(const SampleBlock& block, int idx) const;
    double scanStepAt(const SampleBlock& block, int idx) const;
    void renderGranularFrame(const SampleBlock& block, synth::sampler::GrainSpawn next, int idx, double increment,
                             bool emptyRegion, float& left, float& right);
    float renderChordFrame(const SampleBlock& block, const synth::sampler::GrainSpawn& next, int idx, float pitchSemis,
                           bool emptyRegion, float& left, float& right);
    void finishSampleBlock(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages,
                           const SampleBlock& block);
    void publishGrainPicture(const SampleBlock& block, int numSamples);
    void processInstrumentMode(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages);

    // ---- Sample publication (SamplerModuleState.cpp) ----
    void publishSample(SampleData::Ptr newSample);
    bool deferSampleLoad(const juce::File& file);
    void resetPlayback();

    // ---- Gate handling (SamplerModuleRender.cpp) ----
    /** Gate state for sample `idx`: a trigger cable, else held MIDI notes, else free-run. */
    bool gateAt(int idx) const;
    /** Updates `heldNotes`/`midiNote` from one message; true for a Note-On (the caller retriggers). */
    bool applyHeldNoteMessage(const juce::MidiMessage& message);
    void onGateRising(float baseStart, float positionCV, float endPosition, bool reverse, int sampleFrames);
    /** Each moves a read head by one frame; true when it ran off a region that does not loop. */
    static bool advanceForward(double& head, double increment, double regionStart, double regionEnd, bool looping,
                               int sampleFrames);
    static bool advanceReverse(double& head, double increment, double regionStart, double regionEnd, bool looping);
    void advanceEnvelope();

    /** 4-point Catmull-Rom: linear interpolation of a pitched-down sample audibly dulls the top octave. */
    static float interpolate(const float* data, int numFrames, double position) {
        return synth::sampler::interpolateCatmullRom(data, numFrames, position);
    }

    /** Copies `ch` into `dest`; false (and zeros) when the channel is silent over the whole block. */
    static bool cacheChannel(const juce::AudioBuffer<float>& buffer, int ch, int ns, int numSamples,
                             std::array<float, kMaxBlock>& dest);

    void pushSilenceToVisualBuffer(int numSamples) {
        if (auto* vb = getVisualBuffer())
            vb->pushConstant(0.0f, numSamples);
    }

    // =========================================================================
    // State
    // =========================================================================

    mutable juce::SpinLock sampleLock;
    SampleData::Ptr activeSample;                            // audio thread reads under try-lock
    juce::ReferenceCountedArray<SampleData> retainedSamples; // message thread: keeps old samples alive
    juce::String loadedPath;                                 // message thread only
    juce::String loadedName;                                 // message thread only
    juce::String pendingPath;                                // message thread only: a deferred decode in flight
    juce::String missingPath; // message thread only: a restored file that would not load; saved until one does
    int fileLoadSerial = 0;   // message thread only: bumped by every load request
    std::atomic<int> sampleGeneration{0};

    double currentSampleRate = 44100.0;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedLevel;
    double playhead = -1.0; // -1 == stopped (Sample mode)
    synth::sampler::UnisonSpec blockUnison;
    synth::sampler::UnisonStack sampleStack;                                  // Sample mode's copy gains
    synth::sampler::UnisonHeads sampleHeads;                                  // and read heads; `playhead` is the first
    std::unique_ptr<synth::sampler::GrainUnison, GranularDelete> grainUnison; // made with the parameters
    float blockGlideSeconds = 0.0f;
    synth::PitchGlide noteGlide; // fed the note's rate ratio against middle C
    float glideTarget = 1.0f;
    float envelope = 0.0f;
    float envelopeTarget = 0.0f;
    bool lastGate = false;
    bool triggerEverConnected = false;
    bool midiEverReceived = false;
    std::atomic<bool> midiInputWired{false}; // message-thread write, audio-thread read
    std::atomic<bool> restoredFromState{
        false};             // sample came from saved state (project open, undo/redo, paste): never free-run
    bool midiWired = false; // audio-thread copy for the current block: a MIDI cable is wired or the sample was restored
    float midiNote = 60.0f;
    synth::VoiceCountLatch voiceCountLatch; // the status bar's count; audio thread writes
    std::bitset<128> heldNotes;             // keyed by MIDI note number only, channel-agnostic (mirrors ADSRModule)

    // Deleted where the types are complete, so the header needs only their names.
    struct GranularDelete {
        void operator()(synth::sampler::GrainCloud* cloud) const noexcept;
        void operator()(synth::sampler::ChordVoices* voices) const noexcept;
        void operator()(synth::sampler::GrainUnison* unison) const noexcept;
    };
    // Made with the parameters, never on the audio thread.
    std::shared_ptr<synth::sampler::GrainFeed> grainFeed; // births and voice levels for the card's picture
    std::unique_ptr<synth::sampler::GrainCloud, GranularDelete> grainCloud;
    double scanOffset = 0.0;   // frames the single cloud's scan has moved since the note started
    juce::Random random;       // spray draws
    juce::Random motionRandom; // pitch and pan spread draws, taken only while a spread is above 0
    std::unique_ptr<synth::sampler::ChordVoices, GranularDelete> chordVoices;
    bool chordActive = false; // held notes play chord voices now
    bool chordTail = false;   // chord voices are held or still fading
    CvPatched patched;        // which CV inputs carry signal this block

    std::atomic<float> playheadNorm{0.0f};
    std::atomic<bool> playingFlag{false};

    // Pre-allocated CV caches — no heap allocation on the audio thread.
    std::array<float, kMaxBlock> triggerCache{};
    std::array<float, kMaxBlock> pitchCache{};
    std::array<float, kMaxBlock> positionCache{};
    std::array<float, kMaxBlock> grainSizeCache{};
    std::array<float, kMaxBlock> densityCache{};
    std::array<float, kMaxBlock> sprayCache{};
    std::array<float, kMaxBlock> levelCache{};
    std::array<float, kMaxBlock> rootNoteCVCache{};
    std::array<float, kMaxBlock> endCache{};
    std::array<float, kMaxBlock> fineCache{};
    std::array<float, kMaxBlock> pitchSpreadCache{};
    std::array<float, kMaxBlock> stereoSpreadCache{};
    std::array<float, kMaxBlock> scanCache{};

    juce::AudioParameterChoice* playModeParam = nullptr;
    juce::AudioParameterFloat* pitchParam = nullptr;
    juce::AudioParameterInt* rootNoteParam = nullptr;
    juce::AudioParameterBool* loopParam = nullptr;
    juce::AudioParameterFloat* startParam = nullptr;
    juce::AudioParameterFloat* grainSizeParam = nullptr;
    juce::AudioParameterFloat* densityParam = nullptr;
    juce::AudioParameterFloat* sprayParam = nullptr;
    juce::AudioParameterFloat* levelParam = nullptr;
    juce::AudioParameterFloat* endParam = nullptr;
    juce::AudioParameterFloat* fineParam = nullptr;
    juce::AudioParameterBool* reverseParam = nullptr;
    juce::AudioParameterFloat* attackParam = nullptr;
    juce::AudioParameterFloat* releaseParam = nullptr;
    juce::AudioParameterFloat* toneParam = nullptr;
    juce::AudioParameterFloat* feelParam = nullptr;
    juce::AudioParameterInt* voicesParam = nullptr;
    juce::AudioParameterBool* releaseSoundParam = nullptr;
    juce::AudioParameterFloat* glideParam = nullptr;
    juce::AudioParameterBool* monoParam = nullptr;
    juce::AudioParameterFloat* pitchSpreadParam = nullptr;
    juce::AudioParameterFloat* stereoSpreadParam = nullptr;
    juce::AudioParameterFloat* scanParam = nullptr;
    juce::AudioParameterChoice* grainShapeParam = nullptr;
    juce::AudioParameterBool* chordsParam = nullptr;
    juce::AudioParameterInt* unisonParam = nullptr;
    juce::AudioParameterFloat* detuneParam = nullptr;
    juce::AudioParameterFloat* blendParam = nullptr;
    juce::AudioParameterFloat* widthParam = nullptr;
    juce::AudioParameterFloat* noteGlideParam = nullptr;

    synth::sampler::InstrumentPlayer instrumentPlayer; // before the slot, which refers to it
    synth::sampler::InstrumentSlot instrumentSlot{instrumentPlayer, this};

    JUCE_DECLARE_WEAK_REFERENCEABLE(SamplerModule)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerModule)
};
