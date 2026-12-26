#pragma once

#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Timeline/TimelineOps.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

// An instrument track ships with default stages (a bypassed Filter after the envelope, then the channel's bypassed
// Gate, Parametric EQ and Compressor). An insert an op asks for must not stand beside an identical default one
// (docs/ai/timeline-ops.md#default-stages-and-inserts).
namespace synth::maincomponent {

/** True when any insert is a Filter: the build then leaves its own default Filter out. */
bool insertsNameFilter(const std::vector<synth::InstrumentTrackInsert>& inserts);

/** How many leading inserts are built as their own modules. The rest, a trailing run in the channel's own order
 *  (Gate, Parametric EQ, Compressor, each at most once), are the channel's stages: taking them over moves nothing. */
size_t countOwnModuleInserts(const std::vector<synth::InstrumentTrackInsert>& inserts);

/** Turns Dual I/O on for a module whose right leg sits on its own channel block. The Filter needs it: joined, its one
 *  jack carries the left leg alone and the track would lose its right side. An effect on ch0/ch1 is left alone, since
 *  its joined jack owns both legs. */
void splitJacksWhenJoinedHidesTheRightLeg(juce::AudioProcessor& processor);

/** Turns the channel stage each of `channelInserts` names on, with the insert's params, and returns the stages'
 *  uuids in insert order. */
std::vector<juce::String> applyInsertsToChannelStages(juce::AudioProcessorGraph& graph,
                                                      const synth::DefaultChannel& channel,
                                                      const std::vector<synth::InstrumentTrackInsert>& channelInserts);

} // namespace synth::maincomponent
