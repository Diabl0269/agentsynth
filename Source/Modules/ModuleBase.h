#pragma once

#include "CardViewState.h"
#include "ModuleChoiceState.h"
#include "ModuleOutputStage.h"
#include "Modules/NoteInbox.h"
#include "Modules/ParameterText.h"
#include "PortRole.h"
#include "VisualBuffer.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth {
class CanvasMidiLane;
class ModuleSnapshots;
class SnapshotVoices;
/** Constructor tag: the module opts in to snapshots, so its input bus gets the three Snap channels on top, and after
    them an eight-voice Pitch input when it has none of its own. `splitStereo` is ModuleBase::StereoAudio::Declared,
    `noStereoPair` StereoAudio::None. */
struct WithSnapshots {
    bool splitStereo = false;
    bool addsPitchInput = false;
    bool noStereoPair = false;
};
struct PitchKey;      // Music/PitchMovementSnap.h
class PitchKeySwitch; // Modules/PitchKey/PitchKeySwitch.h
struct PitchKeySwitchDelete {
    void operator()(PitchKeySwitch* pitchKey) const noexcept;
};
} // namespace synth

/** One CV jack that modulates a parameter. `name` is the jack label the mod matrix, the AI schema
    and the port tooltip show; `channelIndex` the raw input channel the jack owns. `paramId`, when
    set, names the `juce::AudioProcessorParameterWithID` the jack drives, so the card can find the
    knob even when the jack label is not the parameter's display name ("Rate" vs "Rate") —
    see ModuleBase::parameterForModTarget. Left empty for a jack with no knob (Oscillator's Pitch
    CV) or whose label already is the display name. */
struct ModulationTarget {
    juce::String name;
    int channelIndex;
    juce::String paramId;
    bool knobOnly = false; // never drawn as a gutter jack: reached only through its knob, even while that is hidden
};

enum class ModulationCategory { Envelope, LFO, Oscillator, Sequencer, Filter, FX, Other };

struct LogicalPort {
    int visibleJackIndex =
        0; // which visible jack (0..getVisible*PortCount()-1) a wire to this raw channel should anchor to
    PortRole role = PortRole::Other;
    bool isPolyGroupHead = false; // true only for the lowest raw channel of a poly fan
    int polyVoiceSpan = 1;        // 1 = mono; N = head of an N-voice fan
    int voiceStride = 1;          // raw-channel gap between a fan's voices; > 1 only for a collapsed split-block pair
};

enum class ModuleType {
    Oscillator,
    Filter,
    VCA,
    ADSR,
    LFO,
    Sequencer,
    PolySequencer,
    MidiKeyboard,
    PolyMidi,
    ExternalMidi,
    Attenuverter,
    Delay,
    Distortion,
    Reverb,
    Chorus,
    Phaser,
    Compressor,
    Flanger,
    Limiter,
    Gate,
    ParametricEQ,
    VoiceMixer,
    Bitcrusher,
    PitchShifter,
    RingModulator,
    Noise,
    Math,
    Sampler,
    DrumKit,
    Wavetable,
    MacroControl,
    SampleHold,
    EnvelopeFollower,
    Comparator,
    // Added after the first release. Types are saved by NAME (the module factory), never by
    // number, so inserting here renumbers nothing that is persisted.
    Pluck,
    Mallet,
    MultibandCompressor,
    // The device-input tap. A singleton in the patch (GraphEditor::isSingletonIOModule),
    // paired with the "Audio Output" node, which is still a juce::AudioGraphIOProcessor.
    AudioInput,
    // Internal-only: the timeline's "Track In" node. Created by the add-track flow, never
    // offered by the library and never authorable by a model.
    TimelineMidiSource,
    // Internal-only: the "Rec Tap" node an audio take records through. Auto-spliced in
    // front of Audio Output by the record flow; same three exclusions as Track In (no library row,
    // no replace-menu entry, never authorable — it names a file path on disk).
    RecordTap,
    // Internal-only: the timeline's "Track Audio" node — the disk-streaming playback end of
    // an audio track. Created by the add-track flow, same three exclusions as Track In and Rec Tap
    // (a model that could author one could point playback at a clip, and therefore a file, it
    // chose).
    TimelineAudioSource,
    // Internal-only: a third-party VST3/AU plugin hosted as a module
    // (synth::HostedPluginModule). Not offered by the library or the replace menu until the scan
    // list and load UX ship, and never authorable by a model — its "state" carries an opaque
    // byte blob handed straight to third-party code, which is the last thing that should arrive
    // from a model.
    HostedPlugin,
    // Internal-only: a Macro's audio/CV inlet jack (Macro I/O; docs/macros/ports.md). Created
    // by the macro port-creation flow, never offered by the library or the replace menu, and
    // never authorable by a model (kNonAuthorableModuleTypes) — a Macro Inlet only means anything
    // relative to the macro that created it, which a model has no way to have done. A pure
    // pass-through with a channel shape fixed at construction
    // (docs/macros/ports.md#a-port-shape-is-chosen-at-creation-and-then-fixed).
    MacroInlet,
    // Internal-only: a Macro's audio/CV outlet jack. Same exclusions and shape rule as
    // MacroInlet, mirrored in the other direction.
    MacroOutlet,
    // Internal-only: a Macro's MIDI inlet jack. A SEPARATE type from MacroInlet rather than a
    // "kind" flag on one type — following the TimelineMidiSource/TimelineAudioSource precedent
    // (Track In vs Track Audio), where the load-bearing reason is a construction-time channel
    // shape difference: ModuleBase(name, 0, 0) here vs ModuleBase(name, N, N) for MacroInlet, which
    // a single type would have to branch its fixed bus layout on — exactly what the fixed-channel-
    // count invariant makes awkward. A MIDI port carries no channel shape at all (no Mono/Stereo/
    // Poly-N), just acceptsMidi()/producesMidi(), like ExternalMidi/PolyMidi.
    MacroMidiInlet,
    MacroMidiOutlet, // Internal-only: a Macro's MIDI outlet jack. Same reasoning as MacroMidiInlet, mirrored.
    // Internal-only: the end of one mixer channel — gain, balance pan, mute, and a solo flag the
    // engine counts (docs/mixer/mixer.md#node-types). Created by the channel-creation flows, never offered by
    // the library or the replace menu, never authorable by a model (kNonAuthorableModuleTypes).
    ChannelStrip,
    // Internal-only: the mix bus every strip feeds (docs/mixer/mixer.md#node-types); excluded as ChannelStrip is.
    Master,
    MidiCc,        // Turns one MIDI controller (mod wheel, expression, ...) into a CV.
    DrumSequencer, // Eight drum patterns played into a kit; never authorable by a model.
    // Internal-only: the hidden node behind a macro's snapshot map (docs/modules/snapshots.md). Never on the canvas,
    // in the library or the replace menu, never authorable by a model (kNonAuthorableModuleTypes).
    MacroSnapshots
};

