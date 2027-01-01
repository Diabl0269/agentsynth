// RestingValue.h -- what a parameter's setting is while snapshots move its live value. docs/modules/snapshots.md, "The
// resting value". Defined in ModuleSnapshots.cpp.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

namespace synth {

class ModuleSnapshots;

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
