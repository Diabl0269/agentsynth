#pragma once

#include <algorithm>

namespace synth {

/** The Render cores setting (Settings > Audio): 0 is Auto, n >= 1 renders on n cores (n - 1 workers beside the audio
 *  thread). Auto takes every core but one, at most kAutoRenderCores. A number is
 *  never capped below the machine's own core count (no fixed ceiling: the engine holds a vector of workers). */
inline constexpr int kAutoRenderCores = 4;
inline constexpr int kDefaultRenderCores = 0; // Auto
inline int trackWorkersFor(int renderCores, int machineCores) noexcept {
    const int cores = std::max(1, machineCores);
    const int wanted = renderCores <= 0 ? std::min(kAutoRenderCores, cores - 1) : std::min(renderCores, cores);
    return std::max(0, wanted - 1);
}

} // namespace synth
