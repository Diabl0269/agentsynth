#pragma once

// The app side of gain staging: queues a ChannelStagingRun for each AI build and, when it lands, lowers the faders as
// part of that build's own undo step. docs/ai/gain-staging.md

#include "ChannelStagingRun.h"
#include <memory>

class AppUndoManager;

namespace synth::gainstaging {

class ChannelStagingController : private juce::Timer {
public:
    /** Both must outlive this object. `status` shows one line of progress. Message thread only. */
    ChannelStagingController(AudioEngine& engine, AppUndoManager& undo,
                             std::function<void(const juce::String&)> status);
    ~ChannelStagingController() override;

    /** Call inside every build's undo group: queues the measurement of `added` and joins its fader step to the group.
     *  Empty `added` queues nothing, but the next noteBuildSnapshot() is then not an earlier build's. */
    void stage(const TimelineDoc& doc, const std::set<NodeID>& added);
    /** A graph snapshot (graphToJSON) of the build stage() was just called for; its faders are corrected on landing. */
    void noteBuildSnapshot(const juce::var& graph);
    /** Runs everything queued to completion now (a caller with no message loop). */
    void finishNow();
    bool isBusy() const noexcept { return !jobs_.empty(); }

    struct Build; // one build's trims, shared with its undo action

private:
    struct Job {
        std::unique_ptr<ChannelStagingRun> run;
        std::weak_ptr<Build> build; // expired once the step left the history (new or loaded project, new edit)
    };
    void startNext();
    void land(std::vector<Trim> trims);
    void afterRestore();
    void timerCallback() override;

    AudioEngine& engine_;
    AppUndoManager& undo_;
    std::function<void(const juce::String&)> status_;
    std::vector<Job> jobs_;
    std::weak_ptr<Build> awaitingSnapshot_; // the build whose batch is being applied
    std::vector<std::weak_ptr<Build>> landed_;
    std::shared_ptr<void> restoreHook_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChannelStagingController)
};

} // namespace synth::gainstaging
