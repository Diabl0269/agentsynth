#pragma once

#include "../GateEdges.h"
#include "../ModTargetList.h"
#include "../ModuleBase.h"
#include "../RestartGhosts.h"
#include "../UnisonMix.h"
#include "../UnisonVoicing.h"
#include "../VoiceCountSource.h"
#include "WavetableTableBuilder.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <vector>

/**
    Wavetable oscillator with a scannable "3D" table (Serum / Vital style).

    A wavetable is a stack of single-cycle frames. The Position parameter scans
    continuously through the stack, cross-fading between adjacent frames — that scan is
    what makes the table three-dimensional (phase x frame x amplitude). Six built-in
    tables ship with the module and any audio file can be loaded as a custom table.

    Anti-aliasing: every frame is stored as a mip pyramid. Mip m is band-limited to
    mipHarmonicLimit(m) harmonics, so the render path picks a mip whose highest harmonic
    still sits below Nyquist for the note being played. No oversampling and no per-sample
    filtering is needed — the band limiting is baked into the tables.

    Threading: built-in tables are immutable and shared process-wide. A wavetable loaded
    from disk is built on the message thread and handed to the audio thread through a
    pending/retired slot pair guarded by a SpinLock. The audio thread never allocates and
    never frees a table (see publishLoadedTable / adoptPendingTable).
*/
class WavetableOscillatorModule
    : public ModuleBase
    , public synth::VoiceCountSource {
public:
    // -------------------------------------------------------------------------
    // Channel map
    //
    // Visible input jacks. In mono mode a jack's index IS its raw channel; in poly mode
    // channels 0-7 are the per-voice pitch fan and the shared mod-CV block starts at
    // kPolyModCVBase, so jack j (j >= 1) lands on kPolyModCVBase + j - 1.
    //
    // Gate is the last jack and is not a mod CV: mono reads one channel (raw 16 = its jack index),
    // poly an eight-wide fan at kGateBase. A rising edge restarts that voice's phases on its own sample.
    //
    // New jacks are only ever APPENDED — Position..Level keep their original channel numbers
    // so previously saved patches still route to the same targets.
    // -------------------------------------------------------------------------
    enum Jack {
        kJackPitch = 0, // mono: shares ch0 with Audio L, so mono pitch comes from MIDI
        kJackPosition,
        kJackOctave,
        kJackCoarse,
        kJackFine,
        kJackLevel,
        kJackWarp,   // Warp Amount
        kJackPhase,  // retrigger phase
        kJackRand,   // random-phase amount
        kJackDetune, // unison detune
        kJackSpread, // unison phase spread
        kJackWidth,  // unison stereo width
        kJackBlend,  // unison blend (centre voice vs. the detuned stack)
        kJackSub,    // sub-oscillator level
        kJackPan,
        kJackSync, // audio-rate input for Hard Sync / Ring Mod / AM
        kJackGate, // a rising edge restarts the voice's phases (a new note)
        kNumJacks
    };

    static constexpr int kNumVoices = 8;
    static constexpr int kNumModCV = kJackGate - 1;              // every jack except Pitch and Gate
    static constexpr int kPolyModCVBase = kNumVoices;            // poly shared-CV block start
    static constexpr int kGateBase = kPolyModCVBase + kNumModCV; // 23: poly Gate fan, 8 wide
    static constexpr int kJackInputs = kGateBase + kNumVoices;   // 31: the jacks' channels, mono and poly
    /** The knobs that take a cable and have no jack, one channel each after the jacks. Append only. */
    static constexpr std::array<synth::ModTargetSpec, 2> kModTargets{
        {{"unison", synth::ModRead::NoteOn}, {"fmAmount", synth::ModRead::Live}}};
    static constexpr int kUnisonCvChannel = kJackInputs; // 31, the same in mono and poly
    static constexpr int kFmCvChannel = kJackInputs + 1; // 32, the FM knob's cable
    static constexpr int kNumInputs = kJackInputs + (int)kModTargets.size();
    // A LITERAL, not derived from the input count: it must never move, saved Audio R routings depend on
    // raw output channel 23. The poly Gate fan aliases the Audio R block exactly (like the Oscillator's
    // ch14-19), so it is scanned before any write or clear.
    static constexpr int kRightBase = 23;
    static constexpr int kNumOutputs = kNumInputs; // 33: audio to 30, then silent pass-through channels
    static_assert(kNumOutputs >= kNumInputs, "outputs must cover every input channel");

    /** Raw channel carrying jack `jack`'s CV, for the current voice mode. */
    static constexpr int modCVChannelFor(int jack, bool poly) { return poly ? (kPolyModCVBase + jack - 1) : jack; }

    // -------------------------------------------------------------------------
    // Warp / voicing / import modes
    // -------------------------------------------------------------------------
    /** Table-read warps, applied between mip selection and output.
        `Off` must stay index 0 so an old preset without the parameter defaults to no warp. */
    enum class Warp { Off = 0, Sync, BendPlus, BendMinus, PWM, Asym, Flip, Mirror, Quantize, Remap, Formant, Count };

    /** Interval stack applied across the unison voices, on top of Detune. */
    enum class Stack { Detune = 0, Octave, PowerChord, Twelfth, Major, Minor, Count };

    /** What the Sync jack does to the oscillator. */
    enum class SyncMode { Off = 0, HardSync, RingMod, AM, Count };

    /** How an audio file is cut into single-cycle frames on import. */
    enum class ImportMode {
        Auto = 0,
        Fixed256,
        Fixed512,
        Fixed1024,
        Fixed2048,
        SingleCycle,
        PitchDetect,
        Spectral,
        Count
    };

    /** Frame-read interpolation quality. */
    enum class Interpolation { Linear = 0, Hermite, Count };

    /** Frame size implied by an import mode, or 0 when the mode decides at import time. */
    static constexpr int fixedFrameSizeFor(ImportMode mode) {
        switch (mode) {
        case ImportMode::Fixed256:
            return 256;
        case ImportMode::Fixed512:
            return 512;
        case ImportMode::Fixed1024:
            return 1024;
        case ImportMode::Fixed2048:
            return 2048;
        default:
            return 0;
        }
    }

    // -------------------------------------------------------------------------
    // Table geometry
    // -------------------------------------------------------------------------
    // Forwards to WavetableTableBuilder.h, so WavetableOscillatorModule::X call sites keep compiling.
    static constexpr int kFrameSize = wavetable::kFrameSize;
    static constexpr int kMaxFrames = 64;             // frames retained from a loaded file
    static constexpr int kBuiltInFrames = 32;         // frames per built-in table
    static constexpr float kBuiltInTargetRms = 0.55f; // every built-in table's mean frame RMS (-5 dB)
    static constexpr float kBuiltInMaxPeak = 2.0f;    // loudness gain stops here (+6 dB over a full-scale table)
    static constexpr int kNumMips = wavetable::kNumMips;
    static constexpr int kMaxHarmonic = wavetable::kMaxHarmonic;
    static constexpr int kNumBuiltIns = 6;                  // Basic Shapes .. Digital
    static constexpr int kLoadedTableChoice = kNumBuiltIns; // "Loaded File" choice index

    static constexpr int mipLength(int m) { return wavetable::mipLength(m); }
    static constexpr int mipHarmonicLimit(int m) { return wavetable::mipHarmonicLimit(m); }
    static constexpr int mipOrder(int m) { return wavetable::mipOrder(m); }

    using Wavetable = wavetable::Wavetable;
    using TablePtr = wavetable::TablePtr;
    using TableBuilder = wavetable::TableBuilder;

    // -------------------------------------------------------------------------
    // Construction
    // -------------------------------------------------------------------------
    WavetableOscillatorModule();

    // -------------------------------------------------------------------------
    // ModuleBase
    // -------------------------------------------------------------------------
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;

    /** Import mode currently selected on the module. */
    ImportMode currentImportMode() const {
        return (ImportMode)juce::jlimit(0, (int)ImportMode::Count - 1, importModeParam->getIndex());
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    /** MIDI notes this module received itself and holds, shown ~200 ms so a short note counts. */
    int displayVoiceCount() const noexcept override { return voiceCountLatch.value(); }

    // -------------------------------------------------------------------------
    // Ports / modulation
    // -------------------------------------------------------------------------
    /** Jack labels, indexed by the Jack enum. */
    static const juce::String* jackLabels();
    static const juce::String* jackParamIds();

    std::vector<ModulationTarget> getModulationTargets() const override;
    float cvForModulatedValue(const juce::RangedAudioParameter&, float base, float value) const override;

    juce::String getInputPortLabel(int i) const override {
        if (mods_.ownsChannel(i))
            return mods_.label(i);
        return (i >= 0 && i < kNumJacks) ? jackLabels()[i] : ModuleBase::getInputPortLabel(i);
    }
    juce::String getOutputPortLabel(int i) const override { return splitAudioLabel(i); }
    int getVisibleInputPortCount() const override { return kNumJacks; }
    int getVisibleOutputPortCount() const override { return splitAudioJackCount(); }
    int rightAudioLegChannel() const override { return kRightBase; }
    int polyGateInputChannel() const override { return kGateBase; }

    // processBlock consumes note-on for the mono-mode MIDI pitch fallback, same as
    // OscillatorModule, but never writes to the MIDI buffer.
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Oscillator; }
    ModuleType getModuleType() const override { return ModuleType::Wavetable; }

    LogicalPort mapInputChannel(int raw) const override;

    /** Audio L on the voice block (ch0, or ch0-7 in poly), Audio R from kRightBase; poly fans both eight wide. */
    LogicalPort mapOutputChannel(int raw) const override;

    bool isAutoPromotableModTarget(int dstChannel) const override;

    // -------------------------------------------------------------------------
    // State (adds the loaded wavetable path on top of the base parameter dump)
    // -------------------------------------------------------------------------
    void getStateInformation(juce::MemoryBlock& destData) override;

    // Non-parameter state that must survive a graph rebuild (undo/redo, preset save/load).
    // This — not getStateInformation — is what AIStateMapper::graphToJSON persists, so the
    // loaded wavetable path has to be published here or it is silently lost on preset load.
    juce::var getExtraState() const override;

    void setExtraState(const juce::var& state) override;

    void setStateInformation(const void* data, int sizeInBytes) override;

    /** A stored node without Detune, Blend, Width or Rand keeps the values it had before those defaults changed. */
    void applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) override;

    // -------------------------------------------------------------------------
    // Wavetable loading (message thread)
    // -------------------------------------------------------------------------
    /** Reads `file` as a wavetable and hands it to the audio thread; false (table untouched) when it cannot. Selects
        nothing: a caller that wants it heard also picks "Loaded File". Message thread only. */
    bool loadWavetableFile(const juce::File& file);
    /** Reads and builds `file` as `mode` cuts it; null when it cannot. Any thread: it touches no module. */
    static TablePtr decodeWavetableFile(const juce::File& file, ImportMode mode);

    /** Plays `formula` as the loaded table (in place of a file), and saves its text; as with a file, a caller that
       wants it heard also picks "Loaded File". Message thread only. */
    void setFormula(const synth::shapes::ShapeFormula& formula);
    /** The formula the loaded table was made from; empty when it came from a file or there is none. */
    juce::String getFormulaText() const { return formulaText_; }

    /** True for any extension the wavetable loader can read. */
    static bool isSupportedWavetableFile(const juce::File& file) {
        return file.hasFileExtension("wav;aiff;aif;flac;ogg");
    }

    // -------------------------------------------------------------------------
    // Wavetable folder browser (message thread)
    // -------------------------------------------------------------------------
    /** Points the browser at a directory and rescans it. Selecting a folder does NOT load
        anything — call selectWavetableAt / nextWavetable to actually swap the table. */
    void setWavetableFolder(const juce::File& folder);

    juce::File getWavetableFolder() const { return wavetableFolder; }
    int getFolderWavetableCount() const { return folderEntries.size(); }
    int getFolderIndex() const { return folderIndex; }
    juce::File getFolderWavetable(int index) const {
        return juce::isPositiveAndBelow(index, folderEntries.size()) ? folderEntries[index] : juce::File();
    }

    /** Loads entry `index` of the scanned folder; false (cursor unmoved) when out of range or unreadable. */
    bool selectWavetableAt(int index);

    /** Steps the folder cursor by `delta` entries, wrapping, and skips files that fail to load. */
    bool stepWavetable(int delta);

    bool nextWavetable() { return stepWavetable(1); }
    bool previousWavetable() { return stepWavetable(-1); }

    /** File backing the loaded table (or one a project open is still decoding), or an invalid File when none. */
    juce::File getWavetableFile() const;

    /** Frame count of the table the module would currently play. */
    int getNumFrames() const;

    /** Display name of the table the module would currently play. */
    juce::String getWavetableName() const;

    /** True when a file-backed table is available for the "Loaded File" choice. */
    bool hasLoadedWavetable() const { return messageLoadedTable != nullptr; }

    /** The Position knob's own value, 0..1. A display shows getModulatedScanPosition() instead. */
    float getScanPosition() const { return positionParam->get(); }

    /** The Position the oscillator plays now, 0..1: the knob plus the Position cable at the end of the last block
        while a note sounds, the knob alone at rest. Any thread. */
    float getModulatedScanPosition() const;

    /** The Warp amount the oscillator plays now, 0..1, the same way as getModulatedScanPosition(). Any thread. */
    float getModulatedWarpAmount() const;

    /** Fills `out` with numPoints samples of the frame at scan position `position`, for UI
        display. Message thread only. */
    void getDisplayWaveformAt(std::vector<float>& out, int numPoints, float position) const;

    /** As above, warped by `warpAmount` (0..1) instead of the knob. Message thread only. */
    void getDisplayWaveformAt(std::vector<float>& out, int numPoints, float position, float warpAmount) const;

    /** Changes to this value mean the drawn waveform changed shape. The display's repaint
        gate folds it in so a Warp tweak redraws without an unconditional per-tick repaint. */
    int getWarpSignature() const;

    /** getWarpSignature() for a drawn Warp amount of `warpAmount`. */
    int getWarpSignature(float warpAmount) const;

    /** Fills `out` with the frame currently under the scan position. Message thread only. */
    void getDisplayWaveform(std::vector<float>& out, int numPoints) const {
        getDisplayWaveformAt(out, numPoints, positionParam->get());
    }