// True for a MIDI-DRIVEN INSTRUMENT type — the shared predicate behind MainComponent's add-track
// auto-wire target set and the MIDI-destination picker's enumeration. Deliberately excludes MIDI
// *sources* (Track In, External MIDI, MIDI Keyboard): those generate notes, they don't consume
// them, so neither flow should ever offer wiring one into another.
//
// The AI auto-wire (AIStateMapperMidiWiring.cpp) calls this too, adding the ADSR and LFO modulators by name.
inline bool isMidiInstrumentType(ModuleType type) noexcept {
    switch (type) {
    case ModuleType::PolyMidi:
    case ModuleType::Oscillator:
    case ModuleType::Wavetable:
    case ModuleType::Sampler:
    case ModuleType::DrumKit:
    case ModuleType::Pluck:
    case ModuleType::Mallet:
    case ModuleType::Sequencer:
    case ModuleType::PolySequencer:
        return true;
    default:
        return false;
    }
}

class ModuleBase : public juce::AudioProcessor {
public:
    // -------------------------------------------------------------------------
    // Stereo audio declaration — how a module gets the Dual I/O toggle.
    //
    // INHERITED, NOT REGISTERED. There is no `addDualIOParameter()` to remember: the base
    // constructor decides from the module's channel shape and adds the parameter itself. It used to
    // be a per-module opt-in call, and the Ring Modulator shipped a stereo output pair without it —
    // no header toggle, no Preferences row, no failing test. The only per-module decision left is
    // the *exception*, and every exception is documented — see the enumerators below and the
    // `StereoDeclaration` suite in Tests/Modules/StereoVoiceModule/StereoVoiceModuleDeclarationTests.cpp, which sweeps
    // the whole factory against this rule plus its two exception tables.
    // -------------------------------------------------------------------------
    enum class StereoAudio {
        /** Default. The base infers it from the channel shape: **>= 2 inputs and EXACTLY 2 outputs**
            means raw ch0/ch1 are the module's stereo output pair (the FX shape — audio on ch0/ch1,
            any further inputs are CV). Such a module gets the Dual I/O toggle, defaulting to
            COLLAPSED (one "Audio" jack owning both legs), plus the collapsing output-jack behaviour
            from `mapStereoPairOutput` for free. A module whose shape does NOT match gets nothing —
            that is how every CV module, every source and every wide/poly module stays untouched. */
        Auto,
        /** The module has a second audio leg the shape test cannot see — its right leg is on its own
            `kRightBase` block (Oscillator, Wavetable, Filter, VCA) or it pairs ch0/ch1 alongside
            further outputs (Sampler). It gets the toggle defaulting to SPLIT, and owns its own jack
            maps. If a future module ever needs "declared, but collapsed by default", add a fourth
            enumerator rather than flipping this one — five saved-patch defaults depend on it. */
        Declared,
        /** Documented opt-out: the channel shape matches but there is no stereo pair to split. */
        None,
    };

    /** The shape test behind `StereoAudio::Auto`, exposed so tests can sweep the factory with the
        same rule the constructor applies rather than a copy of it. */
    static constexpr bool hasStereoOutputPairShape(int numInputs, int numOutputs) {
        return numInputs >= 2 && numOutputs == 2;
    }

    ModuleBase(const juce::String& name, int numInputs, int numOutputs, StereoAudio stereo = StereoAudio::Auto);
    /** For a type in synth::snapshotChannelsFor: `numInputs` is what it has without the Snap channels. */
    ModuleBase(const juce::String& name, int numInputs, int numOutputs, synth::WithSnapshots);

    void addMuteParameter() {
        if (!mutedParam)
            addParameter(mutedParam = new juce::AudioParameterBool("muted", "Muted", false));
    }

    /** The input channel a bypassed module leaves on output channel `outputChannel`, or -1 for none. Default:
        the same index when the module's first input is audio; override when bypass routes differently. */
    virtual int bypassDryChannel(int outputChannel) const;

    /** False in a module whose bypassed output is not its input left in place (Master): its bypass stays a hard switch.
     */
    virtual bool bypassPassesInputThrough() const { return true; }

    /** A raw output channel that carries a copy of an audio leg but is not an audio jack (VCA's legacy ch1), or
        -1. The output stage fades it with the legs so the copy does not switch on and off by itself. */
    virtual int duplicateOutputChannel() const { return -1; }

    /** Opt-in `mix` (0..1, default 1) and `pan` (-1..1, default 0) applied after processModuleBlock; add last.
        `cvChannel`: the raw input channel that modulates it, appended after the module's others, or -1 for none. */
    void addMixParameter(int cvChannel = -1) { outputStage_.addMix(*this, cvChannel); }
    void addPanParameter(int cvChannel = -1) { outputStage_.addPan(*this, cvChannel); }

    bool hasDualIOParameter() const { return dualIOParam != nullptr; }
    bool isDualIO() const { return dualIOParam != nullptr && dualIOParam->get(); }

    /** Visible input jacks when raw 0/1 are a stereo pair followed by `numCvInputs` ModCV jacks. */
    int stereoVisibleInputCount(int numCvInputs) const { return (isDualIO() ? 2 : 1) + numCvInputs; }
    int stereoVisibleOutputCount() const { return isDualIO() ? 2 : 1; }

    juce::String stereoInputLabel(int visibleJack, int numCvInputs, const juce::String* cvLabels) const {
        if (isDualIO()) {
            if (visibleJack == 0)
                return "Left";
            if (visibleJack == 1)
                return "Right";
            const int cv = visibleJack - 2;
            if (cv >= 0 && cv < numCvInputs)
                return cvLabels[cv];
        } else {
            if (visibleJack == 0)
                return "Audio";
            const int cv = visibleJack - 1;
            if (cv >= 0 && cv < numCvInputs)
                return cvLabels[cv];
        }
        return "In " + juce::String(visibleJack);
    }

    juce::String stereoOutputLabel(int visibleJack) const {
        if (isDualIO())
            return visibleJack == 0 ? "Left" : "Right";
        return "Audio";
    }

