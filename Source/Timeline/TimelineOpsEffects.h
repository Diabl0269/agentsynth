#pragma once

#include "TimelineOps.h"

namespace juce {
class AudioProcessorGraph;
}

namespace synth {

class TimelineDoc;
class TempoMapData;

/** The effect of one op, read before it runs (`doc` = the project as the op finds it). `phrase` is the op's preview
 *  wording, known only after it ran; empty is fine for every op but setTempo and setSongKey. */
TimelineEffect timelineEffectOf(const juce::DynamicObject& op, const TimelineDoc& doc,
                                const juce::AudioProcessorGraph& graph, const TempoMapData* meter);

/** Fills in what only the op's preview phrase knows (the new tempo or key). */
void finishTimelineEffect(TimelineEffect& effect, const juce::String& opName, const juce::String& phrase);

} // namespace synth
