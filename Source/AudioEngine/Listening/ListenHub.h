#pragma once

#include "ChannelListener.h"
#include "ChannelSpectrum.h"
#include <atomic>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace synth {

/** Does the analysis for every ChannelListener, on one background thread that sleeps while no listener has a channel.
 *  Each tap is transformed once per pass however many listeners share it. */
class ListenHub : private juce::Thread {
public:
    enum class Drive {
        Background,
        Manual // no thread: the owner calls tick()
    };
    explicit ListenHub(Drive drive);
    ~ListenHub() override;

    /** The process-wide background hub: made for the first listener, gone with the last. */
    static std::shared_ptr<ListenHub> shared();

    /** One pass, `dtSeconds` after the one before. Manual drive only. */
    void tick(double dtSeconds);

    /** Windows transformed since the hub was made. */
    std::uint64_t analysisCount() const noexcept { return analyses_.load(std::memory_order_relaxed); }
    bool isThreadUp() const { return isThreadRunning(); }

private:
    friend class ChannelListener;
    struct Plan;
    struct Session;

    std::shared_ptr<Session> open();
    void setPlan(const std::shared_ptr<Session>& session, ListenChannel edited, std::vector<ListenChannel> compared);
    std::shared_ptr<const ListenFrame> latest(const Session& session) const;
    void close(const std::shared_ptr<Session>& session);

    void run() override;
    std::vector<std::shared_ptr<Session>> takePlans();
    void keepSpectraFor(const std::vector<std::shared_ptr<Session>>& sessions);
    bool pass(double dtSeconds);
    void publish(Session& session, double dtSeconds);

    const Drive drive_;
    mutable std::mutex mutex_; // the session list, each session's plan and its latest frame; never held in a transform
    std::vector<std::shared_ptr<Session>> sessions_;
    std::map<const ListenTap*, std::unique_ptr<ChannelSpectrum>> spectra_; // the ticking thread only
    std::atomic<std::uint64_t> analyses_{0};
};

} // namespace synth
