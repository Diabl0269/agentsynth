// Tones and noise pushed into a ListenTap in device-sized blocks, shared by the channel listening tests.
#pragma once

#include "AudioEngine/Listening/ListenTap.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::test {

inline constexpr double kTwoPi = 6.283185307179586;

/** One tap fed with a sine; `phase` keeps running, so consecutive calls join up. */
struct TapFeed {
    std::shared_ptr<ListenTap> tap = std::make_shared<ListenTap>();
    double rate = 48000.0;
    double phase = 0.0;

    void silence(int samples, int block = 512) { tone(100.0, 0.0f, samples, block); }

    void tone(double hz, float amplitude, int samples, int block = 512, float rightSign = 1.0f) {
        std::vector<float> left((size_t)block), right((size_t)block);
        for (int done = 0; done < samples;) {
            const int n = std::min(block, samples - done);
            for (int i = 0; i < n; ++i) {
                left[(size_t)i] = amplitude * (float)std::sin(phase);
                right[(size_t)i] = rightSign * left[(size_t)i];
                phase += kTwoPi * hz / rate;
            }
            tap->push(left.data(), right.data(), n, rate);
            done += n;
        }
    }
};

} // namespace synth::test
