#pragma once

// One gain-staging measurement that does not stop the app: it renders a private copy of the engine, a few blocks per
// timer tick on the message thread, so the live graph, transport and audio device are never touched and the window
// keeps reacting. docs/ai/gain-staging.md

#include "ChannelGainStaging.h"
#include <memory>
#include <optional>

namespace synth {
class StemSession;
}

namespace synth::gainstaging {

class ChannelStagingRun : private juce::Timer {
public:
    using Done = std::function<void(std::vector<Trim>)>;

    /** MESSAGE THREAD. Copies `live` (graph, clips of `doc`, tempo and pan law) now; the trims are for `only`. */
    ChannelStagingRun(AudioEngine& live, const TimelineDoc& doc, std::set<NodeID> only);
    ~ChannelStagingRun() override;

    /** Starts ticking; `done` runs once, from a later tick, and may delete this run. */
    void start(Done done);
    /** Renders everything left now and calls `done` (for a caller with no message loop). May delete this run. */
    void finishNow();
    /** 0..1 over all windows. */
    double progress() const noexcept;

    /** Message-thread milliseconds one tick spends rendering before it gives the loop back. */
    static constexpr double kSliceMs = 8.0;

private:
    void timerCallback() override;
    bool step(double budgetMs); // true once every window is rendered
    void deliver();

    std::unique_ptr<AudioEngine> copy_;
    std::unique_ptr<StemSession> session_;
    // A rendered window whose stem files are still being read, one per step.
    std::optional<synth::StemResult> rendered_;
    int reading_ = 0;
    std::vector<BeatWindow> windows_;
    size_t next_ = 0;
    std::map<NodeID, double> loudest_;
    std::map<NodeID, double> faders_;
    std::set<NodeID> only_;
    juce::File folder_;
    Done done_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ChannelStagingRun)
};

} // namespace synth::gainstaging
