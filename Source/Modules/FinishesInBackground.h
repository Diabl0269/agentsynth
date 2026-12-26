#pragma once

namespace juce {
class AudioProcessorGraph;
}

namespace synth {

/** A module that may still be working out its sound on another thread (a Wavetable with a long formula). */
class FinishesInBackground {
public:
    virtual ~FinishesInBackground() = default;

    /** Waits for that work and puts it in place. Message thread. */
    virtual void finishBackgroundWork() = 0;
};

/** The same for every module of `graph`. A render that is not live calls it first, so it always starts from the real
 *  sound. Message thread. */
void finishBackgroundWork(const juce::AudioProcessorGraph& graph);

} // namespace synth
