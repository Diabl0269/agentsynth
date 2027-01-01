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
    juce::String missing;       // why the track's input can send nothing (its canvas module is gone); empty otherwise
};

/**
 * @brief The input dot on an armed track header's kind badge (docs/timeline/tracks.md#the-input-dot).
 *
 * Filled accent while input the track takes is arriving; a struck warning ring while notes arrive on a channel it
 * does not listen to, latched until one passes, the input or channel changes, or the track is disarmed (so it can be
 * hovered or focused). The same ring shows for as long as the input is missing. Fed by the panel's meter tick, so it
 * repaints only when its state changes. It takes no mouse: the row owns the tip that explains it (getRowTip), which
 * stays while the dot comes and goes. The dot's own tooltip holds only the filtered or missing text.
 */
class TrackActivityDot
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    enum class State { Idle, Passing, Filtered, Missing };
    /** Ticks a passing dot stays lit after the last note, about 200 ms at the panel's 15 Hz. */
    static constexpr int kHoldTicks = 3;

    TrackActivityDot();

    /** One meter tick; `listenChannel` is 0 for any. Returns true when the state, or the tooltip, changed. */
    bool tick(const TrackInputActivity& activity, bool armed, int listenChannel);

    State getState() const noexcept { return state_; }

    /** What the armed row says about this dot: empty while there is no dot to explain. */
    const juce::String& getRowTip() const noexcept { return rowTip_; }
    void setRowTip(const juce::String& tip) { rowTip_ = tip; }

    void paint(juce::Graphics& g) override;

private:
    bool setState(State state, const juce::String& text);

    State state_ = State::Idle;
    bool armed_ = false;
    TrackInputActivity last_;
    int holdTicks_ = 0;
    juce::String rowTip_;
    FadeVisibility fade_{this};
    FadeAmount ring_{*this}; // 0 paints the filled dot, 1 the struck ring; a swap crossfades
};

} // namespace synth::ui
