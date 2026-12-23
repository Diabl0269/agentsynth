#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <set>
#include <vector>

namespace synth {

/** Where a mixer channel's column sits: pinned at the left, in the scrolling middle, pinned right. */
enum class MixerZone { Left, Scrolling, Right };

/** "left" / "scrolling" / "right", the spelling the project file uses. */
const char* mixerZoneToString(MixerZone zone) noexcept;
/** An unrecognised name reads as Scrolling. */
MixerZone mixerZoneFromString(const juce::String& text) noexcept;

/**
 * @class MixerViewDoc
 * @brief The project's mixer view state: which channels are pinned left or right, which are hidden, the
 *        order of the buses and of each pinned group (docs/mixer/panel.md#side-pane-zones-and-visibility).
 *
 * Channels are keyed by a stable id: a strip's or bus's node `uuid` (which survives save and load, unlike a
 * NodeID), or the fixed ids `kMasterId` / `kDirectId` for the two columns that have no uuid of their own.
 * A channel with no entry is Scrolling and shown. Pure data, headless, copyable: the owner records edits
 * through `AppUndoManager::recordMixerViewChange` and rebuilds the mixer afterwards.
 *
 * Persisted as the project's top-level `"mixerView"` key (`toVar` / `fromVar`, all-or-nothing).
 */
class MixerViewDoc {
public:
    static constexpr const char* kMasterId = "master";
    static constexpr const char* kDirectId = "direct";

    /** The layout a brand-new project starts with: Master pinned right. A document with no entries
     *  (a project saved before this existed, or a file with no key) leaves every column scrolling. */
    static MixerViewDoc forNewProject();

    MixerZone getZone(const juce::String& channelId) const;
    /** Scrolling removes the entry. A channel that changes zone drops its saved place in a pinned group, so it lands
     *  after the channels that have one until `setZoneOrder` places it. */
    void setZone(const juce::String& channelId, MixerZone zone);

    /** The saved order of the pinned groups (Left and Right): a channel's place among the others of its group.
     *  Scrolling follows the mixer's own order (the tracks' order), so it has none. */
    const std::vector<juce::String>& getPinnedOrder() const noexcept { return pinnedOrder_; }
    /** Saves `orderedGroupIds`, one pinned group's channels from first to last, as that group's order; the other
     *  group's saved order is untouched. Empty and duplicate ids are dropped. */
    void setZoneOrder(const std::vector<juce::String>& orderedGroupIds);
    /** The place of `channelId` in its pinned group: smaller sorts first; a channel with none sorts after every one
     *  that has one (compare only channels of the same zone). */
    size_t pinnedRank(const juce::String& channelId) const;

    bool isHidden(const juce::String& channelId) const;
    /** Master cannot be hidden: hiding it is ignored. */
    void setHidden(const juce::String& channelId, bool hidden);
    int getHiddenCount() const noexcept { return static_cast<int>(hidden_.size()); }
    void showAll() { hidden_.clear(); }
    /** The hidden ids in id order. */
    std::vector<juce::String> getHiddenIds() const { return {hidden_.begin(), hidden_.end()}; }

    /** The saved order of the track-less (bus) columns; ids not listed sort after the listed ones. */
    const std::vector<juce::String>& getBusOrder() const noexcept { return busOrder_; }
    /** Empty and duplicate ids are dropped. */
    void setBusOrder(std::vector<juce::String> order);
    /** `currentIds` sorted so saved ids come first in saved order, then the unknown ones in input order. */
    std::vector<juce::String> orderBuses(const std::vector<juce::String>& currentIds) const;

    /** Channel links (docs/mixer/channel-link.md): a group of strips whose faders, mute and solo move together. A UI
     *  level link only, it changes no signal path. Every group has two or more members and a channel is in at most one.
     *  Master and Direct cannot be linked. */
    using LinkGroup = std::vector<juce::String>;
    /** The members of the group `channelId` belongs to (itself included, in the order they were linked); empty when it
     *  is in none. */
    LinkGroup getLinkGroup(const juce::String& channelId) const;
    bool isLinked(const juce::String& channelId) const { return !getLinkGroup(channelId).empty(); }
    const std::vector<LinkGroup>& getLinkGroups() const noexcept { return links_; }
    /** Makes `ids` (empty, duplicate, Master and Direct dropped; at least two must remain) one group. Each takes its
     *  leave from the group it was in, and a group left with one member dissolves. Returns false and changes nothing
     *  with fewer than two usable ids. */
    bool linkChannels(const std::vector<juce::String>& ids);
    /** Takes `channelId` out of its group; a group left with one member dissolves. False when it was in none. */
    bool unlinkChannel(const juce::String& channelId);

    /** Drops every entry whose id is not in `aliveIds`, keeping the two fixed ids. */
    void retainOnly(const std::vector<juce::String>& aliveIds);

    bool isEmpty() const noexcept {
        return zones_.empty() && hidden_.empty() && busOrder_.empty() && pinnedOrder_.empty() && links_.empty();
    }
    bool operator==(const MixerViewDoc& other) const {
        return zones_ == other.zones_ && hidden_ == other.hidden_ && busOrder_ == other.busOrder_ &&
               pinnedOrder_ == other.pinnedOrder_ && links_ == other.links_;
    }
    bool operator!=(const MixerViewDoc& other) const { return !(*this == other); }

    juce::var toVar() const;
    /** All-or-nothing: on failure the document is left untouched. */
    bool fromVar(const juce::var& v);

private:
    std::map<juce::String, MixerZone> zones_; // never holds Scrolling
    std::set<juce::String> hidden_;
    std::vector<juce::String> busOrder_;
    std::vector<juce::String> pinnedOrder_; // ids of pinned channels only; ranks are compared within a zone
    std::vector<LinkGroup> links_;          // each group has 2+ distinct ids; no id is in two groups
};

} // namespace synth
