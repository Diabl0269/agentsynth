// ModuleSnapshots.h -- a module's stored settings ("snapshots") on a small map, and the ring that blends between them.
// See docs/modules/snapshots.md. Message thread only, except blend().
#pragma once

#include "SnapshotBlend.h"
#include "SnapshotIdValues.h"
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

enum class ModuleType;

namespace synth {

class HostedSnapshots; // HostedSnapshots.h
class MacroSnapshots;  // MacroSnapshots.h
class MacroRing;
struct MorphNoteDot; // Modules/Shapes/MorphNoteDots.h

inline constexpr int kSnapAxes = 3;
inline constexpr const char* kSnapParamIds[kSnapAxes] = {"snapX", "snapY", "snapZ"};
inline constexpr const char* kSnap3DParamId = "snap3D";
inline constexpr const char* kSnapshotsNodeKey = "snapshots"; // in a node's JSON

/** The input channels Snap X, Y and Z have on a module type; empty for a type without snapshots. */
std::optional<std::array<int, kSnapAxes>> snapshotChannelsFor(ModuleType type);

/** Where a type's voices show their notes; empty for a type whose snapshots move all its voices together. */
std::optional<SnapshotVoicePorts> snapshotVoicePortsFor(ModuleType type);
/** Whether the notes of a `type` need its Pitch input for `mode`: By hand and By pitch pick by the note, and a module
    with neither a Gate nor an audio input (Noise) hears of a note only through its pitch. */
bool snapshotNotesNeedPitch(ModuleType type, const MorphPerNote& perNote);

/** True for snapX, snapY, snapZ and snap3D. */
bool isSnapParamId(const juce::String& paramId);

/** What a macro's snapshot holds of one member. */
struct MemberValues {
    SnapshotIdValues values; // normalised, by parameter id
    SnapshotIdValues plugin; // of a hosted plugin's parameters, as ModuleSnapshot::plugin
    bool operator==(const MemberValues&) const = default;
};

struct ModuleSnapshot {
    juce::String name;
    int colourIndex = -1;                                    // palette slot; -1 is given the first free one
    std::array<float, kSnapAxes> position{0.5f, 0.5f, 0.5f}; // each 0..1
    std::vector<float> values;                               // normalised, in ModuleSnapshots::params() order
    std::optional<juce::uint32> colour;                      // the ARGB the user picked; empty wears the slot's
    SnapshotIdValues plugin; // of a hosted plugin's parameters, by id: those that differ between the snapshots
    std::map<juce::String, MemberValues> members; // of a macro's snapshot: by the member's node uuid
    int id = 0; // names it in this session while others come and go; 0 is given a free one. Not saved, not compared

    bool operator==(const ModuleSnapshot& o) const {
        return name == o.name && colour == o.colour && colourIndex == o.colourIndex && position == o.position &&
               values == o.values && plugin == o.plugin && members == o.members;
    }
};

class ModuleSnapshots : private juce::AudioProcessorParameter::Listener {
public:
    /** `controls` are the module's own Snap parameters; every other parameter is stored unless it never blends. */
    ModuleSnapshots(juce::AudioProcessor& module, const SnapshotBlend::Controls& controls,
                    const std::array<int, kSnapAxes>& channels, const std::optional<SnapshotVoicePorts>& voices = {});
    ~ModuleSnapshots() override;

    // -- the list --------------------------------------------------------------------------------------------
    /** The parameters a snapshot stores. */
    const std::vector<juce::RangedAudioParameter*>& params() const noexcept { return params_; }
    const std::vector<ModuleSnapshot>& list() const noexcept { return list_; }
    /** Any thread. */
    bool isEmpty() const noexcept { return count_.load(std::memory_order_relaxed) == 0; }
    /** True with two snapshots or more: only then do they drive the parameters. A single one is a stored setting the
        knobs are free to leave, so that a second can be made from it. Any thread. */
    bool isBlending() const noexcept { return count_.load(std::memory_order_relaxed) >= 2; }
    /** Sanitised and published. An empty list also forgets the kept-out ids and the notes' settings and centres the
        ring; from an edit, clear with removeAllSnapshots (SnapshotRemoval.h), which takes the cables and lanes on the
        Snap controls along. */
    void setList(std::vector<ModuleSnapshot> list);
    /** The module as it is now (a held knob at its held value), at the ring's place; not added to the list. */
    ModuleSnapshot capture(const juce::String& name) const;
    /** Rises on every change of the list, the kept-out ids or the notes' settings. */
    int generation() const noexcept { return generation_; }

    /** The snapshot a knob edit goes to; -1 sends it to the nearest one. Follows its snapshot when the list changes.
        Not saved. */
    int selected() const noexcept { return selected_; }
    void setSelected(int index) noexcept;
    /** The snapshot a knob edit goes to now: the selected one, else the nearest to the resting ring; -1 while they do
        not blend (a knob is then just a knob). */
    int editTarget() const noexcept;

