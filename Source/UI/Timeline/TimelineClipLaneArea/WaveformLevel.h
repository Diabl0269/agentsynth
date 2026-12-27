// WaveformLevel.h -- how tall a waveform sample is drawn once a clip's gain lifts it past full scale. Up to full scale
// it draws at its own height; above, a logarithmic curve brings the clip's loudest peak to exactly the clip's edge, so
// a boosted wave keeps its shape and stays inside the clip. A picture only: the audio never reads this.
#pragma once

#include <algorithm>
#include <cmath>

namespace synth::ui {

struct WaveformLevel {
    float gain = 1.0f; // the clip gain, linear
    float knee = 1.0f; // the drawn height above which the curve bends, 1 while nothing goes over full scale

    /** For a clip at `gainDb` whose asset's loudest sample is `assetPeak`. At 0 dB and below it changes nothing (the
     *  painter scales the drawn picture instead). */
    static WaveformLevel of(double gainDb, float assetPeak) {
        if (!(gainDb > 0.0))
            return {};
        WaveformLevel level;
        level.gain = (float)std::pow(10.0, gainDb / 20.0);
        const double loudest = (double)level.gain * (double)std::clamp(assetPeak, 0.0f, 1.0f);
        if (!(loudest > 1.0))
            return level;
        // The knee k whose curve k * (1 + ln(x / k)) is 1 at the loudest peak: ln k + 1/k = 1 + ln(loudest). The left
        // side falls as k rises to 1, so a bisection finds the one answer.
        const double target = 1.0 + std::log(loudest);
        double lo = 1.0e-4, hi = 1.0;
        for (int i = 0; i < 48; ++i) {
            const double mid = 0.5 * (lo + hi);
            (std::log(mid) + 1.0 / mid > target ? lo : hi) = mid;
        }
        level.knee = (float)(0.5 * (lo + hi));
        return level;
    }

    /** The drawn height of sample `v`, -1..1, with v's sign. */
    float operator()(float v) const {
        const float x = std::abs(v) * gain;
        const float height = x <= knee ? x : knee * (1.0f + std::log(x / knee));
        return std::copysign(std::min(1.0f, height), v);
    }

    /** True while some of the asset plays above full scale. */
    bool goesOver() const { return knee < 1.0f; }
    /** The drawn height of full scale: what is taller plays above it. */
    float fullScaleHeight() const { return goesOver() ? knee * (1.0f - std::log(knee)) : 1.0f; }
};

} // namespace synth::ui
