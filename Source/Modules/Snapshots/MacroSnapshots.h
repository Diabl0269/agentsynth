// MacroSnapshots.h -- the half of module snapshots that a macro's hidden node has: one map whose snapshots hold the
// knobs of every member. See docs/modules/snapshots.md#one-map-for-a-whole-macro. Message thread only, except the ring.
#pragma once

#include "ModuleSnapshots.h"
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace synth {

/** Where a macro's ring is in this render pass. Written once, before any module renders; members only read it. */
class MacroRing {
public:
    void set(const std::array<float, 3>& ring, bool threeD) noexcept {
        for (size_t a = 0; a < ring.size(); ++a)
            at_[a].store(ring[a], std::memory_order_relaxed);
        threeD_.store(threeD, std::memory_order_relaxed);
    }
    std::array<float, 3> at() const noexcept {
        return {at_[0].load(std::memory_order_relaxed), at_[1].load(std::memory_order_relaxed),
                at_[2].load(std::memory_order_relaxed)};
    }
    bool threeD() const noexcept { return threeD_.load(std::memory_order_relaxed); }

private:
    std::array<std::atomic<float>, 3> at_{0.5f, 0.5f, 0.5f};
    std::atomic<bool> threeD_{false};
};

class MacroSnapshots {
public:
    static constexpr const char* kMembersKey = "members"; // the uuids; in a stored snapshot, uuid -> values

    explicit MacroSnapshots(ModuleSnapshots& leader);
    ~MacroSnapshots();

    /** The uuids of the modules the map reaches, nested macros' included; one that cannot take part is kept too. */
    const std::vector<juce::String>& members() const noexcept { return members_; }
    /** One that leaves keeps the knobs it rests at, and its values are forgotten. */
    void setMembers(const std::vector<juce::String>& uuids);

    /** True when `test` holds for one member's share of the map; only members in the graph whose knobs follow it. */
    bool anyMember(const std::function<bool(const ModuleSnapshots& share)>& test) const;

    /** Published to the members with their share of the map; the engine sets it (MacroSnapshotLatch). */
    MacroRing& ring() noexcept { return *ring_; }
    std::shared_ptr<const MacroRing> sharedRing() const noexcept { return ring_; }

    /** "uuid/paramId", the name a member's parameter has in ModuleSnapshots::keptOut(). */
    static juce::String keptOutId(const juce::String& uuid, const juce::String& paramId) {
        return uuid + "/" + paramId;
    }

    /** `stored` (a node's kSnapshotsNodeKey) with every member's uuid passed through `rename`; an empty answer drops
        that member. */
    static juce::var withRenamedMembers(const juce::var& stored,
                                        const std::function<juce::String(const juce::String&)>& rename);

    /** Hosted plugins' parameters that differ but found no room, as keptOut() names them. Show the user when it is not
        empty. Saved with the snapshots. */
    const juce::StringArray& leftOut() const noexcept { return leftOut_; }

    /** Gives a lone snapshot the values of `member`'s plugin it was read back without: the plugin's own, as they are
        now. */
    void completeLone(ModuleSnapshots& member);

private:
    friend class HostedSnapshots;
    friend class ModuleSnapshots;

    // -- ModuleSnapshots' share of its own calls, on the leader
    void bound(const juce::String& uuid, ModuleSnapshots& member) { bound_[uuid] = &member; }
    void unbound(const ModuleSnapshots& member);
    void relinkMembers();
    void capture(ModuleSnapshot& into) const;
    void fill(ModuleSnapshots& member, const std::vector<float>* released);
    void fillPlugin(ModuleSnapshots& member);
    void takeWhole(const ModuleSnapshots& member);
    void completeLones();
    /** Before `list` replaces the present one, unless it comes from storage. */
    void prepareList(std::vector<ModuleSnapshot>& list);
    void noteEdit(int snapshot, const juce::String& uuid, const juce::String& paramId, float value);
    bool isKeptOut(const juce::String& uuid, const juce::String& paramId) const {
        return keptOut_.contains(keptOutId(uuid, paramId));
    }
    /** The parameter ids among `ids`, names made by keptOutId, that belong to `uuid`. */
    static juce::StringArray ofMember(const juce::StringArray& ids, const juce::String& uuid);
    /** What the member's plugin half made of the snapshots: trimmed to what differs, or edited. */
    void keepPlugin(const juce::String& uuid, const std::vector<ModuleSnapshot>& share,
                    const juce::StringArray& leftOut);
    void forgetPlugin(const ModuleSnapshots& member);
    void collectEdits();
    void toVar(juce::DynamicObject& root) const;
    void toVar(juce::DynamicObject& item, const ModuleSnapshot& snapshot) const;
    juce::String wholeKeyFor(const juce::String& uuid, const SnapshotIdValues& values) const;
    static void fromVar(ModuleSnapshot& snapshot, const juce::var& item);
    void membersFromVar(const juce::var& stored);

    ModuleSnapshots& leader_;
    const std::shared_ptr<MacroRing> ring_ = std::make_shared<MacroRing>();
    std::vector<juce::String> members_;
    std::map<juce::String, ModuleSnapshots*> bound_; // the members that are in the graph now
    juce::StringArray keptOut_, leftOut_;            // sorted
    // The members whose plugin values in the lone snapshot are still as they were read back, less what the plugin's own
    // state says, and the key stored with them (HostedSnapshots::kWholeKey).
    std::map<juce::String, juce::String> sparse_;
};

} // namespace synth
