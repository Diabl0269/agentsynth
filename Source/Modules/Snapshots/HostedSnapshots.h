// HostedSnapshots.h -- what module snapshots know of a hosted plugin's parameters: which ones differ between the
// snapshots, by id, and how they bind to whatever instance is loaded. See
// docs/modules/snapshots.md#a-hosted-plugins-parameters. Message thread only, except blend() and the parameter
// callbacks.
#pragma once

#include "HostedSnapshotBlend.h"
#include "ModuleSnapshots.h"
#include <functional>
#include <map>
#include <set>

namespace synth {

class HostedSnapshots
    : private juce::AudioProcessorParameter::Listener
    , private juce::Timer {
public:
    /** The most plugin parameters the snapshots move. Each is written up to once a block, and an Audio Unit takes a
       lock for every write; 512 also bounds what a project stores per snapshot. */
    static constexpr int kMaxDriven = 512;
    static constexpr int kMaxLeftOutStored = 16384;     // of a damaged file; more than any plugin has
    static constexpr const char* kValuesKey = "plugin"; // in a stored snapshot, beside "values"
    static constexpr const char* kLeftOutKey = "leftOut";
    static constexpr const char* kWholeKey = "whole"; // of a lone snapshot, see wholeSnapshots_

    /** `modSlotBase` gives the resting value of the modulation slot on the instance's parameter at an index, or null.
     */
    using ModSlotBase = std::function<std::atomic<float>*(int parameterIndex)>;
    HostedSnapshots(ModuleSnapshots& owner, ModSlotBase modSlotBase);
    ~HostedSnapshots() override;

    // -- for the card --------------------------------------------------------------------------------------
    /** The ids of the parameters that differ between the snapshots, sorted; kept-out ones included. Empty with fewer
        than two snapshots. */
    const std::vector<juce::String>& differing() const noexcept { return ids_; }
    /** True while the snapshots move this parameter. */
    bool drives(const juce::String& paramId) const;
    /** Ids that differ too but found no room (kMaxDriven): they stay on the plugin's own knob, and a snapshot does not
        store them. Show the user when it is not empty. Saved with the snapshots. */
    juce::StringArray leftOut() const;
    int numLeftOut() const noexcept { return (int)leftOut_.size(); }
    /** A plugin is loaded, so its values can be saved. */
    bool isBound() const noexcept { return instance_ != nullptr; }
    /** A hand holds one of the plugin's parameters, on the card or in the plugin's window. */
    bool isAnyHandOn() const;
    /** What the blend or a lane has the parameter at now, before a cable on it adds to it. */
    float playedValue(const juce::AudioProcessorParameter& param) const;
    /** Where the parameter rests while the snapshots move it. */
    std::optional<float> restingValue(const juce::String& paramId) const;
    /** restingValue, or the hand's value while one holds it. */
    std::optional<float> shownValue(const juce::String& paramId) const;

    // -- for the module ------------------------------------------------------------------------------------
    /** `instance` is loaded and holds its state, but does not play yet: puts the driven parameters at their resting
        values and follows it from here on. */
    void bind(juce::AudioPluginInstance& instance);
    /** The bound instance is going: on return nothing here holds one of its parameters. The snapshots stay. */
    void unbind();
    /** The plugin's own state has just been replaced (or is about to be loaded) with the one stored beside the
        snapshots. */
    void stateRestored();
    /** The snapshots were restored and the plugin's own state was left alone. */
    void stateKept() { asStored_.reset(); }
    /** Another plugin is coming: nothing of the last one may reach it. */
    void forgetPlugin();
    /** The parameter's own value was set without a notification. */
    void noteOwnValue(int parameterIndex, float value);
    /** Any thread: the plugin changed its program or its other state. */
    void noteProgramChanged() noexcept { programChanged_.store(true, std::memory_order_release); }
    void noteStateChanged() noexcept { stateChanged_.store(true, std::memory_order_release); }
    HostedSnapshotBlend& blend() noexcept { return blend_; }

    /** A copy of the plugin's state may stand for its present one while only the blend has moved since. */
    struct StateStamp {
        unsigned binding = 0, writes = 0, changes = 0;
    };
    StateStamp stateStamp();
    bool isDriving() const noexcept { return instance_ != nullptr && numDriven_ > 0; }
    bool onlyBlendMovedSince(const StateStamp& stamp);

    /** Takes in what the plugin reported since the last time. Runs by itself 30 times a second while two snapshots or
        more are stored, or a lone one that was read back. */
    void collectEdits();
    /** How long after the blend's last write a value the plugin reports counts as its echo. */
    static void setEchoWindowMs(int ms) noexcept { echoWindowMs_ = ms; }
    /** How long after its state was put back a plugin may still report the values it restored. */
    static void setSettleWindowMs(int ms) noexcept { settleWindowMs_ = ms; }

private:
    friend class ModuleSnapshots;

    struct Param {
        juce::AudioProcessorParameter* live = nullptr; // null while no instance is bound
        juce::String id;
        bool stored = false; // a snapshot may hold it
        bool stepped = false;
    };
    /** What a callback leaves for collectEdits. */
    struct Reported {
        enum Gesture { None, OnMessageThread, Elsewhere };
        std::atomic<float> value{0.0f};
        std::atomic<bool> moved{false};
        std::atomic<bool> byHand{false};
        std::atomic<bool> nearWrite{false}; // the blend had just written: it may be the echo
        std::atomic<bool> settling{false};  // the plugin's state had just been put back: it may be part of it
        std::atomic<int> gesture{None};
        std::atomic<float> before{0.0f}; // its own value when the gesture began
        bool handMoved = false;          // message thread: this gesture has given a value
    };
    using List = std::vector<ModuleSnapshot>;

    // -- ModuleSnapshots' share of its own calls
    void prepareList(List& list);
    void rememberResting();
    void publish();
    void forgetChoices();
    void dropHolds() noexcept { blend_.dropHolds(); }
    SnapshotIdValues capture();
    juce::StringArray keptOut() const;
    void setKeptOut(const juce::StringArray& paramIds);
    std::optional<float> restingValue(const juce::AudioProcessorParameter& param) const;
    bool isHandOn(const juce::AudioProcessorParameter& param) const;
    float heldValue(const juce::AudioProcessorParameter& param) const;
    std::atomic<bool>* laneStampFor(const juce::AudioProcessorParameter& param);
    void prepare(double sampleRate);
    void beginRestore(const juce::var& stored);
    juce::var valuesToVar(const ModuleSnapshot& snapshot) const;
    void leftOutToVar(juce::DynamicObject& root) const;
    void wholeKeyToVar(juce::DynamicObject& root);
    static SnapshotIdValues valuesFromVar(const juce::var& v);
    static void setDriver(const juce::AudioProcessorParameter& param, const ModuleSnapshots* driver);

    // -- the plugin's parameters
    void readParameters();
    void readValues();
    void listen(bool on);
    int indexOf(const juce::String& id) const;
    int indexOf(const juce::AudioProcessorParameter& param) const;
    float ownValue(int index) const;
    void place(int index, float value);
    HostedSlot& slotFor(const juce::String& id);
    const HostedSlot* findSlot(const juce::String& id) const;

    // -- what differs
    int differingIndex(const juce::String& id) const;
    const std::vector<float>& restingValues() const;
    void fillOne(ModuleSnapshot& snapshot);
    void fillAndTrim(List& list);
    void completeStored(bool restoring, List& list);
    std::vector<std::pair<juce::String, float>> storedValues(const ModuleSnapshot& snapshot,
                                                             juce::StringArray* overCap) const;
    void sendTable();
    void placeResting();

    // -- edits (HostedSnapshotsEdits.cpp)
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void timerCallback() override;
    bool isWatching() const noexcept;
    void startSettling() noexcept;
    bool isSettling() const noexcept;
    void edit(int index, float value, float before);
    bool blendWroteLately() const noexcept;
    void overlayWindowEdits(List& list) const;
    void followList(const List& list, bool takeItsValues);

    ModuleSnapshots& owner_;
    const ModSlotBase modSlotBase_;
    HostedSnapshotBlend blend_{kMaxDriven};
    std::map<juce::String, std::unique_ptr<HostedSlot>> slots_; // never erased, see HostedSlot

    juce::AudioPluginInstance* instance_ = nullptr;
    unsigned binding_ = 0;
    std::vector<Param> params_;   // of the instance, or of the last one while none is bound
    std::vector<float> ownValue_; // per parameter: its own value, which no lane, cable or blend moves
    std::map<juce::String, int> indexOfId_;
    std::unique_ptr<Reported[]> reported_;
    bool listening_ = false;
    std::atomic<bool> anyReported_{false}, programChanged_{false}, stateChanged_{false};
    bool collecting_ = false;
    unsigned changes_ = 0; // of the plugin's state by anything but the blend
    inline static std::atomic<int> echoWindowMs_{500};
    std::atomic<juce::uint32> stateRestoredMs_{0};
    inline static std::atomic<int> settleWindowMs_{5000};

    std::vector<juce::String> ids_; // see differing()
    SnapshotTable core_;            // the blend over ids_, as last sent
    int numDriven_ = 0;
    bool audioHasTable_ = false;
    mutable std::vector<float> resting_; // cached for restingRing_ and restingThreeD_
    mutable std::array<float, 3> restingRing_{};
    mutable bool restingThreeD_ = false, restingValid_ = false;
    std::set<juce::String> keptOut_, leftOut_;
    std::optional<std::map<juce::String, float>> restingBefore_; // read before the list or the ring changed
    std::map<juce::String, float> owed_; // resting values of parameters let go of while no instance was bound

    // An undo restores the snapshots first and the plugin's state after, or not at all. Until that is known the edits
    // made in the plugin's own window, which are no undo steps, are kept over what was stored.
    std::map<std::pair<int, juce::String>, float> windowEdits_; // by ModuleSnapshot::id and parameter
    std::optional<List> asStored_;
    bool restoring_ = false; // the next prepareList comes from a file or an undo step
    bool exact_ = false;     // ... and is final
    // A lone snapshot is stored as what differs from the plugin's own values; true until the rest is filled in.
    bool sparse_ = false;

    // The complete values of every lone snapshot stored in this session, by the key stored with it. An undo step may
    // bring one back while the plugin is somewhere else than when it was stored.
    std::map<juce::String, SnapshotIdValues> wholeSnapshots_;
    juce::String sparseKey_, restoringKey_; // of the sparse one, and of what is being restored
    bool cameWhole_ = false;                // the last one restored was found there
    SnapshotIdValues fillFrom_;
};

} // namespace synth