    // -------------------------------------------------------------------------
    // Split-block stereo (Audio R on a dedicated kRightBase block)
    //
    // The helpers above assume the stereo pair is raw ch0/ch1, which is true for the FX. The voice
    // modules cannot use that: their ch1 is a CV input (Waveform / Position / Cutoff / gain), so
    // Audio R lives on its own block above the CV inputs. That block is NOT adjacent to ch0, and a
    // collapsed jack can only fan to ADJACENT raw channels, so "Dual I/O off" on these modules
    // means "show the left leg only" rather than "one jack that feeds both legs".
    // -------------------------------------------------------------------------

    /** Raw channel carrying the right audio leg, or -1 when the module has no second leg.
        Defaults to the FX layout (ch1); split-block modules override it with their kRightBase. */
    virtual int rightAudioLegChannel() const { return hasDualIOParameter() ? 1 : -1; }

    /** First raw input channel of the per-voice Gate fan that restarts a poly voice's phase on a new note
        (an Oscillator or Wavetable), or -1 when the module has none. Poly MIDI's Gate fan feeds it. */
    virtual int polyGateInputChannel() const { return -1; }

    /** True when the right leg sits on its own block rather than on ch1. Callers that want to wire
        or unwire a stereo pair must go through rightAudioLegChannel() rather than assuming ch1. */
    bool hasSplitBlockStereo() const { return rightAudioLegChannel() > 1; }

    // -------------------------------------------------------------------------
    // Right-borrows-Left normalling (docs/modules/fx-modules.md#stereo-io-dual-io-toggle)
    //
    // A Dual I/O module's Right leg borrows Left, sample-exact, while Right is unpatched — the same
    // policy Audio Output gets in AudioEngine::renderNextBlock. Render-time only: this never adds,
    // removes or alters a graph edge, so a collapsed (non-Dual) jack is untouched (it already fans
    // both raw legs from the one cable) and a module with no real stereo AUDIO input pair never opts in.
    // -------------------------------------------------------------------------

    /** True for a module with a genuine stereo AUDIO input pair (Left on raw ch0, Right on
        rightAudioLegChannel()) eligible for render-time normalling while Dual I/O is split and
        only Left is patched. Defaults false: an input pair is always an EXPLICIT declaration
        (mapStereoPairInput's own doc comment above), never inferred from channel shape -- Voice
        Mixer's ch0-7 are eight independent voice inputs, not a stereo pair. Override to true only in a module
        that actually reads its audio input through mapStereoPairInput/mapStereoKeyInput (the FX)
        or an equivalent split-block in-place pair (Filter, VCA). */
    virtual bool hasStereoAudioInputPair() const { return false; }
    /** True when a collapsed module's one jack still owns a Right leg that normalling fills. */
    virtual bool normalsRightWhenJoined() const { return false; }

    /** Copies raw ch0 onto rightAudioLegChannel() (and, for a poly module, each further voice's L
        onto its matching R), sample-exact and in place -- a no-op unless AudioEngine::refreshNormalling
        last found this module Dual I/O, with a genuine stereo input pair (hasStereoAudioInputPair()),
        Left patched and Right not. Call at the very TOP of processBlock, before the bypass/mute
        branches (Source/CLAUDE.md's bypass/mute contract), so both branches see a filled Right leg
        exactly as if the user had cabled it: the bypass branch passes the borrowed signal through
        dry, same as any other patched Right, and mute clears it like anything else. `voiceSpan`
        defaults to 1 (every FX); a poly voice module (Filter, VCA) passes its own active voice
        count so voice v's Right (rightAudioLegChannel() + v) borrows voice v's Left (raw v), not
        only voice 0's. */
    void applyLeftRightNormalling(juce::AudioBuffer<float>& buffer, int voiceSpan = 1) const noexcept {
        if (!normalLeftToRight_.load(std::memory_order_relaxed))
            return;
        const int right = rightAudioLegChannel();
        if (right <= 0)
            return;
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();
        for (int v = 0; v < voiceSpan; ++v) {
            const int src = v;
            const int dst = right + v;
            if (src >= numChannels || dst >= numChannels)
                break;
            buffer.copyFrom(dst, 0, buffer, src, 0, numSamples);
        }
    }

    /** MESSAGE THREAD write (AudioEngine::refreshNormalling, the same scan that recounts the mixer
        solo gate); audio-thread read once per block via applyLeftRightNormalling(). */
    void setNormalLeftToRight(bool normal) noexcept { normalLeftToRight_.store(normal, std::memory_order_relaxed); }
    bool isNormalLeftToRight() const noexcept { return normalLeftToRight_.load(std::memory_order_relaxed); }

    // -------------------------------------------------------------------------
    // Stereo down-mix into a mono input (docs/architecture/audio-engine.md#stereo-down-mix-fro326)
    //
    // The graph sums every edge into a raw input channel at unity, so a stereo pair (a source's
    // Left AND Right legs) cabled into one mono jack plays L+R -- up to +6 dB. The standard
    // down-mix (Web Audio, Ableton Utility) is the average, 0.5 * (L + R). AudioEngine::refreshNormalling
    // marks each raw input channel whose feeds are ALL complete L/R pairs; processBlock halves
    // those channels before the module sees them. A channel with any unpaired feed is a mix the
    // user built by hand and stays at unity. Render-time only, never an edge (like normalling).
    // -------------------------------------------------------------------------

    /** The down-mix gain: -6 dB, i.e. the average of Left and Right. */
    static constexpr float kStereoDownMixGain = 0.5f;
    /** Raw input channels past this cannot be marked (the mask is one 64-bit word). */
    static constexpr int kMaxDownMixChannels = 64;

    /** MESSAGE THREAD write (AudioEngine::refreshNormalling); bit c set = raw input c is fed only
        by complete stereo pairs. Audio-thread read once per block in processBlock. */
    void setInputDownMixMask(std::uint64_t mask) noexcept { inputDownMixMask_.store(mask, std::memory_order_relaxed); }
    std::uint64_t getInputDownMixMask() const noexcept { return inputDownMixMask_.load(std::memory_order_relaxed); }

    /** Scales every marked raw input channel by kStereoDownMixGain, in place. A no-op (one relaxed
        load) while nothing is marked. */
    void applyInputDownMix(juce::AudioBuffer<float>& buffer) const noexcept {
        const auto mask = inputDownMixMask_.load(std::memory_order_relaxed);
        if (mask == 0)
            return;
        const int channels = std::min({buffer.getNumChannels(), getTotalNumInputChannels(), kMaxDownMixChannels});
        for (int c = 0; c < channels; ++c)
            if ((mask >> c) & 1u)
                buffer.applyGain(c, 0, buffer.getNumSamples(), kStereoDownMixGain);
    }

