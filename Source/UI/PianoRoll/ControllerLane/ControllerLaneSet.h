#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// The set of lanes stacked under a note editor: what each lane shows (velocity or a MIDI controller) and how tall it
// is, top to bottom. A pure value with the rules every stack follows: one lane per thing shown, a pick of something
// another lane shows swaps the two, and the text form the set is remembered in. See docs/timeline/controller-lanes.md.
namespace synth::ui {

class ControllerLaneSet {
public:
    static constexpr int kVelocity = -1; // a lane's `shows` while it draws the velocity sticks

    struct Lane {
        int shows = kVelocity; // kVelocity or a clip controller 0..119
        int height = 0;        // px

        bool operator==(const Lane&) const = default;
    };

    ControllerLaneSet() = default;
    explicit ControllerLaneSet(std::vector<Lane> lanes);

    const std::vector<Lane>& lanes() const noexcept { return lanes_; }
    int size() const noexcept { return static_cast<int>(lanes_.size()); }
    const Lane& operator[](int index) const { return lanes_[static_cast<size_t>(index)]; }

    /** The lane showing `shows`, or nullopt. */
    std::optional<int> indexShowing(int shows) const;
    bool showsVelocity() const { return indexShowing(kVelocity).has_value(); }

    /** Makes lane `index` show `shows`; a lane already showing it takes lane `index`'s old content instead. Returns
     *  the index of that other lane, or nullopt when nothing swapped. Ignores an invalid index or value. */
    std::optional<int> pick(int index, int shows);

    /** What a new lane shows: Velocity when no lane does, else the first of `preferred` no lane shows, else the
     *  lowest controller nobody shows. */
    int nextToAdd(const std::vector<int>& preferred) const;

    /** Appends a lane and returns its index; `shows` must not be shown by another lane (else it is picked for the
     *  new lane and the old lane takes nextToAdd's answer). */
    int add(int shows, int height);
    /** Removes lane `index`; never the last one left. False when nothing was removed. */
    bool remove(int index);
    void setHeight(int index, int height);

    /** "v:64;1:48": one `shows:height` per lane, top to bottom ("v" for velocity). */
    juce::String toString() const;
    /** Reads toString()'s form. Unreadable items, duplicates and out-of-range values are skipped; heights are floored
     *  at `minHeight`. An empty result means "nothing remembered". */
    static ControllerLaneSet fromString(const juce::String& text, int minHeight);

    bool operator==(const ControllerLaneSet&) const = default;

private:
    std::vector<Lane> lanes_;
};

} // namespace synth::ui
