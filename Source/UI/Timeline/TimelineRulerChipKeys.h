// The keys and resting values of a tempo flag's fades, shared by the units that start them and the ones that draw them.
// Every fade of a flag is keyed by its change's position, each kind in its own range.
#pragma once

#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include <cstdint>

namespace synth::ui {

constexpr std::int64_t kRampStemKey = std::int64_t(1) << 48;    // the dashed stem's share
constexpr std::int64_t kHoverKey = std::int64_t(1) << 49;       // the hover wash
constexpr std::int64_t kMarkerPlaceKey = std::int64_t(1) << 50; // a marker's place, above every flag's key
// Opacity travels in the colour tween's alpha channel.
constexpr TweenColour kFlagShown{0.0f, 0.0f, 0.0f, 1.0f};
constexpr TweenColour kFlagGone{};

} // namespace synth::ui
