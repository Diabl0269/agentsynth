#pragma once

#include <cstdint>

// How the Drum Kit tells the UI that a pad was struck: one word per pad holding the running hit count and the last
// hit's velocity together, so a reader on any thread never sees one without the other.
namespace synth::drums {

/** The velocity a pad played from the card strikes with. */
inline constexpr float kAuditionVelocity = 0.8f;

/** The word after one more hit at `velocity` (0..1). The count wraps, so compare words for inequality only. */
constexpr std::uint32_t nextPadHit(std::uint32_t word, float velocity) noexcept {
    const float clamped = velocity < 0.0f ? 0.0f : (velocity > 1.0f ? 1.0f : velocity);
    return (((word >> 8) + 1u) << 8) | static_cast<std::uint32_t>(clamped * 127.0f + 0.5f);
}

constexpr std::uint32_t padHitCount(std::uint32_t word) noexcept { return word >> 8; }

constexpr float padHitVelocity(std::uint32_t word) noexcept { return static_cast<float>(word & 0xffu) / 127.0f; }

} // namespace synth::drums