    /** Visible audio jacks for a split-block module: 2 when dual, 1 when collapsed. */
    int splitAudioJackCount() const { return isDualIO() ? 2 : 1; }

    juce::String splitAudioLabel(int visibleJack) const {
        if (!isDualIO())
            return "Audio";
        return visibleJack == 1 ? "Audio R" : "Audio L";
    }

    // -------------------------------------------------------------------------
    // Reserved jack counts
    //
    // How many jacks a side would show in the DUAL state. A collapsed module gains exactly one
    // audio jack per side that already carries audio, which is why this asks the channel map rather
    // than hard-coding per module: an Oscillator's inputs are all CV and gain nothing, while a
    // Filter gains one on each side.
    //
    // NOT currently used for layout. Reserving this much gutter would make flipping Dual I/O
    // height-neutral (nice when the Preferences default re-lays every module at once), but it also
    // makes every collapsed card a jack row TALLER than it is today — all twelve FX default to
    // collapsed, so they would each grow 20px of blank gutter and the factory preset rows would
    // need rebaking again. Left available for a follow-up that wants to make that trade.
    // -------------------------------------------------------------------------
    int getReservedInputPortCount() const {
        int count = getVisibleInputPortCount();
        if (hasDualIOParameter() && !isDualIO() && mapInputChannel(0).role == PortRole::Audio)
            ++count;
        return count;
    }

    int getReservedOutputPortCount() const {
        int count = getVisibleOutputPortCount();
        if (hasDualIOParameter() && !isDualIO() && mapOutputChannel(0).role == PortRole::Audio)
            ++count;
        return count;
    }

    /** Balance pan law shared by every stereo-capable module: centre leaves BOTH legs at unity,
        and panning attenuates only the leg you move away from. -1 is hard left, +1 hard right.

        Deliberately not equal-power. An equal-power centre sits at 1/sqrt(2), which would quieten
        every existing mono patch by 3 dB the moment a module grows a second output jack — Audio L
        has to keep carrying exactly what it carried while the module was mono. */
    static void panGains(float pan, float& gainL, float& gainR) {
        const float p = juce::jlimit(-1.0f, 1.0f, pan);
        gainL = juce::jlimit(0.0f, 1.0f, 1.0f - p);
        gainR = juce::jlimit(0.0f, 1.0f, 1.0f + p);
    }

    /** Constant-power "-3 dB compensated" pan law -- centre is unity on both legs same as
     *  panGains, but panning away from centre RAISES the far leg (up to +3 dB at a hard pan)
     *  instead of only attenuating the near one, holding perceived loudness constant
     *  (Logic/Ableton's default). Never a drop-in replacement for panGains: it is the
     *  project-selectable law ChannelStripModule applies only to a MONO-shaped strip's own pan and
     *  its sends' pan (see synth::MixerPanLaw) -- every other panGains caller is unaffected. The
     *  jmax(0.0f, ...) guards a hard pan's near-zero leg from going slightly negative on a float
     *  cosine/sine rounding error (see docs/mixer/mixer.md#pan-law). */
    static void panGainsCompensated(float pan, float& gainL, float& gainR) {
        const float p = juce::jlimit(-1.0f, 1.0f, pan);
        const float angle = (p + 1.0f) * juce::MathConstants<float>::halfPi * 0.5f;
        gainL = juce::jmax(0.0f, std::sqrt(2.0f) * std::cos(angle));
        gainR = juce::jmax(0.0f, std::sqrt(2.0f) * std::sin(angle));
    }

    /** Map raw ch0/ch1 (+ trailing CV) onto Dual or collapsed Audio jacks. */
    LogicalPort mapStereoPairInput(int raw, int numCvInputs) const {
        LogicalPort p;
        if (isDualIO()) {
            if (raw == 0 || raw == 1) {
                p.visibleJackIndex = raw;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw >= 2 && raw < 2 + numCvInputs) {
                p.visibleJackIndex = raw;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        } else {
            if (raw == 0) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 2;
                return p;
            }
            if (raw == 1) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = false;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw >= 2 && raw < 2 + numCvInputs) {
                p.visibleJackIndex = raw - 1;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        }
        LogicalPort fallback;
        const int vis = stereoVisibleInputCount(numCvInputs);
        fallback.visibleJackIndex = (vis > 0) ? juce::jlimit(0, vis - 1, raw) : 0;
        fallback.role = PortRole::Other;
        fallback.isPolyGroupHead = false;
        fallback.polyVoiceSpan = 1;
        return fallback;
    }