private:
    static constexpr int MAX_VOICES = kNumVoices;
    static constexpr int MAX_UNISON = 8;
    static constexpr int kMaxBlock = 4096;

    // ---- Oversampling -------------------------------------------------------
    // Warps that introduce a discontinuity or an amplitude nonlinearity generate harmonics the
    // mip pyramid cannot pre-empt, so those modes render at kOversample x and are decimated
    // back down. The whole voice — every unison sub-oscillator plus the sub — is summed at the
    // oversampled rate and decimated once, which is valid because decimation is linear and
    // costs one filter per voice instead of one per sub-oscillator.
    static constexpr int kOversample = 4;
    static constexpr int kDecimTaps = 33;

    /** Windowed-sinc decimation FIR, cutting at the base-rate Nyquist. Built once and shared:
        the coefficients are constant, only the per-voice delay line is stateful. */
    static const std::array<float, kDecimTaps>& decimationKernel();

    /** Per-voice delay line for the decimator. Push kOversample sub-samples, then read once. */
    struct Decimator {
        std::array<float, kDecimTaps> history{};
        int writePos = 0;

        void reset() {
            history.fill(0.0f);
            writePos = 0;
        }

        inline void push(float x) {
            history[(size_t)writePos] = x;
            if (++writePos == kDecimTaps)
                writePos = 0;
        }

        inline float read() const {
            const auto& k = decimationKernel();
            float acc = 0.0f;
            int idx = writePos; // oldest sample
            for (int i = 0; i < kDecimTaps; ++i) {
                acc += history[(size_t)idx] * k[(size_t)i];
                if (++idx == kDecimTaps)
                    idx = 0;
            }
            return acc;
        }
    };

    /** What a restart replaces and a ghost keeps running: the phases, the sub phase and the decimator history. */
    struct StackState {
        float phase[MAX_UNISON]{};       // slave phase, what actually reads the table
        float masterPhase[MAX_UNISON]{}; // drives Sync's reset and Formant's window
        float fmPhase[MAX_UNISON]{};     // each voice's FM modulator, restarted with it
        float subPhase = 0.0f;
        Decimator decimator[2];     // one per stereo leg -- panning happens before decimation
        synth::LowBandTrim lowTrim; // takes the in-phase start's extra low band back out; a ghost keeps its own

        /** Restarts every sub-oscillator at the configured retrigger phase. `spread`
            decorrelates the unison stack, `randomAmount` adds per-note jitter -- without
            either, a unison stack or a poly chord attacks perfectly phase-correlated and
            comb-filters itself. `draws` (0..1, one per unison voice) place that jitter. */
        void resetPhases(float startPhase, float spread, float randomAmount, int unisonCount, const float* draws) {
            const int count = std::max(1, unisonCount);
            for (int u = 0; u < MAX_UNISON; ++u) {
                float p = startPhase;
                if (count > 1)
                    p += spread * (float)synth::unisonSpreadSlot(u, count) / (float)count;
                p = synth::unisonRestartPhase(p, randomAmount, draws[u]);
                phase[u] = p;
                masterPhase[u] = p;
                fmPhase[u] = 0.0f;
            }
            subPhase = startPhase - std::floor(startPhase);
            lowTrim = {};
            decimator[0].reset();
            decimator[1].reset();
        }

        void resetSyncPhases() {
            for (int u = 0; u < MAX_UNISON; ++u)
                phase[u] = masterPhase[u] = fmPhase[u] = 0.0f;
        }
    };

    static constexpr int kMaxMidiRestarts = 64;

    struct VoiceState {
        StackState stack;
        synth::RestartGhosts<StackState> ghosts; // the stacks from before a restart, running out
        juce::SmoothedValue<float> smoothedFreq;
        float lastMidiNote = 69.0f;
        GateEdges gateEdges; // this block's rising Gate edges, each a note that restarts the phases
        bool active = false; // poly: was this voice sounding last block?
        std::array<int, kMaxMidiRestarts> midiRestarts{};
        int numMidiRestarts = 0;
        int nextMidiRestart = 0;
        float restartDraws[MAX_UNISON] = {}; ///< each unison voice's random draw at the last note start, 0..1
        float samplesSinceRestart = 1e9f;    ///< samples since the last note start, for the stack's in-phase start
        float coherenceWeight = 0.0f;        ///< `unisonCoherenceWeight` at that start
        synth::SyncRestartRun sync;          ///< tells oscillator sync from a note, and holds the sub-sample lead

        void addMidiRestart(int offset);
        bool restartFiresAt(int s, float& lead);
    };

    // -------------------------------------------------------------------------
    // Table synthesis (message thread only)
    //
    // TableBuilder (an alias for wavetable::TableBuilder above) does the actual FFT work; the
    // functions below use it to synthesise the built-in tables and to import an audio file.
    // Bodies are in WavetableOscillatorModule.cpp (to keep this header under the
    // file-size cap).
    // -------------------------------------------------------------------------
    static float classicShapeHarmonic(int shape, int h);
    static void builtInSpectrum(int tableIndex, int frame, int numFrames, float* cosAmp, float* sinAmp);
    static const std::array<TablePtr, kNumBuiltIns>& builtInTables();
    static std::array<TablePtr, kNumBuiltIns> buildBuiltInTables();

    /** Splits mono sample data into single-cycle frames, cut as `mode` says, and builds their mip pyramids. */
    static TablePtr buildTableFromSamples(const float* samples, int numSamples, const juce::String& name,
                                          const juce::String& sourcePath, ImportMode mode);
    static bool isPowerOfTwo(int v);
    /** Linear-resamples srcLen samples into exactly dstLen samples. */
    static void resample(const float* samples, int srcLen, float* out, int dstLen);
    /** The waveform period in samples (normalised autocorrelation), or kFrameSize when nothing correlates. */
    static int detectPeriod(const float* samples, int numSamples);

    // -------------------------------------------------------------------------
    // Table handoff, message thread <-> audio thread
    // -------------------------------------------------------------------------
    /** Publishes a freshly built table. Reclaims the slot the audio thread retired first,
        so the audio thread never has to free anything. */
    void publishLoadedTable(TablePtr table);
    void restoreFormula(const juce::String& text); // from a saved state; empty takes the formula away
    static TablePtr buildTableFromFormula(const synth::shapes::ShapeFormula& formula);
    bool deferWavetableLoad(const juce::File& file); // inside a project open on screen; false: load now

    /** Audio thread: take a published table if one is waiting. Pointer moves only — no
        allocation, no deallocation. Skipped (and retried next block) when the message
        thread is mid-publish or has not reclaimed the previous table yet. */
    void adoptPendingTable();

    /** Table the audio thread should render, honouring the Table choice and falling back
        to the first built-in when "Loaded File" is selected with nothing loaded. */
    const Wavetable* audioTable() const {
        const int choice = tableParam->getIndex();
        if (choice == kLoadedTableChoice)
            return audioLoadedTable != nullptr ? audioLoadedTable.get() : builtInTables()[0].get();
        return builtInTables()[(size_t)juce::jlimit(0, kNumBuiltIns - 1, choice)].get();
    }

    /** Message-thread mirror of audioTable(), for UI queries and state save. */
    const Wavetable* selectedTableForMessageThread() const {
        const int choice = tableParam->getIndex();
        if (choice == kLoadedTableChoice)
            return messageLoadedTable != nullptr ? messageLoadedTable.get() : builtInTables()[0].get();
        return builtInTables()[(size_t)juce::jlimit(0, kNumBuiltIns - 1, choice)].get();
    }

    // -------------------------------------------------------------------------
    // Render helpers
    // -------------------------------------------------------------------------
    static float frequencyForMidiNote(float midiNote) { return 440.0f * std::pow(2.0f, (midiNote - 69.0f) / 12.0f); }

    /** Applies the Octave / Coarse / Fine tuning parameters to a base frequency. */
    float tunedFrequency(float baseHz) const {
        const float semis = (float)octaveParam->get() * 12.0f + (float)coarseParam->get() + fineParam->get() / 100.0f;
        return semis != 0.0f ? baseHz * std::pow(2.0f, semis / 12.0f) : baseHz;
    }

    /** Linear read of one stored frame at a normalised phase, wrapping at the end. */
    static float readFrame(const Wavetable& wt, int mip, int frame, float phase) {
        const int len = mipLength(mip);
        const float fp = phase * (float)len;
        int i0 = (int)fp;
        if (i0 < 0)
            i0 = 0;
        if (i0 >= len)
            i0 = len - 1;
        const int i1 = (i0 + 1 == len) ? 0 : i0 + 1;
        const float frac = fp - (float)i0;
        const float* d = wt.frameData(mip, frame);
        return d[i0] + (d[i1] - d[i0]) * frac;
    }

    /** 4-point Catmull-Rom (Hermite) read of one stored frame.

        The coarse mips are only 64-256 samples long, where linear interpolation between
        stored points visibly droops the top harmonics; the cubic fit follows the curve
        instead of chording it, at the cost of three extra taps per read. */
    static float readFrameHermite(const Wavetable& wt, int mip, int frame, float phase) {
        const int len = mipLength(mip);
        const float fp = phase * (float)len;
        int i1 = (int)fp;
        if (i1 < 0)
            i1 = 0;
        if (i1 >= len)
            i1 = len - 1;
        const float t = fp - (float)i1;

        const float* d = wt.frameData(mip, frame);
        const int mask = len - 1; // every mip length is a power of two
        const float y0 = d[(i1 - 1) & mask];
        const float y1 = d[i1];
        const float y2 = d[(i1 + 1) & mask];
        const float y3 = d[(i1 + 2) & mask];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    static float readFrameWith(const Wavetable& wt, int mip, int frame, float phase, bool hermite) {
        return hermite ? readFrameHermite(wt, mip, frame, phase) : readFrame(wt, mip, frame, phase);
    }

    /** Bilinear read: interpolates within the frame (phase) and between frames (scan). */
    static float sampleTable(const Wavetable& wt, int mip, float posFrames, float phase, bool hermite = false) {
        const int last = wt.numFrames - 1;
        int f0 = (int)posFrames;
        if (f0 < 0)
            f0 = 0;
        if (f0 >= last)
            return readFrameWith(wt, mip, last, phase, hermite);

        const float frac = posFrames - (float)f0;
        const float a = readFrameWith(wt, mip, f0, phase, hermite);
        const float b = readFrameWith(wt, mip, f0 + 1, phase, hermite);
        return a + (b - a) * frac;
    }

    /** Finest mip whose highest harmonic still clears Nyquist for a phase increment of
        dt cycles/sample. */
    static int selectMip(float dt) {
        if (!(dt > 0.0f))
            return 0;
        const int maxHarmonic = std::max(1, (int)(0.5f / dt));
        for (int m = 0; m < kNumMips; ++m)
            if (mipHarmonicLimit(m) <= maxHarmonic)
                return m;
        return kNumMips - 1;
    }

    // -------------------------------------------------------------------------
    // Warp
    //
    // A warp reshapes the table read AFTER the mip has been chosen, so it can reintroduce
    // exactly the aliasing the pyramid exists to prevent. Two defences, applied together:
    //
    //   1. warpRateFactor() reports how much faster than 1x a mode can sweep the table at its
    //      steepest point. selectMip() is fed dt * factor, so the stored frame is already
    //      band-limited for the fastest read the warp will perform.
    //   2. warpNeedsOversampling() flags the modes whose output has a step or an amplitude
    //      nonlinearity — those generate harmonics no amount of input band-limiting can
    //      prevent, so they render at kOversample x and are filtered on the way back down.
    //
    // Anything added here must be covered by HighNotesDoNotAlias, which sweeps every mode.
    // -------------------------------------------------------------------------

    /** Steepest phase-map slope a mode reaches, i.e. the factor by which it can outrun a
        plain 1x table read. Modes that leave the read rate alone report 1. */
    static float warpRateFactor(Warp mode, float amount) {
        const float a = juce::jlimit(0.0f, 1.0f, amount);
        switch (mode) {
        case Warp::Sync:
            return 1.0f + a * 7.0f;
        case Warp::BendPlus:
        case Warp::BendMinus:
            return 1.0f + a;
        case Warp::Asym: {
            const float w = asymBreakpoint(a);
            return 0.5f / std::min(w, 1.0f - w);
        }
        case Warp::Mirror:
            return 1.0f + a;
        case Warp::Remap:
            return 1.0f; // a staircase is flat between steps; the steps are what oversampling handles
        case Warp::Formant:
            return 1.0f + a * 3.0f;
        case Warp::Off:
        case Warp::PWM:
        case Warp::Flip:
        case Warp::Quantize:
        case Warp::Count:
        default:
            return 1.0f;
        }
    }

    /** True for modes whose output is discontinuous or amplitude-nonlinear. */
    static bool warpNeedsOversampling(Warp mode, float amount) {
        if (amount <= 0.0f)
            return false;
        switch (mode) {
        case Warp::Sync:     // slave phase jumps when the master wraps
        case Warp::Flip:     // hard amplitude fold
        case Warp::Quantize: // amplitude staircase
        case Warp::Remap:    // phase staircase
            return true;
        default:
            return false;
        }
    }

    static float asymBreakpoint(float amount) { return 0.5f - juce::jlimit(0.0f, 1.0f, amount) * 0.4f; }

    /** Largest warp amount whose sped-up table read still lands below Nyquist.

        Mip selection band-limits the HARMONICS of a read, but a mode like Sync also multiplies
        the read's own fundamental — at 8x, a 4 kHz note reads at 33 kHz, which no mip can
        rescue. Backing the amount off at extreme pitches keeps the anti-aliasing guarantee
        instead of trading it for a knob that goes all the way up. At musical pitches the clamp
        never binds: an 8x Sync only starts costing amount above about 1.8 kHz.

        The bound is the BASE Nyquist, deliberately not the oversampled one. The oversampling
        headroom exists for the harmonics a warp's discontinuity throws off, and those get
        filtered away on the way back down; the sped-up read's own fundamental has to stay
        audible after that filter. Spending the headroom here instead would let Sync push the
        slave past 22 kHz, where the decimator removes it and the knob just fades to silence. */
    static float clampWarpAmount(Warp mode, float amount, float dt) {
        if (!(dt > 0.0f))
            return amount;

        const float maxRate = 0.45f / dt;
        const auto limitFor = [&](float perUnit) { return juce::jlimit(0.0f, amount, (maxRate - 1.0f) / perUnit); };

        switch (mode) {
        case Warp::Sync:
            return limitFor(7.0f);
        case Warp::Formant:
            return limitFor(3.0f);
        case Warp::BendPlus:
        case Warp::BendMinus:
        case Warp::Mirror:
            return limitFor(1.0f);
        case Warp::Asym: {
            // rate = 0.5 / (0.5 - 0.4a), so a = (0.5 - 0.5/rate) / 0.4
            const float maxA = (maxRate > 1.0f) ? ((0.5f - 0.5f / maxRate) / 0.4f) : 0.0f;
            return juce::jlimit(0.0f, amount, maxA);
        }
        default:
            return amount;
        }
    }

    static float wrapPhase(float p) { return p - std::floor(p); }

    /** Maps the running phase through the mode's phase distortion. `master` is the
        undistorted phase; the return value is what reads the table. */
    static float warpPhaseMap(Warp mode, float master, float amount) {
        const float a = juce::jlimit(0.0f, 1.0f, amount);
        const float p = wrapPhase(master);

        switch (mode) {
        case Warp::Sync:
            return wrapPhase(p * (1.0f + a * 7.0f));

        case Warp::BendPlus:
            // Slope runs 1-a .. 1+a, so the read never outpaces warpRateFactor().
            return (1.0f - a) * p + a * p * p;

        case Warp::BendMinus:
            return (1.0f - a) * p + a * p * (2.0f - p);

        case Warp::Asym: {
            const float w = asymBreakpoint(a);
            return (p < w) ? (0.5f * p / w) : (0.5f + 0.5f * (p - w) / (1.0f - w));
        }

        case Warp::Mirror: {
            const float mirrored = (p < 0.5f) ? (2.0f * p) : (2.0f * (1.0f - p));
            return p + (mirrored - p) * a;
        }

        case Warp::Remap: {
            const int steps = 4 + (int)((1.0f - a) * 60.0f);
            const float stepped = std::floor(p * (float)steps) / (float)steps;
            return p + (stepped - p) * a;
        }

        case Warp::Formant:
            return wrapPhase(p * (1.0f + a * 3.0f));

        case Warp::Off:
        case Warp::PWM:
        case Warp::Flip:
        case Warp::Quantize:
        case Warp::Count:
        default:
            return p;
        }
    }

    /** Amplitude-domain half of a warp, applied to the value read from the table. */
    static float warpSample(Warp mode, float s, float amount, float master) {
        const float a = juce::jlimit(0.0f, 1.0f, amount);
        switch (mode) {
        case Warp::Flip: {
            // Wavefolder: drive, then reflect anything past +/-1 back inside.
            float driven = s * (1.0f + a * 3.0f);
            for (int i = 0; i < 4 && (driven > 1.0f || driven < -1.0f); ++i)
                driven = (driven > 1.0f) ? (2.0f - driven) : (-2.0f - driven);
            return s + (driven - s) * a;
        }
        case Warp::Quantize: {
            const float steps = 2.0f + (1.0f - a) * 30.0f;
            const float stepped = std::round(s * steps) / steps;
            return s + (stepped - s) * a;
        }
        case Warp::Formant: {
            // Raised-cosine window over the master cycle keeps the sped-up read continuous at
            // the cycle edge, which is what makes this a formant shift rather than a buzz.
            const float w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * wrapPhase(master));
            return s * (1.0f - a + a * w);
        }
        default:
            return s;
        }
    }

    // FM (WavetableOscillatorModuleFm.cpp): a sine at Ratio x each unison voice's pitch phase-modulates its read.
    static constexpr float kFmMaxDeviation = 1.5f; ///< peak frequency swing at full FM, in multiples of the note
    static constexpr int kFmMaxRatio = 8;
    /** Peak frequency swing (multiples of the note) for an FM amount of 0..1. */
    static float fmDeviationFor(float amount);
    /** How much faster than 1x an FM read sweeps the table, for mip selection; `dt` is cycles per sample. */
    static float fmRateFactor(float deviation, int ratio, float dt);
    /** `deviation` faded out as the modulator (`ratio` x `dt`) nears Nyquist, where its sidebands would fold. */
    static float fmDeviationAt(float deviation, int ratio, float dt);

    /** Reads the table for one sub-oscillator, applying the active warp.
        PWM is handled here rather than in warpPhaseMap because it needs two table reads. */
    static float readWarped(const Wavetable& wt, int mip, float posFrames, float master, Warp mode, float amount,
                            bool hermite) {
        if (mode == Warp::Off || amount <= 0.0f)
            return sampleTable(wt, mip, posFrames, wrapPhase(master), hermite);

        if (mode == Warp::PWM) {
            // Classic PWM: the wave minus a phase-shifted copy of itself. Subtracting two reads
            // of the same band-limited table cannot add harmonics, so this mode is alias-free
            // by construction and needs neither a mip nudge nor oversampling.
            const float shift = 0.5f - amount * 0.49f;
            const float a = sampleTable(wt, mip, posFrames, wrapPhase(master), hermite);
            const float b = sampleTable(wt, mip, posFrames, wrapPhase(master + shift), hermite);
            return a - b;
        }

        const float phase = warpPhaseMap(mode, master, amount);
        const float raw = sampleTable(wt, mip, posFrames, wrapPhase(phase), hermite);
        return warpSample(mode, raw, amount, master);
    }

    // -------------------------------------------------------------------------
    // Unison stacking
    // -------------------------------------------------------------------------
    /** Semitone offset of unison voice `u` for the selected stack mode. Voice 0 always stays
        at the root so Blend can fade the stack against an unshifted centre. */
    static float stackSemitones(Stack mode, int u, int unisonCount);

    // The balance pan law itself lives on ModuleBase::panGains — Oscillator and Filter have
    // Audio L/R blocks of their own too, and all three modules must place a signal identically.

    static bool isChannelActive(const juce::AudioBuffer<float>& buffer, int ch, int numSamples);

    /** Whether the right leg reaches a cable: always when split, and from a collapsed jack in mono mode, whose one
        jack owns both legs (mapOutputChannel). A collapsed poly jack shows the left legs only. */
    bool rightLegHeard() const { return isDualIO() || !polyParam->get(); }

    /** Everything about a block that is the same for every voice. Gathered once in
        process*Mode so the per-voice renderer does not re-read parameters eight times. */
    struct BlockSettings {
        int unisonCount = 1;
        float detuneCents = 0.0f;
        Warp warp = Warp::Off;
        Stack stack = Stack::Detune;
        SyncMode syncMode = SyncMode::Off;
        Interpolation interpolation = Interpolation::Linear;
        bool pitchModulated = false;
        bool oversample = false;
        float subOctaveRatio = 0.5f; // -1 octave
        float subPosition = 0.0f;    // scan position of the sub's shape in Basic Shapes
        bool fm = false;             // any FM in this block
        int fmRatio = 1;
        // Per-block voicing gains (width/blend move slowly; their CV lands at block rate).
        int renderCount = 1;  // voices that still sound, leaving ones included
        synth::UnisonMix mix; // the voice gains and their ramps over the block
        float uniRatio[MAX_UNISON]{};
    };

    /** What one sample of a stack reads besides its own phases. */
    struct SampleParams {
        const Wavetable* wt = nullptr;
        const Wavetable* subTable = nullptr;
        const int* uniMip = nullptr;
        float dt = 0.0f;
        float mipRateScale = 1.0f;
        float posFrames = 0.0f;
        float warpAmount = 0.0f;
        float fmIndex = 0.0f; // radians of phase swing / 2 pi, this sample
        float subLevel = 0.0f;
        float subPosFrames = 0.0f;
        bool hermite = false;
        float norm = 1.0f;
        float gainL[MAX_UNISON]{};
        float gainR[MAX_UNISON]{};
    };

    struct StackOut {
        float left = 0.0f;
        float right = 0.0f;
    };
    StackOut renderStackSample(StackState& st, const BlockSettings& bs, const SampleParams& p) const;
    StackOut renderWithGhosts(VoiceState& voice, StackOut live, const BlockSettings& bs, const SampleParams& p) const;

    /** Renders one voice into `outL` / `outR`. freqRamp holds the (already smoothed)
        per-sample base frequency in Hz; positionRamp / levelRamp hold the smoothed parameter
        values that the corresponding CV is added to. Scratch arrays only hold `cacheLen`
        entries, so blocks longer than kMaxBlock hold the last cached CV/ramp value for the
        remainder (same behaviour as OscillatorModule). */
    void renderVoice(const Wavetable& wt, VoiceState& voice, float* outL, float* outR, int numSamples, int cacheLen,
                     const BlockSettings& bs);

    /** Fills the per-sample parameter ramps for this block. */
    void fillParameterRamps(int numSamples);
    /** Caches the FM cable and fills the FM ramp; call before the CV channels are cleared. */
    void cacheFmCable(const juce::AudioBuffer<float>& buffer, int cacheLen, int numSamples);
    void fillFmRamp(int numSamples);

    /** Gathers the voice-independent settings for this block, including the unison gain
        mix. Width and Blend land at block rate: they are voicing settings whose CV does
        not need sample accuracy, and keeping them out of the inner loop keeps the
        oversampled path affordable. Call once per block: it advances the gain fades. */
    BlockSettings gatherBlockSettings(int numSamples);

    /** Marks the samples where the Sync input crosses zero going up. Computed once per block
        because every voice needs the same crossings, and the voices render one after another. */
    void buildSyncResets(int cacheLen, SyncMode mode);

    /** Restarts a voice's oscillators at the configured retrigger phase; with `fadeFromOld` the old sound
        runs out over kRestartFadeSamples. Phase / Rand / Spread are sampled at the note-on instant. `lead` is how far
        past the restart the sample being rendered lies (a Gate edge between two samples); only oscillator sync uses it.
     */
    void restartVoice(VoiceState& voice, int unisonCount, bool fadeFromOld, float lead = 0.0f);

    /** Counts one rendered sample for the sync detector and, when a sync restart fell between the last sample and this
        one, runs the stack on by that lead at the pitch `dt` (cycles per sample). */
    void advanceSyncLead(VoiceState& voice, const BlockSettings& bs, float dt);

    /** Tracks the block's MIDI note-ons: the pitch now, the restart at each note-on's own sample. */
    void scanMidi(const juce::MidiBuffer& midi, int numSamples);

    /** Settles this block's voice count before it is gathered (WavetableOscillatorModuleUnison.cpp). */
    void holdUnisonCable(const juce::AudioBuffer<float>& buffer, bool poly, int numSamples);
    int firstNoteStart(const float* pitchCV, bool poly, int numSamples) const;

    /** Fills freqRamp with a voice's smoothed per-sample frequency in Hz. */
    void fillFrequencyRamp(VoiceState& voice, float targetHz, int numSamples);

    // -------------------------------------------------------------------------
    // Mono mode (voice 0, MIDI driven)
    // -------------------------------------------------------------------------
    void processMonoMode(juce::AudioBuffer<float>& buffer);

    // -------------------------------------------------------------------------
    // Poly mode (voices 0-7, pitch CV in Hz on channels 0-7)
    // -------------------------------------------------------------------------
    void processPolyMode(juce::AudioBuffer<float>& buffer);

    /** Snapshots every shared mod-CV channel for this block. Doing it in one pass keeps the
        two voice modes from drifting apart as jacks are added. */
    void cacheModCV(const juce::AudioBuffer<float>& buffer, bool poly, int cacheLen, int numSamples);

    bool hasCV(int jack) const { return cvActive[(size_t)(jack - 1)]; }
    float cvAt(int jack, int idx) const {
        const size_t slot = (size_t)(jack - 1);
        return cvActive[slot] ? cvCache[slot][(size_t)idx] : 0.0f;
    }

    /** Finds the rising Gate edges of every voice (poly: the fan, mono: raw channel kJackGate for voice 0)
        before the block clears those channels. */
    void scanGateEdges(const juce::AudioBuffer<float>& buffer, bool poly, int numSamples);

    void pushToVisualBuffer(const juce::AudioBuffer<float>& buffer, int numSamples);

    /** Publishes the block's last Position and Warp for the display (WavetableOscillatorModuleLiveDisplay.cpp);
        `cacheLen` 0 publishes "at rest". Audio thread. */
    void publishLiveDisplayValues(int cacheLen);
    bool displayFollowsSound() const;
    void countHeldMidiNotes(const juce::MidiMessage& msg);

    // -------------------------------------------------------------------------
    // State
    // -------------------------------------------------------------------------
    VoiceState voices[MAX_VOICES];
    double currentSampleRate = 44100.0;
    float lowBandK = 0.07f;     ///< `synth::lowBandCoefficient` at the current rate
    int syncEdgeSamples = 1102; ///< synth::kSyncEdgeSeconds at the current sample rate
    juce::SmoothedValue<float> smoothedPosition;
    juce::SmoothedValue<float> smoothedLevel;
    juce::SmoothedValue<float> smoothedWarp;
    juce::SmoothedValue<float> smoothedSub;
    juce::SmoothedValue<float> smoothedPan;
    juce::SmoothedValue<float> smoothedFm;

    // Table handoff
    juce::SpinLock tableLock;            // guards pendingTable / retiredTable only
    TablePtr pendingTable;               // message thread -> audio thread
    TablePtr retiredTable;               // audio thread -> message thread
    TablePtr audioLoadedTable;           // audio thread only
    TablePtr messageLoadedTable;         // message thread only (UI queries, state save)
    juce::File pendingFile, missingFile; // message thread only: a decode in flight; a restored file that would not load
    juce::String formulaText_;           // message thread only: empty unless messageLoadedTable was made from it
    int fileLoadSerial = 0;              // message thread only: bumped by every load request

    // Wavetable folder browser (message thread only)
    juce::File wavetableFolder;
    juce::Array<juce::File> folderEntries;
    int folderIndex = -1;

    // Pre-allocated scratch — no heap traffic on the audio thread
    std::array<std::array<float, kMaxBlock>, kNumModCV> cvCache{};
    std::array<bool, kNumModCV> cvActive{};
    std::array<float, kMaxBlock> positionRamp{};
    std::array<float, kMaxBlock> levelRamp{};
    std::array<float, kMaxBlock> warpRamp{};
    std::array<float, kMaxBlock> subRamp{};
    std::array<float, kMaxBlock> panRamp{};
    std::array<float, kMaxBlock> fmRamp{};  ///< FM amount + cable, 0..1
    std::array<float, kMaxBlock> fmCable{}; ///< the FM cable, cached before the CV channels clear
    bool fmCableActive = false;
    std::array<float, kMaxBlock> freqRamp{};
    std::array<bool, kMaxBlock> syncResetCache{};
    // Somewhere to dump Audio R when the host hands us fewer channels than we declare.
    std::array<float, kMaxBlock> scratchRight{};
    std::array<float, MAX_VOICES> pitchCV{};

    float blockPeakWarpAmount = 0.0f;
    float blockPeakFmAmount = 0.0f;
    float lastSyncSample = 0.0f;
    std::atomic<float> liveScanPosition{-1.0f}; ///< audio -> UI; below 0 means at rest (show the knob)
    std::atomic<float> liveWarpAmount{-1.0f};   ///< audio -> UI, as liveScanPosition
    synth::VoiceCountLatch voiceCountLatch;     ///< the status bar's count; audio thread writes
    int blockPeakMidiNotes_ = 0;                ///< audio thread: most MIDI notes down at any point in the block
    int heldMidiNotes_ = 0;                     ///< audio thread: MIDI notes down now
    synth::UnisonMix unisonMix;
    juce::Random phaseRandom{0x5EED1234};

    juce::AudioParameterChoice* tableParam = nullptr;
    juce::AudioParameterFloat* positionParam = nullptr;
    juce::AudioParameterInt* octaveParam = nullptr;
    juce::AudioParameterInt* coarseParam = nullptr;
    juce::AudioParameterFloat* fineParam = nullptr;
    juce::AudioParameterFloat* levelParam = nullptr;
    juce::AudioParameterBool* polyParam = nullptr;
    juce::AudioParameterInt* unisonParam = nullptr;
    synth::ModTargetList mods_{kModTargets, kJackInputs};
    int heldUnison_ = -1;   ///< the voice count the Unison cable set at the last note start; -1 while the knob rules
    bool noteSeen_ = false; ///< a note has started since prepareToPlay
    int unisonNow_ = 1;     ///< the voice count this block renders
    juce::AudioParameterFloat* detuneParam = nullptr;
    juce::AudioParameterChoice* warpParam = nullptr;
    juce::AudioParameterFloat* warpAmountParam = nullptr;
    juce::AudioParameterFloat* phaseParam = nullptr;
    juce::AudioParameterFloat* randomPhaseParam = nullptr;
    juce::AudioParameterFloat* spreadParam = nullptr;
    juce::AudioParameterFloat* widthParam = nullptr;
    juce::AudioParameterFloat* blendParam = nullptr;
    juce::AudioParameterChoice* stackParam = nullptr;
    juce::AudioParameterFloat* subLevelParam = nullptr;
    juce::AudioParameterChoice* subOctaveParam = nullptr;
    juce::AudioParameterChoice* subShapeParam = nullptr;
    juce::AudioParameterFloat* panParam = nullptr;
    juce::AudioParameterChoice* syncModeParam = nullptr;
    juce::AudioParameterChoice* importModeParam = nullptr;
    juce::AudioParameterChoice* interpolationParam = nullptr;
    juce::AudioParameterFloat* fmAmountParam = nullptr;
    juce::AudioParameterInt* fmRatioParam = nullptr;

    JUCE_DECLARE_WEAK_REFERENCEABLE(WavetableOscillatorModule)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WavetableOscillatorModule)
};
