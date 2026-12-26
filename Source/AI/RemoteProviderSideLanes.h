#pragma once

// Private to the RemoteProvider units.
#include "RemoteProvider.h"
#include <memory>
#include <vector>

namespace synth {

/** The requests that run beside the provider's queue, each on a thread of its own. Cancelled like any other request;
 *  stop() joins them all, once their `cancelled` flags are set. */
class RemoteProvider::SideLanes {
public:
    static constexpr int kMaxLanes = 8;
    static constexpr int kStopMs = 2000;

    explicit SideLanes(RemoteProvider& owner)
        : owner_(owner) {}
    ~SideLanes() { stop(); }

    /** False when it cannot run (stopped, or kMaxLanes are busy): the caller answers the request. */
    bool start(const Request& request);
    void stop();

private:
    struct Lane : public juce::Thread {
        Lane(RemoteProvider& ownerIn, Request requestIn);
        void run() override;
        RemoteProvider& owner;
        const Request request;
    };

    RemoteProvider& owner_;
    juce::CriticalSection lock_;
    std::vector<std::unique_ptr<Lane>> lanes_; // guarded by lock_
    bool stopped_ = false;                     // guarded by lock_
};

} // namespace synth