    LogicalPort mapStereoPairOutput(int raw) const {
        LogicalPort p;
        if (isDualIO()) {
            if (raw == 0 || raw == 1) {
                p.visibleJackIndex = raw;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        } else {
            if (raw == 0) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 2;
                return p;
            }
            if (raw == 1) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = false;
                p.polyVoiceSpan = 1;
                return p;
            }
        }
        LogicalPort fallback;
        const int vis = stereoVisibleOutputCount();
        fallback.visibleJackIndex = (vis > 0) ? juce::jlimit(0, vis - 1, raw) : 0;
        fallback.role = PortRole::Other;
        fallback.isPolyGroupHead = false;
        fallback.polyVoiceSpan = 1;
        return fallback;
    }

    // -------------------------------------------------------------------------
    // Sidechain key pair (Compressor, Gate)
    //
    // Layout: the ch0/ch1 audio pair, `numCvInputs` ModCV jacks, then a Key L / Key R pair APPENDED
    // on raw 2 + numCvInputs and the channel after it, so saved patches keep every earlier channel.
    // The key pair follows the Dual I/O toggle exactly like the audio pair: "Key L"/"Key R" when
    // split, one collapsing "Key" jack (span 2) when not. Its role is PortRole::Sidechain, which the
    // mixer's walks never treat as signal (isSignalPathInputRole).
    // -------------------------------------------------------------------------

    static constexpr int sidechainKeyBase(int numCvInputs) { return 2 + numCvInputs; }
    int stereoKeyVisibleInputCount(int numCvInputs) const {
        return stereoVisibleInputCount(numCvInputs) + (isDualIO() ? 2 : 1);
    }

    juce::String stereoKeyInputLabel(int visibleJack, int numCvInputs, const juce::String* cvLabels) const {
        const int firstKeyJack = stereoVisibleInputCount(numCvInputs);
        if (visibleJack == firstKeyJack)
            return isDualIO() ? "Key L" : "Key";
        if (visibleJack == firstKeyJack + 1 && isDualIO())
            return "Key R";
        return stereoInputLabel(visibleJack, numCvInputs, cvLabels);
    }

    LogicalPort mapStereoKeyInput(int raw, int numCvInputs) const {
        const int keyBase = sidechainKeyBase(numCvInputs);
        if (raw != keyBase && raw != keyBase + 1)
            return mapStereoPairInput(raw, numCvInputs);
        LogicalPort p;
        p.role = PortRole::Sidechain;
        const int firstKeyJack = stereoVisibleInputCount(numCvInputs);
        if (isDualIO()) {
            p.visibleJackIndex = firstKeyJack + (raw - keyBase);
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
        } else {
            p.visibleJackIndex = firstKeyJack;
            p.isPolyGroupHead = raw == keyBase;
            p.polyVoiceSpan = raw == keyBase ? 2 : 1;
        }
        return p;
    }

    /** Which key pair a raw input belongs to (0 = the first), -1 when it is no key input. */
    virtual int sidechainKeyIndexOf(int raw) const { return mapInputChannel(raw).role == PortRole::Sidechain ? 0 : -1; }
    /** Which keys a cable lands on, bit n = key n. Written on the message thread by
        synth::publishSidechainConnections, read once per block by the audio thread. */
    void setSidechainKeyMask(juce::uint32 keys) { sidechainKeys_.store(keys, std::memory_order_relaxed); }
    juce::uint32 getSidechainKeyMask() const { return sidechainKeys_.load(std::memory_order_relaxed); }
    void setSidechainConnected(bool connected) { setSidechainKeyMask(connected ? 1u : 0u); }
    bool isSidechainConnected() const { return getSidechainKeyMask() != 0; }

    // Opt-in output-level stage for modules whose output is audio. Not added in the ctor: scaling a pitch or gate CV
    // output breaks it (detunes, drops a gate under 0.5). Call it AFTER the module's own addParameter() calls, so the
    // new parameter lands last and positional getParameters()[n] lookups keep resolving to the same parameter.
    void addOutputLevelParameter(float defaultValue = 1.0f, int cvChannel = -1) {
        if (outputLevelParam)
            return;
        outputLevelCvChannel_ = cvChannel;
        addParameter(outputLevelParam = new juce::AudioParameterFloat(
                         "outputLevel", "Level", juce::NormalisableRange<float>(0.0f, 1.0f), defaultValue,
                         synth::fractionPercentAttributes()));
        // Safe default if prepareToPlay (and therefore prepareOutputLevel) never runs:
        // snap-to-target, so applyOutputLevel takes its steady-state path at unity
        // instead of ramping up from a default-constructed 0 and silencing the module.
        smoothedOutputLevel.reset(1);
        smoothedOutputLevel.setCurrentAndTargetValue(defaultValue);
    }

    bool hasOutputLevel() const { return outputLevelParam != nullptr; }
    float getOutputLevel() const { return outputLevelParam != nullptr ? outputLevelParam->get() : 1.0f; }

    ~ModuleBase() override;
    std::uint64_t getInstanceSerial() const noexcept { return instanceSerial_; } // unique per instance, never 0
    const juce::String getName() const override { return moduleName; }

    /** The title a card shows when the user set none: getName() (the auto-numbered type name), unless a module whose
     *  shown name differs (a hosted plugin) overrides it. getName() stays the type key. Message thread. */
    virtual juce::String getDefaultTitle() const { return getName(); }

    /** The user's choice; during a click-free transition the render thread (processModuleBlock) sees the state the
        module is still rendering, one transition behind. */
    bool isBypassed() const { return outputStage_.bypassedForRender(bypassedParam->get()); }
    void setBypassed(bool b) { bypassedParam->setValueNotifyingHost(b ? 1.0f : 0.0f); }
    /** Whether this module opted into `addMuteParameter()` (internal-only nodes such as Track In and Track Audio do
     *  not). A caller fanning `setMuted` out over arbitrary modules MUST check this first: `isMuted()` assumes it. */
    bool hasMuteParameter() const { return mutedParam != nullptr; }
    bool isMuted() const { return outputStage_.mutedForRender(mutedParam->get()); }
    void setMuted(bool m) { mutedParam->setValueNotifyingHost(m ? 1.0f : 0.0f); }
    /** Message thread: a scale audition is heard through this module even while muted; see AuditionMonitor. */
    void setAuditionAudible(bool on) noexcept { outputStage_.setAuditionAudible(on); }
    bool isAuditionAudible() const noexcept { return outputStage_.auditionAudible(); }
    void setChainFrozen(bool on) noexcept { outputStage_.setFrozen(on); }
    bool isChainFrozen() const noexcept { return outputStage_.frozen(); }
    void setCableProbe(synth::CableProbe* probe) noexcept { outputStage_.setCableProbe(probe); }
    synth::ListenPoint& listenPoint() noexcept { return outputStage_.listenPoint(); }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override = 0;
    void releaseResources() override {}
    /** Final: every render goes through here so the stereo down-mix (applyInputDownMix) is never forgotten. */
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) final;

    /** The module's own render. Runs after applyInputDownMix(), so a stereo pair summed into one
        input already reads as its average; the bypass/mute contract (Source/CLAUDE.md) and
        applyLeftRightNormalling() start here, exactly as they did at the top of processBlock. */
    virtual void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) = 0;

    /** Render thread, called by processBlock for a block that needs no output stage work (no bypass, mute or fade). A
        module that can prove its full render leaves state unchanged and outputs zeros does that work's bookkeeping
        here and returns true; false (the default) runs processModuleBlock. Rule: Modules/CLAUDE.md. */
    virtual bool renderSilentBlock(juce::AudioBuffer<float>&) noexcept { return false; }
    /** Render thread: every sample of `numChannels` channels from `firstChannel` is 0 (a missing one is). */
    static bool channelsSilent(const juce::AudioBuffer<float>& buffer, int firstChannel, int numChannels) noexcept;
    /** Render thread: sets the Level target like applyOutputLevelSplit does, true when it will not ramp this block. */
    bool outputLevelSettled() noexcept;

    /** Render thread: while a fade runs, a view fed from the output pushes in afterOutputFade(), not in the render. */
    bool outputFadeRunning() const noexcept { return outputStage_.fadeRunning(); }
    virtual void afterOutputFade(const juce::AudioBuffer<float>&, int /*numSamples*/) {}

    /** Message thread. Where other modules post notes for this one (made on first use); drained before each block. */
    synth::NoteInbox& noteInbox();
    bool hasNoteInbox() const noexcept { return noteInbox_.load(std::memory_order_acquire) != nullptr; }
    /** Message thread. Each block's outgoing notes are also copied into `lane`, which must outlive this; null stops. */
    void setMidiOutLane(synth::CanvasMidiLane* lane) noexcept { midiOutLane_.store(lane, std::memory_order_release); }
    /** A downstream render thread: the next block runs the wet branch or the settled mute, with no fade or Mix/Pan. */
    bool rendersWetOnly() const noexcept;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; } // To be implemented later

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Boilerplate
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int index) override { juce::ignoreUnused(index); }
    const juce::String getProgramName(int index) override {
        juce::ignoreUnused(index);
        return {};
    }
    void changeProgramName(int index, const juce::String& newName) override { juce::ignoreUnused(index, newName); }
    /** Choice count `paramId` had when state blobs without a saved choice name were written; override when
     *  choices were appended, so an old normalised value still decodes. Default: the current count. */
    virtual int legacyChoiceCount(const juce::String& paramId) const {
        for (auto* param : getParameters())
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(param); c != nullptr && c->paramID == paramId)
                return c->choices.size();
        return 0;
    }
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void setModuleName(const juce::String& name) { moduleName = name; }

    // -- Node identity, readable from the audio thread ---------------------------------------
    //
    // The graph node's "uuid" property is the app's long-lived node identity (see
    // AIStateMapper::graphToJSON): timeline track bindings and automation lanes key on it. It
    // lives in a juce::NamedValueSet of juce::Strings, neither of which the audio thread may
    // touch, so it is MIRRORED here into a fixed char buffer the moment it is assigned. A module
    // that has to recognise itself in an audio-thread data structure (Track In matching a
    // TimelineSnapshot::TrackInfo::bindingUuid) strcmps against getNodeUuid().
    //
    // Writers: the places AIStateMapper writes node->properties["uuid"] — adoptUuidIfTrusted
    // (trusted apply), applySnapshotPreservingNodes, and AIStateMapper::ensureNodeUuid's lazy
    // generation (graphToJSON, and SnippetManager::insertSnippet's macro-membership
    // resolution — a freshly pasted node has none until this runs). Each mirrors into the
    // processor immediately after setting the property, so the two never diverge.
    //
    // INVARIANT the lock-free read relies on: the uuid only ever transitions EMPTY -> value, and
    // only while the node is not yet audio-visible (graphToJSON/adopt run on a node the caller
    // just created, or with the graph callback lock held). It is never rewritten to a different
    // value and never cleared, so an audio-thread reader either sees "" (and does nothing) or the
    // final value — there is no torn intermediate. The release/acquire pair on nodeUuidSet_ is
    // what publishes the buffer's bytes alongside the flag.
    void setNodeUuid(const juce::String& uuid) {
        const auto* utf8 = uuid.toRawUTF8();
        const auto length = std::strlen(utf8);
        const auto copied = std::min<std::size_t>(length, sizeof(nodeUuid_) - 1);
        std::memcpy(nodeUuid_, utf8, copied);
        std::memset(nodeUuid_ + copied, 0, sizeof(nodeUuid_) - copied);
        nodeUuidSet_.store(true, std::memory_order_release);
    }

    // Audio-safe: no allocation, no juce::String, never null. Returns "" until a uuid is assigned.
    const char* getNodeUuid() const noexcept { return nodeUuidSet_.load(std::memory_order_acquire) ? nodeUuid_ : ""; }

    virtual std::vector<ModulationTarget> getModulationTargets() const { return {}; }

    /** The raw CV channel that modulates parameter `paramId`, or -1 when no jack drives it. */
    int modulationChannelForParam(const juce::String& paramId) const;

    /** The knob of a modulation target (by `paramId`, else display name), or null for a bare CV jack. */
    const juce::RangedAudioParameter* parameterForModTarget(const ModulationTarget& target) const;

    /** The CV on `param`'s modulation input that moves it from `base` to `value`, both in the parameter's units. */
    virtual float cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const;

    /** Per-block read of a parameter-CV jack: the block's first sample, or 0 when the graph handed
        this module fewer channels than `channel` (nothing patched into a jack reads as silence). */
    static float blockCV(const juce::AudioBuffer<float>& buffer, int channel) {
        return (channel >= 0 && channel < buffer.getNumChannels() && buffer.getNumSamples() > 0)
                   ? buffer.getReadPointer(channel)[0]
                   : 0.0f;
    }

    /** `base` moved by `cv` in `param`'s own normalised range and clamped to it: +1.0 sweeps the
        knob from wherever it sits to its maximum, -1.0 to its minimum. This is the convention the
        card's modulation ring draws (base + CV in normalised units), so a jack modulated this way
        rings exactly as far as it moves. See docs/modules/modulation.md#cv-in-normalised-units. */
    static float modulateNormalised(const juce::RangedAudioParameter& param, float base, float cv) {
        if (cv == 0.0f)
            return base;
        const auto& range = param.getNormalisableRange();
        return range.convertFrom0to1(juce::jlimit(0.0f, 1.0f, range.convertTo0to1(base) + cv));
    }
    virtual juce::String getInputPortLabel(int channelIndex) const { return "In " + juce::String(channelIndex); }
    virtual int getVisibleInputPortCount() const { return getTotalNumInputChannels(); }
    virtual ModulationCategory getModulationCategory() const { return ModulationCategory::Other; }

    /** Whether this module's modulation output swings both sides of centre (bipolar, e.g. an LFO)
     *  or only rises from a rest value (unipolar, e.g. an envelope). Drives the reachable-range
     *  band drawn under a modulation ring (docs/modules/modulation.md#modulation-rings-on-knobs) --
     *  never consulted for anything audio-thread-side. Default true (most sources are bipolar). */
    virtual bool isModSourceBipolar() const { return true; }
    virtual ModuleType getModuleType() const = 0;

    /** True when raw ch0/ch1 are this module's whole output bus AND it carries the Dual I/O toggle —
        i.e. the shape `StereoAudio::Auto` matched. The three output-side defaults below then follow
        the toggle on their own, so a module of that shape needs no jack-layout code at all: it gets
        one "Audio" jack owning both legs when collapsed and Left/Right when split.

        Deliberately output-side ONLY. Whether ch0/ch1 are an *input* pair is not inferable from the
        shape — Voice Mixer's ch0-7 are eight voice inputs and the Ring Modulator's ch0/ch1 are
        Carrier and Modulator, two unrelated mono jacks — so an input pair stays an explicit
        declaration through `mapStereoPairInput` / `stereoInputLabel` / `stereoVisibleInputCount`. */
    bool hasCollapsibleOutputPair() const { return dualIOParam != nullptr && getTotalNumOutputChannels() == 2; }

    virtual juce::String getOutputPortLabel(int channelIndex) const {
        return hasCollapsibleOutputPair() ? stereoOutputLabel(channelIndex) : "Out " + juce::String(channelIndex);
    }
    virtual int getVisibleOutputPortCount() const {
        return hasCollapsibleOutputPair() ? stereoVisibleOutputCount() : getTotalNumOutputChannels();
    }

    virtual LogicalPort mapInputChannel(int rawChannel) const {
        LogicalPort p;
        int vis = getVisibleInputPortCount();
        p.visibleJackIndex = (vis > 0) ? juce::jlimit(0, vis - 1, rawChannel) : 0;
        p.role = PortRole::Other;
        p.isPolyGroupHead = (rawChannel < vis);
        p.polyVoiceSpan = 1;
        return p;
    }

    virtual LogicalPort mapOutputChannel(int rawChannel) const {
        if (hasCollapsibleOutputPair())
            return mapStereoPairOutput(rawChannel);

        LogicalPort p;
        int vis = getVisibleOutputPortCount();
        p.visibleJackIndex = (vis > 0) ? juce::jlimit(0, vis - 1, rawChannel) : 0;
        p.role = PortRole::Other;
        p.isPolyGroupHead = (rawChannel < vis);
        p.polyVoiceSpan = 1;
        return p;
    }

    /** One poly-group head reachable from a visible jack: the raw channel a wire anchored to that
     *  jack should start at, what the channel carries, and how many consecutive raw channels the
     *  fan spans (1 = mono). */
    struct JackTarget {
        int rawHeadChannel = 0;
        PortRole role = PortRole::Other;
        int voiceSpan = 1;
        int rawStride = 1; // voice v of the fan sits on rawHeadChannel + v * rawStride
    };

    /** Inverse of mapInput/OutputChannel: every poly-group head that anchors to visibleJackIndex.
     *  Normally one entry.  Poly MIDI's single "Poly Out" jack fronts two fans (Pitch at raw 0 and
     *  Gate at raw 8), so it returns both and the caller disambiguates by role.
     *  Never returns empty — an unmapped jack falls back to the raw==jack identity the editor
     *  assumed before the logical-port API existed, so unmapped modules keep their old wiring. */
    std::vector<JackTarget> getJackTargets(int visibleJackIndex, bool isInput) const;

    // Decouples display-advertising from JSON auto-promotion (used by AIStateMapper in a LATER increment; defined now).
    // Default: a channel is auto-promotable iff it is one of this module's getModulationTargets() channelIndex values.
    virtual bool isAutoPromotableModTarget(int dstChannel) const {
        for (const auto& t : getModulationTargets())
            if (t.channelIndex == dstChannel)
                return true;
        return false;
    }

    /** True for an input channel kept free for a cable a later version adds (the Drum Kit's pad slots): it is no
        signal input and no target yet. */
    virtual bool isReservedInputChannel(int rawChannel) const { return isHiddenSnapChannel(rawChannel); }

    // Non-parameter state that must survive a graph rebuild (undo/redo, preset save/load), e.g. the
    // Sampler's loaded file path. AIStateMapper::graphToJSON writes whatever this returns as the
    // node's "state" property and applyJSONToGraph feeds it back through setExtraState().
    //
    // Restored ONLY on the trusted path (our own snapshots and presets). Untrusted model output must
    // never reach setExtraState — a module is free to interpret this as a filename, and letting a
    // remote model pick that filename would turn a patch suggestion into an arbitrary file read.
    // Return a void var when there is nothing to persist, so untouched modules add no JSON noise.
    virtual juce::var getExtraState() const { return {}; }
    /** Waits for sound still being made on another thread and puts it in place: synth::finishBackgroundWork(). */
    virtual void finishBackgroundWork() {}
    virtual void setExtraState(const juce::var& state) { juce::ignoreUnused(state); }
    // The one exception, opt-in per module: a "state" from untrusted model output reaches this
    // instead of setExtraState. Override it only when the state is pure data (no file, path or
    // other resource name) and parsing it clamps every value, e.g. the LFO's drawn Custom curve.
    virtual void setUntrustedExtraState(const juce::var& state) { juce::ignoreUnused(state); }
    // Called after AIStateMapper::applyParamsToProcessor (trusted or not) with the node's whole "params", so a module
    // that dropped parameters reads the old keys. Clamp every value; with no old keys, change nothing.
    virtual void adoptLegacyParams(const juce::NamedValueSet& params) { juce::ignoreUnused(params); }
    // Called on a module created from a stored node (a project, preset, snapshot or generated patch), after its
    // params are applied; `storedParams` is empty when the node has none. A module whose default moved puts the
    // old default back for a key a trusted node never recorded; a model-authored node (`trusted` false) keeps
    // the current defaults. Not called for a module that already exists or for a freshly dropped one.
    virtual void applyStoredParamDefaults(const juce::NamedValueSet&, bool trusted) { juce::ignoreUnused(trusted); }
    // Whether `id` is a parameter this module no longer has but adoptLegacyParams still reads, so the patch
    // validator lets it through instead of rejecting it as an unknown key.
    virtual bool isLegacyParamId(const juce::String& id) const {
        juce::ignoreUnused(id);
        return false;
    }
    // False for a parameter it keeps (saved, loaded, played) but no surface may offer yet: card, automation, AI, diff.
    // A pitch key's custom note mask is one: only the key picker writes it.
    virtual bool isParameterExposed(const juce::String& id) const {
        return (hasSnapshots() || !isSnapParam(id)) && (pitchKey_ == nullptr || id != "scaleNotes");
    }

    // -- Snapshots (docs/modules/snapshots.md): null for a type that did not opt in ------------------------------
    synth::ModuleSnapshots* getSnapshots() noexcept { return snapshots_.get(); }
    const synth::ModuleSnapshots* getSnapshots() const noexcept { return snapshots_.get(); }
    bool hasSnapshots() const noexcept;
    /** One of this module's own Snap parameters. */
    bool isSnapParam(const juce::String& id) const;
    /** A Snap channel (or the Pitch input that comes with them) while the module has no snapshots: nothing may be
        cabled to it. */
    bool isHiddenSnapChannel(int rawChannel) const noexcept;

    /** The Song key switch of a module whose pitch has one, else null. docs/modules/pitch-in-key.md. */
    synth::PitchKeySwitch* getPitchKey() const noexcept { return pitchKey_.get(); }
    // True while a switch on the module keeps the parameter from doing anything: a list that adds automation skips it.
    virtual bool isParameterIdle(const juce::String&) const { return false; }

    // Which optional panels this module's card has open (scope / response / spectrum). Message thread
    // only; never read by audio. Saved as the node's "cardView" key and, like "state", restored on the
    // trusted path only -- see CardViewState.h.
    const synth::CardViewState& getCardViewState() const noexcept { return cardViewState_; }
    void setCardViewState(const synth::CardViewState& state) noexcept { cardViewState_ = state; }

    VisualBuffer* getVisualBuffer() { return visualBuffer.get(); }
    void enableVisualBuffer(bool enable) {
        if (enable && !visualBuffer)
            visualBuffer = std::make_unique<VisualBuffer>();
        else if (!enable)
            visualBuffer = nullptr;
    }

