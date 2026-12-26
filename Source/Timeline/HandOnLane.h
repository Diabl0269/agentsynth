#pragma once

namespace synth {

// A user's hand on a playing Read lane's parameter, as AutomationRecorder::handOnLane reports it. Read from the
// audio thread's own state (HandSlots), so what is drawn is what is heard. Message thread.
struct HandOnLane {
    enum class Phase {
        None,
        Held,    // the hand is on it
        Waiting, // it let go; the lane has not taken over yet
        Gliding  // the sound is easing back to the lane
    };
    Phase phase = Phase::None;
    double value = 0.0;      // what the parameter is at now, in the lane's own units
    float glideLeft = 1.0f;  // Gliding: 1 at its start, 0 at its end
    bool valueKnown = false; // `value` was read just now; true with Phase::None too, while the lane has a parameter
};

} // namespace synth
