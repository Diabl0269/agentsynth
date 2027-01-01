#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <juce_core/juce_core.h>

/**
 * A simple thread-safe circular buffer for visualization.
 * Audio thread pushes samples, GUI thread reads them for rendering.
 */
class VisualBuffer {
public:
    static constexpr int DEFAULT_SIZE = 1024;

    VisualBuffer(int size = DEFAULT_SIZE)
        : bufferSize(size)
        , buffer(size) {
        writePos.store(0);
    }

    /** Pushes a single sample into the circular buffer. Audio thread only (the single writer). A
        module pushing a whole block calls pushBlock / pushConstant instead. */
    void pushSample(float sample) {
        int pos = writePos.load();
        buffer[pos].store(sample, std::memory_order_relaxed);
        writePos.store((pos + 1) % bufferSize);
    }

    /** Pushes `numSamples` samples, oldest first, leaving the ring exactly as that many pushSample
        calls would. Audio thread only (the single writer). */
    void pushBlock(const float* samples, int numSamples) {
        int pos = beginBlock(samples, numSamples);
        for (int i = 0; i < numSamples; ++i) {
            buffer[(size_t)pos].store(samples[i], std::memory_order_relaxed);
            if (++pos == bufferSize)
                pos = 0;
        }
        writePos.store(pos, std::memory_order_release);
    }

    /** Pushes the mid, (left + right) / 2, of two legs: a stereo module's scope shows both of them, so a signal held
        on one leg still draws. Same ring result as pushBlock of that mid. Audio thread only (the single writer). */
    void pushStereoBlock(const float* left, const float* right, int numSamples) {
        const int total = numSamples;
        int pos = beginBlock(left, numSamples);
        right += total - numSamples;
        for (int i = 0; i < numSamples; ++i) {
            buffer[(size_t)pos].store((left[i] + right[i]) * 0.5f, std::memory_order_relaxed);
            if (++pos == bufferSize)
                pos = 0;
        }
        writePos.store(pos, std::memory_order_release);
    }

    /** Feeds a stereo module's scope from its output block: the mid of the left leg (channel 0) and `rightChannel` when
        that is a channel of the block (pass 0 for a joined jack, whose legs are the same signal), else the left leg
        alone. Audio thread only (the single writer). */
    void pushLegs(const float* const* channels, int numChannels, int rightChannel, int numSamples) {
        if (numChannels <= 0)
            return;
        if (rightChannel > 0 && rightChannel < numChannels)
            pushStereoBlock(channels[0], channels[rightChannel], numSamples);
        else
            pushBlock(channels[0], numSamples);
    }

    /** The largest magnitude held in the ring (0 when it would draw nothing). Message thread; reads without a lock. */
    float peakMagnitude() const {
        float peak = 0.0f;
        for (const auto& s : buffer)
            peak = std::max(peak, std::abs(s.load(std::memory_order_relaxed)));
        return peak;
    }

    /** Pushes `value` `numSamples` times: an activity LED's block. Same result as pushBlock. */
    void pushConstant(float value, int numSamples) {
        const float* unused = nullptr;
        int pos = beginBlock(unused, numSamples);
        for (int i = 0; i < numSamples; ++i) {
            buffer[(size_t)pos].store(value, std::memory_order_relaxed);
            if (++pos == bufferSize)
                pos = 0;
        }
        writePos.store(pos, std::memory_order_release);
    }

    /** Copies the current buffer state into a destination buffer for rendering.
     */
    void copyTo(std::vector<float>& dest) const {
        int pos = writePos.load();
        int size = std::min((int)dest.size(), bufferSize);

        for (int i = 0; i < size; ++i) {
            // Read starting from current write position (oldest sample)
            int readIdx = (pos + i) % bufferSize;
            dest[i] = buffer[readIdx].load(std::memory_order_relaxed);
        }
    }

    /** The sample pushed last, sign kept. */
    float latest() const {
        return buffer[(writePos.load(std::memory_order_acquire) + bufferSize - 1) % bufferSize].load(
            std::memory_order_relaxed);
    }