protected:
    /** Clears the output channels only: an input above them may be a buffer another module still reads. */
    void clearOutputs(juce::AudioBuffer<float>& buffer) const noexcept;
    void clearOutputsFrom(int first, juce::AudioBuffer<float>& buffer) const noexcept;
    /** The last step of an opted-in module's constructor: adds Snap X/Y/Z and 3D after every other parameter. */
    void addSnapshotParameters();
    /** The first line of an opted-in module's prepareToPlay, before it reads any parameter. */
    void prepareSnapshots(double sampleRate);

    // -- Reading a knob for one voice, audio thread (ModuleBaseSnapshots.cpp) --
    /** False: every voice plays the live parameters, so the module takes its usual path. */
    bool knobsArePerVoice() const noexcept { return knobVoices_ != nullptr; }
    /** Whose values knob() gives from here on; -1, as every block starts, for the live parameters. */
    void selectKnobVoice(int voice) noexcept { knobVoice_ = voice; }
    /** The parameter's value in its own range (a choice: its index). */
    float knob(const juce::AudioParameterFloat& p) const noexcept;
    int knob(const juce::AudioParameterInt& p) const noexcept;
    int knob(const juce::AudioParameterChoice& p) const noexcept;
    bool knob(const juce::AudioParameterBool& p) const noexcept;
    // Each port override of an opted-in module asks these first; `firstJack` is its own visible input count.
    int snapJackCount() const noexcept;
    std::optional<LogicalPort> snapInputPort(int raw, int firstJack) const;
    std::optional<juce::String> snapInputLabel(int visibleJack, int firstJack) const;
    std::vector<ModulationTarget> withSnapTargets(std::vector<ModulationTarget> targets) const;

    /** Constructor only, after the module's own parameters: a Song key switch (PitchKeySwitch) for `pitchParamId`. */
    void addPitchKey(const char* pitchParamId, float semitonesPerCv);
    /** After a load: what a state stored without the switch means (PitchKeySwitch::restoreMissing). */
    void restorePitchKey(const std::function<bool(const char* id)>& stored);

    /** Call from prepareToPlay() when the module uses addOutputLevelParameter(); also prepares the output stage. */
    void prepareOutputLevel(double sampleRate);

    /** Call from prepareToPlay() in a module without an output level so the bypass crossfade has room for
        every block and leg; without it a block past 1024 samples hard-switches. */
    void prepareOutputStage(double sampleRate, int samplesPerBlock = 0);

    /** Scales the first numAudioChannels channels by the smoothed output level. Call at the END of the
        normal path only: never on the bypass branch (dry stays untouched) nor on mute. */
    void applyOutputLevel(juce::AudioBuffer<float>& buffer, int numAudioChannels);

    /** applyOutputLevel for the split-block layouts: [0, span) and [rightBase, rightBase + span) share one ramp. */
    void applyOutputLevelSplit(juce::AudioBuffer<float>& buffer, int span, int rightBase);

    juce::AudioParameterBool* bypassedParam = nullptr;
    juce::AudioParameterBool* mutedParam = nullptr;
    juce::AudioParameterBool* dualIOParam = nullptr;
    juce::AudioParameterFloat* outputLevelParam = nullptr;