    /** The half that knows a hosted plugin's parameters; null for every other module. Their ids and values are not in
        params() and ModuleSnapshot::values. */
    HostedSnapshots* hosted() noexcept { return hosted_.get(); }
    const HostedSnapshots* hosted() const noexcept { return hosted_.get(); }

    /** The half that knows a macro's members; null for every module but a macro's hidden node. */
    MacroSnapshots* macro() noexcept { return macro_.get(); }
    const MacroSnapshots* macro() const noexcept { return macro_.get(); }

    /** Parameter ids that stay on their own knob; on a macro's map MacroSnapshots::keptOutId. */
    juce::StringArray keptOut() const;
    void setKeptOut(const juce::StringArray& paramIds);

    // -- the notes -------------------------------------------------------------------------------------------
    /** How each voice's note picks its own snapshot. `keys` holds indices into list(), kept on their snapshots when the
        list changes. */
    const MorphPerNote& perNote() const noexcept { return *perNote_; }
    /** Ignored while the list is empty. */
    void setPerNote(const MorphPerNote& perNote);
    /** The module has voices of its own and its Poly is on. */
    bool canPlayPerNote() const noexcept;
    /** Where each voice's note is on the map; none sounds while the notes do not move the ring. Any thread. */
    std::array<MorphNoteDot, 8> noteDots() const noexcept;
    /** The first channel of the Pitch input a module has only for its snapshots; -1 for none. */
    int addedPitchChannel() const noexcept { return addedPitch_; }

    // -- the ring ---------------------------------------------------------------------------------------------
    std::array<float, kSnapAxes> restingRing() const;
    /** With the modulation of the last block played. Message thread; the audio thread reads blend().currentRing(). */
    std::array<float, kSnapAxes> currentRing() const;
    bool is3D() const;
    int channelFor(int axis) const noexcept { return channels_[(size_t)axis]; }

    // -- values -----------------------------------------------------------------------------------------------
    /** The value a blended parameter has with nothing modulating the ring; empty for one the snapshots do not drive. */
    std::optional<float> restingValue(const juce::AudioProcessorParameter& param) const;
    bool isHandOn(const juce::AudioProcessorParameter& param) const;
    float heldValue(const juce::AudioProcessorParameter& param) const;

    // -- storage ---------------------------------------------------------------------------------------------
    /** Void while the list is empty. */
    juce::var toVar() const;
    /** Accepts anything: clamps, caps and drops what it does not know. A void or unreadable value clears. */
    void fromVar(const juce::var& v);

    /** While one lives, a parameter notification is a restore, not an edit, and changes no snapshot. */
    class ScopedRestore {
    public:
        explicit ScopedRestore(ModuleSnapshots* s) noexcept
            : owner_(s)
            , share_(s != nullptr ? s->share_.get() : nullptr) {
            for (auto* held : {owner_, share_})
                if (held != nullptr)
                    ++held->restoring_;
        }
        ~ScopedRestore() {
            for (auto* held : {owner_, share_})
                if (held != nullptr)
                    --held->restoring_;
        }
        ScopedRestore(const ScopedRestore&) = delete;
        ScopedRestore& operator=(const ScopedRestore&) = delete;

    private:
        ModuleSnapshots* owner_;
        ModuleSnapshots* share_; // never destroyed before its owner
    };

    // -- engine ----------------------------------------------------------------------------------------------
    /** From prepareToPlay, before anything reads a parameter: a render always starts from the resting values. */
    void prepare(double sampleRate);
    SnapshotBlend& blend() noexcept { return blend_; }
    /** Where AutomationApplier marks a write to `param`; null for a parameter the snapshots never drive. */
    std::atomic<bool>* laneStampFor(const juce::AudioProcessorParameter& param) noexcept;
    /** The place of `param` in params(), or -1. Any thread. */
    int slotOf(const juce::AudioProcessorParameter& param) const noexcept;
    /** Audio thread: the voices' own values this block, or null while every voice plays the live parameters. */
    const SnapshotVoices* playingVoices() const noexcept;

    /** Once, from the constructor of the module that hosts the plugin. */
    void addHosted(std::unique_ptr<HostedSnapshots> hosted);
    /** Once, from the constructor of a macro's hidden node. */
    void addMacro();

