#pragma once

#include "SongSteps.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::songsteps {

/** A song build and the changes made to it, oldest first: which build the card shows, which song may go into the
 *  project and when the work is over. Every stream reports here with the number begin() gave it. Pure: streams end in
 *  any order (docs/ai/song-steps.md#steering-a-build). */
class SongBuildChain {
public:
    enum class State { running, superseded, delivered, dropped, failed };
    struct Build {
        juce::String buildId; // from the stream's first line; empty = this build cannot be changed
        BuildModel model;
        State state = State::running;
        bool stepsKnown = false;
    };

    /** A new build, or a change of the newest one. Returns its number. */
    int begin();
    /** Applies a stream event to build `number`. Returns true when what the card shows may have changed. */
    bool apply(int number, const StreamEvent& event);
    /** Whether the song of build `number` may go into the project: false once a newer one is in it. */
    bool wantsSong(int number) const { return number >= 0 && number < count() && number > delivered_; }
    /** The song of build `number` is in the project (or, for `dropped`, was not wanted). */
    void delivered(int number, const StreamEvent& done);
    void dropped(int number);
    /** Build `number` ended without a song. */
    void failed(int number, const juce::String& message, bool refunded);

    int count() const { return (int)builds_.size(); }
    const Build& build(int number) const { return builds_[(size_t)number]; }
    /** The newest build that is in the project, or -1. */
    int deliveredBuild() const { return delivered_; }
    /** True while a stream may still bring a song that is wanted. */
    bool isAlive() const;
    /** The build the card shows: the newest one that has its steps and did not fail; -1 with no builds. */
    int shown() const;
    /** The buildId a change request names: the newest build that did not fail; empty when it cannot be changed. */
    juce::String changeableBuildId() const;
    /** True while a build made by a change is still running. */
    bool isChanging() const;

private:
    std::vector<Build> builds_;
    int delivered_ = -1;
};

} // namespace synth::songsteps
