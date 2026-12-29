// EQCompareLabels.h -- which clashes of the EQ window's Compare get a name on the plot, and where it sits
// (docs/layout/visualizers.md#comparing-with-other-tracks). Pure: the labels before, the newest clashes and the time
// step in; the labels now out.
#pragma once

#include <cstdint>
#include <functional>
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace synth::ui {

/** One compared channel clashing with the edited one. */
struct CompareClash {
    juce::String id; // the channel's strip uuid
    float frequencyHz = 0.0f;
    float lowHz = 0.0f;
    float highHz = 0.0f;
    float strength = 0.0f;
};

/** Channels that clash in the same place, read as one clash. */
struct CompareClashGroup {
    std::vector<juce::String> ids; // strongest first, each once
    float frequencyHz = 0.0f;      // of the strongest
    float lowHz = 0.0f;
    float highHz = 0.0f;
    float strength = 0.0f;
};

/** `clashes` as groups, strongest first: a clash whose loudest point lies inside a stronger one's range joins it. */
std::vector<CompareClashGroup> groupCompareClashes(std::vector<CompareClash> clashes);

struct CompareLabel {
    struct Member {
        juce::String id;
        double quietMs = 0.0; // since its clash was last there
    };
    std::int64_t key = 0; // stays with the label for its whole life
    std::vector<Member> members;
    float frequencyHz = 0.0f;
    float lowHz = 0.0f;
    float highHz = 0.0f;
    float strength = 0.0f;
    double ageMs = 0.0;
    juce::Rectangle<float> box; // where it rests

    std::vector<juce::String> ids() const;
};

struct CompareLabels {
    std::vector<CompareLabel> labels; // oldest first
    std::int64_t nextKey = 1;
};

/** What the labels have to fit around. Boxes share one coordinate space. */
struct CompareLabelRoom {
    juce::Rectangle<float> plot;
    std::vector<juce::Rectangle<float>> obstacles; // dots, their readouts, axis labels
    std::function<float(float hz)> xForHz;
    std::function<float(const CompareLabel&)> widthOf;
    float height = 20.0f;
    std::function<bool(const juce::String& id)> isCompared; // an id it refuses leaves at once
    std::vector<std::int64_t>
        pinned;          // under the pointer or the keyboard focus: they do not end or change what they say
    bool silent = false; // nothing is heard any more: the others leave without their hold
};

/** How many labels a plot this wide carries. */
int maxCompareLabels(float plotWidth) noexcept;

/** A clash keeps its label for this long after it ends, so the many short ones do not flicker. */
constexpr double kCompareLabelHoldMs = 1500.0;

/** One step. A label lives as long as its clash plus the hold, in the place it took: it moves up a row only when
 *  something else needs the place, and leaves when no row is free. New clashes take the free slots, strongest first;
 * one half as strong again takes the slot of a label that has had its time. Labels never touch each other, an obstacle
 * or the plot's edge. */
CompareLabels stepCompareLabels(CompareLabels before, const std::vector<CompareClashGroup>& clashes,
                                const CompareLabelRoom& room, double dtMs);

} // namespace synth::ui