private:
    void playSnapshots(const juce::AudioBuffer<float>& buffer) noexcept;
    void renderThroughOutputStage(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);
    void buildOutputLegs(synth::OutputLegs& legs, int bufferChannels) const;
    void latchOutputStageCv(const juce::AudioBuffer<float>& buffer) noexcept;
    float outputLevelTarget() const noexcept;

    synth::ModuleOutputStage outputStage_;
    juce::String moduleName;
    inline static std::atomic<std::uint64_t> serialCounter_{1};
    const std::uint64_t instanceSerial_ = serialCounter_++;
    // 64 bytes incl. NUL = TimelineSnapshot::kMaxStringBytes, so strcmp vs a bindingUuid compares equal truncations.
    char nodeUuid_[64] = {};
    std::atomic<bool> nodeUuidSet_{false};
    std::atomic<juce::uint32> sidechainKeys_{0};
    // Right-borrows-Left normalling. Message-thread write via setNormalLeftToRight;
    // audio-thread read once per block via applyLeftRightNormalling().
    std::atomic<bool> normalLeftToRight_{false};
    std::atomic<std::uint64_t> inputDownMixMask_{0}; // See setInputDownMixMask().
    std::unique_ptr<VisualBuffer> visualBuffer;
    std::unique_ptr<synth::PitchKeySwitch, synth::PitchKeySwitchDelete> pitchKey_;
    synth::NoteInbox::Ptr noteInboxOwner_;
    std::atomic<synth::NoteInbox*> noteInbox_{nullptr};
    std::atomic<synth::CanvasMidiLane*> midiOutLane_{nullptr};
    synth::CardViewState cardViewState_;
    std::unique_ptr<synth::ModuleSnapshots> snapshots_;
    const synth::SnapshotVoices* knobVoices_ = nullptr; // audio thread, as the next; null: no knob is per voice
    int knobVoice_ = -1;
    std::optional<float> ownKnob(const juce::AudioProcessorParameter& p) const noexcept;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedOutputLevel;
    int outputLevelCvChannel_ = -1;
    float outputLevelCv_ = 0.0f; // this block's Level CV, render thread only

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModuleBase)
};

// Look a parameter up by paramID instead of by position. Parameter order is not part of
// a module's contract — adding one (e.g. addOutputLevelParameter) silently repoints any
// getParameters()[n] index. Returns nullptr when the processor has no such parameter.
inline juce::RangedAudioParameter* findParameterByID(juce::AudioProcessor* processor, const juce::String& paramID) {
    if (processor == nullptr)
        return nullptr;
    for (auto* param : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
            if (ranged->paramID == paramID)
                return ranged;
    return nullptr;
}
