#pragma once

#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include <cstdint>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** What has arrived for one track's input so far. The counts only grow; the dot reacts to their change. */
struct TrackInputActivity {
    std::uint32_t passed = 0;   // notes (or audio signal) the track takes
    std::uint32_t filtered = 0; // notes from its input on a channel it does not listen to
    int filteredChannel = 0;    // 1..16, the latest of those
    juce::String inputKey;      // changes when the track's input or channel does; empty without an input to watch
};

/**
 * @brief The input dot on an armed track header's kind badge (docs/timeline/tracks.md#the-input-dot).
 *
 * Filled accent while input the track takes is arriving; a struck warning ring while notes arrive on a channel it
 * does not listen to, latched until one passes, the input or channel changes, or the track is disarmed (so it can be
 * hovered or focused). Fed by the panel's meter tick, so it repaints only when its state changes. It takes no
 * mouse: the row owns the tooltip.
 */
class TrackActivityDot
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    enum class State { Idle, Passing, Filtered };
    /** Ticks a passing dot stays lit after the last note, about 200 ms at the panel's 15 Hz. */
    static constexpr int kHoldTicks = 3;

    TrackActivityDot();

    /** One meter tick; `listenChannel` is 0 for any. Returns true when the state, or the filtered text, changed. */
    bool tick(const TrackInputActivity& activity, bool armed, int listenChannel);

    State getState() const noexcept { return state_; }

    void paint(juce::Graphics& g) override;

private:
    bool setState(State state, const juce::String& text);

    State state_ = State::Idle;
    bool armed_ = false;
    TrackInputActivity last_;
    int holdTicks_ = 0;
    FadeVisibility fade_{this};
    FadeAmount ring_{*this}; // 0 paints the filled dot, 1 the struck ring; a swap crossfades
};

} // namespace synth::ui
