#pragma once

#include <juce_graphics/juce_graphics.h>
#include <optional>

// A sequencer card's "Put in the song" button dragged to a place on the timeline: what the drag carries, and what takes
// it. The payload names the card's node, never the pattern, so a drop copies the pattern as it is then.
// docs/modules/drum-sequencer.md#put-in-the-song
namespace synth::ui {

constexpr const char* kPatternPayloadPrefix = "sequencerPattern:";

inline juce::String makePatternPayload(juce::uint32 sequencerNode) {
    return kPatternPayloadPrefix + juce::String((juce::int64)sequencerNode);
}

/** The node a payload made by makePatternPayload names; none for any other drag. */
inline std::optional<juce::uint32> sequencerOfPayload(const juce::var& description) {
    if (!description.isString() || !description.toString().startsWith(kPatternPayloadPrefix))
        return std::nullopt;
    return (juce::uint32)description.toString().fromFirstOccurrenceOf(":", false, false).getLargeIntValue();
}

/** What takes a dragged pattern; reached through SoundDropAdapter::patternDropTarget(). */
class PatternDropTarget {
public:
    virtual ~PatternDropTarget() = default;
    /** The pointer is at `at` in the target's coordinates; none when it left. */
    virtual void patternDragMove(std::optional<juce::Point<int>> at) = 0;
    virtual void patternDropped(juce::uint32 sequencerNode, juce::Point<int> at) = 0;
};

} // namespace synth::ui
