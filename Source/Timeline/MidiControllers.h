#pragma once

#include <cstdio>
#include <juce_core/juce_core.h>

// The MIDI controller numbers a clip can draw: their range, resting values and names.
namespace synth {

// 120..127 are channel mode messages (all sound off and friends), never data.
inline constexpr int kMaxClipController = 119;
inline constexpr int kModWheelController = 1;
inline constexpr int kExpressionController = 11;

inline constexpr bool isClipController(int controller) noexcept {
    return controller >= 0 && controller <= kMaxClipController;
}

/** What a receiver holds when nothing has been sent: full volume and expression, centred pan and balance, else 0. */
inline constexpr int controllerDefaultValue(int controller) noexcept {
    switch (controller) {
    case 7:
        return 100;
    case 8:
    case 10:
        return 64;
    case 11:
        return 127;
    default:
        return 0;
    }
}

/** The controller's common name, or empty when it has none. */
inline juce::String controllerName(int controller) {
    switch (controller) {
    case 1:
        return "Mod wheel";
    case 2:
        return "Breath";
    case 4:
        return "Foot pedal";
    case 7:
        return "Volume";
    case 8:
        return "Balance";
    case 10:
        return "Pan";
    case 11:
        return "Expression";
    case 64:
        return "Sustain pedal";
    case 71:
        return "Resonance";
    case 74:
        return "Brightness";
    default:
        return {};
    }
}

/** "CC 1 Mod wheel", or "CC 20" for one with no name. */
inline juce::String controllerTitle(int controller) {
    const auto name = controllerName(controller);
    return "CC " + juce::String(controller) + (name.isEmpty() ? juce::String() : " " + name);
}

} // namespace synth