    /** The largest absolute sample in the ring, read in place (no copy, no allocation). */
    float peakAbs() const {
        float peak = 0.0f;
        for (const auto& sample : buffer)
            peak = std::max(peak, std::abs(sample.load(std::memory_order_relaxed)));
        return peak;
    }

    int getSize() const { return bufferSize; }

    /** Message thread: a live view (the scope) read the ring just now; call on each of its repaint ticks. */
    void markWatched() noexcept { watchedAtMs.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed); }
    /** Any thread: a live view read the ring in the last `withinMs`, so a module must keep pushing every block. */
    bool watchedRecently(juce::uint32 withinMs = 250) const noexcept {
        const auto at = watchedAtMs.load(std::memory_order_relaxed);
        return at != 0 && juce::Time::getMillisecondCounter() - at < withinMs;
    }

private:
    // The write position a block starts at. The audio thread is the only writer, so it reads its own
    // position relaxed and publishes it once per block (release) rather than once per sample: a
    // per-sample seq_cst store/load pair costs every module with a scope more than its own DSP. A
    // block longer than the ring skips the samples the ring would overwrite anyway.
    template <typename Ptr>
    int beginBlock(Ptr& samples, int& numSamples) const {
        int pos = writePos.load(std::memory_order_relaxed);
        if (numSamples > bufferSize) {
            const int skipped = numSamples - bufferSize;
            pos = (pos + skipped) % bufferSize;
            if (samples != nullptr)
                samples += skipped;
            numSamples = bufferSize;
        }
        return pos;
    }

    int bufferSize;
    std::vector<std::atomic<float>> buffer;
    std::atomic<int> writePos;
    std::atomic<juce::uint32> watchedAtMs{0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VisualBuffer)
};

// The position of a module's moving marker (an LFO's phase, an envelope stage's progress), published once per audio
// block for the editor to follow between blocks. One lock-free word, so a reader never sees the stage of one block
// with the progress of another. See UI/ModuleViews/CurveEditor/PlayheadFollower.h.

namespace synth {

struct PlayheadSnapshot {
    float position = 0.0f;      // 0..1: LFO phase, or progress inside the envelope stage
    float ratePerSecond = 0.0f; // how fast `position` is advancing (cycles, or stages, per second)
    std::uint8_t publish = 0;   // bumped every block (wraps at 64): unchanged means nothing is being published
    std::uint8_t restart = 0;   // bumped on a retrigger or a new stage (wraps at 64): the position jumped
    std::uint8_t stage = 0;     // envelope stage; 0 for an LFO
};

/** Single writer (the audio thread), any number of readers. Lock-free. */
class AtomicPlayhead {
public:
    void store(const PlayheadSnapshot& s) noexcept { bits_.store(pack(s), std::memory_order_relaxed); }
    PlayheadSnapshot load() const noexcept { return unpack(bits_.load(std::memory_order_relaxed)); }

private:
    static std::uint64_t pack(const PlayheadSnapshot& s) noexcept {
        const auto position = (std::uint64_t)std::lround(std::clamp(s.position, 0.0f, 1.0f) * 65535.0f);
        std::uint32_t rate = 0;
        static_assert(sizeof(rate) == sizeof(s.ratePerSecond));
        std::memcpy(&rate, &s.ratePerSecond, sizeof(rate));
        return ((std::uint64_t)rate << 32) | (position << 16) | ((std::uint64_t)(s.publish & 0x3f) << 10) |
               ((std::uint64_t)(s.restart & 0x3f) << 4) | (std::uint64_t)(s.stage & 0x0f);
    }

    static PlayheadSnapshot unpack(std::uint64_t bits) noexcept {
        PlayheadSnapshot s;
        const auto rate = (std::uint32_t)(bits >> 32);
        std::memcpy(&s.ratePerSecond, &rate, sizeof(rate));
        s.position = (float)((bits >> 16) & 0xffff) / 65535.0f;
        s.publish = (std::uint8_t)((bits >> 10) & 0x3f);
        s.restart = (std::uint8_t)((bits >> 4) & 0x3f);
        s.stage = (std::uint8_t)(bits & 0x0f);
        return s;
    }

    std::atomic<std::uint64_t> bits_{0};
};

} // namespace synth