    // -- as a macro's member (ModuleSnapshotsShare.cpp) --------------------------------------------------------
    /** The macros whose maps reach this module under `uuid`, inner to outer. The nearest one that blends drives its
        knobs; while the module's own snapshots blend, only its Snap X, Y and Z. */
    void setLeaders(const juce::String& uuid, const std::vector<ModuleSnapshots*>& leaders);
    /** The macro's share of this module's parameters, a blend of its own; null until a macro's map reaches it. Any
        thread. */
    ModuleSnapshots* share() const noexcept { return playingShare_.load(std::memory_order_acquire); }
    /** The hosted plugin has just been bound: what the macros' snapshots lack of it is what it is set to now. */
    void pluginBound();
    /** Another plugin is coming: the macros' snapshots forget this one's values. */
    void forgetPluginInMacros();
    /** The macro map that drives this module now, or null. */
    ModuleSnapshots* drivingMacro() const noexcept { return share_ != nullptr ? share_->leader_ : nullptr; }
    /** The map with the ring this one follows: the macro's for a share that follows one, else this one. */
    const ModuleSnapshots& map() const noexcept { return leader_ != nullptr ? *leader_ : *this; }

private:
    friend class HostedSnapshots;
    friend class MacroSnapshots;
    /** The share of `own`, over every parameter it stores and its Snap X, Y and Z. */
    explicit ModuleSnapshots(ModuleSnapshots& own);
    void listen();
    void leaveMacros();
    void setMembersKeptOut(const juce::StringArray& ids);
    enum class PutBack { No, Yes };
    void relink(PutBack putBack, const std::vector<float>* released = nullptr);
    void follow(ModuleSnapshots* leader, PutBack putBack);
    bool macroReaches(const ModuleSnapshots& leader, bool snapAxes) const;
    bool macroMayDrive(const ModuleSnapshots& leader, size_t param) const {
        return macroReaches(leader, param >= params_.size());
    }
    /** The module's own snapshots; on a share, those it is the share of. */
    ModuleSnapshots& own() noexcept { return shareOf_ != nullptr ? *shareOf_ : *this; }
    std::shared_ptr<const MacroRing> macroRing() const;
    void takeHostedList(std::vector<ModuleSnapshot> list);
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    std::vector<float> restingValues() const;
    void putBackResting(const std::vector<float>& resting);
    void sanitise(std::vector<ModuleSnapshot>& list);
    void publish();
    void markActive(bool active);

    std::vector<juce::RangedAudioParameter*> params_;
    std::vector<int> slotOfParameter_; // by parameter index; -1 for one that is not stored
    SnapshotBlend::Controls controls_;
    std::array<int, kSnapAxes> channels_;
    std::vector<ModuleSnapshot> list_;
    std::vector<char> keptOut_;
    std::shared_ptr<const MorphPerNote> perNote_;    // never null
    const juce::AudioParameterBool* poly_ = nullptr; // null for a module without voices of its own
    int addedPitch_ = -1;
    SnapshotTable table_; // what publish() last handed over
    SnapshotBlend blend_;
    std::atomic<int> count_{0};
    int generation_ = 0;
    int selected_ = -1;
    int nextId_ = 1;
    int restoring_ = 0;
    std::unique_ptr<HostedSnapshots> hosted_;
    std::unique_ptr<MacroSnapshots> macro_;

    juce::AudioProcessor& module_;
    juce::String uuid_;                      // the module's, as its macros know it
    std::vector<ModuleSnapshots*> leaders_;  // inner to outer
    std::unique_ptr<ModuleSnapshots> share_; // made once, kept for the module's life
    std::atomic<ModuleSnapshots*> playingShare_{nullptr};
    // Of a share only.
    ModuleSnapshots* const shareOf_ = nullptr;
    ModuleSnapshots* leader_ = nullptr;
};

/** The snapshots of a graph node's processor, or null for a type without them. */
ModuleSnapshots* snapshotsOf(juce::AudioProcessor* processor) noexcept;
const ModuleSnapshots* snapshotsOf(const juce::AudioProcessor* processor) noexcept;

/** The normalised value to save, compare or start an edit from: getValue(), except for a parameter snapshots drive,
    whose live value moves with the ring. Message thread. */
float restingValueOf(const juce::AudioProcessorParameter& param);

/** Where a parameter rests while a module's or a macro's snapshots drive it; empty for any other. Message thread. */
std::optional<float> drivenRestingValueOf(const juce::AudioProcessorParameter& param);

/** restingValueOf, or the hand's value while a hand holds the parameter: what a control shows. Message thread. */
float shownValueOf(const juce::AudioProcessorParameter& param);
/** Snapshots move the parameter, so its live value is the blend's. Message thread. */
bool snapshotsDrive(const juce::AudioProcessorParameter& param);
/** The snapshots that own the parameter while they or a macro's drive it (its module's own, or its share of the
    macro's), or null. Message thread. */
const ModuleSnapshots* snapshotsDriving(const juce::AudioProcessorParameter& param);
/** ... and a hand holds it. Message thread. */
bool isHandOn(const juce::AudioProcessorParameter& param);

} // namespace synth
