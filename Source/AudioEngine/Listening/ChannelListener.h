#pragma once

#include "ClashDetector.h"
#include "ListenTap.h"
#include <array>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace synth {

class ListenHub;

/** One channel to listen to: the caller's own name for it (a strip uuid) and its tap (ListenPointLookup.h). */
struct ListenChannel {
    juce::String id;
    std::shared_ptr<ListenTap> tap;
};

/** One channel's part of a frame. */
struct ListenedChannel {
    juce::String id;
    std::vector<float> pointsDb; // ChannelSpectrum::kNumPoints levels for drawing, already smoothed
    BandLevels bands;            // the newest window, unsmoothed: what a measurement adds up
    bool sounding = false;
    bool closed = false;        // its module is gone: look it up again and call setChannels()
    std::vector<Clash> clashes; // against the edited channel, strongest first; empty for the edited one
    /** How strongly each band clashes with the edited channel, 0 to 1, marked or not; all 0 for the edited one. */
    std::array<float, kNumListenBands> clashStrength{};
};

struct ListenFrame {
    std::uint64_t serial = 0; // goes up by one a frame
    ListenedChannel edited;
    std::vector<ListenedChannel> compared; // in setChannels() order
};

/** Listens to one edited channel and any number of others, and finds where they clash with it. Message thread only; the
 *  work happens on the hub's thread. Listening lasts from setChannels() to stop() or destruction. */
class ChannelListener {
public:
    ChannelListener();
    explicit ChannelListener(std::shared_ptr<ListenHub> hub);
    ~ChannelListener();
    ChannelListener(const ChannelListener&) = delete;
    ChannelListener& operator=(const ChannelListener&) = delete;

    /** Replaces the whole set; a channel in both sets keeps its levels and clashes without a break. A channel with no
        tap, or the edited one's own tap among `compared`, is left out. No limit on how many are compared. Call it when
        the set changes, not on every tick: latest() is null again until the next pass. */
    void setChannels(ListenChannel edited, std::vector<ListenChannel> compared);
    void stop();

    /** The newest frame of the current set, null until the first pass after setChannels(): keep drawing the frame you
        have. Poll it from the view's own timer. */
    std::shared_ptr<const ListenFrame> latest() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace synth
