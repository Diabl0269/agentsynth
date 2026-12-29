#pragma once

#include "PeaksFile.h"
#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <utility>
#include <vector>

namespace synth {

/**
 * One audio take on its way to disk: an SPSC ring the audio thread pushes into, a writer-thread client that
 * drains it into a 32-bit float WAV while accumulating peaks, and the .agpk sidecar written at stop().
 * The Rec Tap (whole mix) and the engine's input recorder (one per armed input) both capture through it.
 *
 * Threads: push() on the audio thread (no allocation, no locks); start()/stop()/copyLivePeaks() on the
 * message thread; the drain on `writerThread`, which the owner provides and must outlive this object.
 */
class TakeCaptureWriter {
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kDefaultRingCapacityFrames = 1 << 17;
    static constexpr int kPeakBucketSize = 256;
    static constexpr int kDrainChunkFrames = 8192;
    /** The take files' sample format: 32 bits makes an IEEE-float WAV, a bit-exact copy of what was captured. */
    static constexpr int kWavBitDepth = 32;
    static juce::String describeTakeFormat() { return "WAV 32-bit float"; }

    /** What a finished take amounts to. `lengthSamples` is exactly the WAV's length; `overran` means samples
     *  were dropped; the capture-start fields are the transport sample of frame 0, valid only when
     *  `captureStartValid` (see RecordTapModule for the full contract). `ok` is about the audio: a take was stopped,
     *  whether or not its peaks file could be written. */
    struct TakeResult {
        bool ok = false;
        juce::int64 lengthSamples = 0;
        bool overran = false;
        bool captureStartValid = false;
        juce::int64 captureStartTimelineSample = 0;
        int captureStartBlockOffset = 0;
        bool writeFailed = false; // the disk refused audio: the file holds only the `lengthSamples` before that
        std::vector<juce::int64> loopToggleFrames; // where the loop went off, on, off...; it counts as on at frame 0
    };
    static constexpr int kMaxLoopToggles = 64; // later ones are not kept

    /** `allocateRingNow` false defers the ring to the first start(), so an idle writer costs no memory. */
    TakeCaptureWriter(juce::TimeSliceThread& writerThread, int ringCapacityFrames = kDefaultRingCapacityFrames,
                      bool allocateRingNow = true);
    ~TakeCaptureWriter();

    /** MESSAGE THREAD. False, changing nothing, while capturing, for a nonsense format, or when the WAV cannot
     *  be opened. */
    bool start(const juce::File& wavFile, const juce::File& peaksFile, double sampleRate, int numChannels);
    /** MESSAGE THREAD. A no-op returning `ok == false` when not capturing. */
    TakeResult stop();

    /** AUDIO THREAD. A null or missing channel records silence; does nothing unless capturing. `loopOn` is whether the
     *  transport loops during this block. */
    void push(const float* const* channels, int numChannels, int numSamples, juce::int64 blockStartTimelineSample,
              bool anchorValid, bool loopOn = true) noexcept;

    /** Any thread except the audio thread: stops pushes for good when `sampleRate` differs from the take's. */
    void latchHaltIfRateDiffers(double sampleRate) noexcept;

    bool isCapturing() const noexcept { return capturing_.load(std::memory_order_acquire); }
    int getCaptureChannels() const noexcept { return captureChannels_.load(std::memory_order_relaxed); }
    juce::int64 getCapturedSamples() const noexcept { return capturedFrames_.load(std::memory_order_relaxed); }
    bool hadOverrun() const noexcept { return overrun_.load(std::memory_order_relaxed); }
    bool wasHaltedByFormatChange() const noexcept { return captureHalted_.load(std::memory_order_acquire); }
    /** False, leaving `timelineSample` untouched, until the first block was captured. */
    bool getCaptureStartTimelineSample(juce::int64& timelineSample) const noexcept;

    /** MESSAGE THREAD. The complete buckets so far this take, channel-interleaved; `out` is replaced. `rmsOut`, when
     * given, gets the matching per-slot RMS values (same length as `out`). */
    void copyLivePeaks(std::vector<std::pair<float, float>>& out, std::vector<float>* rmsOut = nullptr) const;

    /** Test seam: opens the WAV's stream in place of a plain file stream. Set before start(). */
    std::function<std::unique_ptr<juce::OutputStream>(const juce::File&)> openStreamForTest;

private:
    struct WriterClient : public juce::TimeSliceClient {
        explicit WriterClient(TakeCaptureWriter& o)
            : owner(o) {}
        int useTimeSlice() override;
        TakeCaptureWriter& owner;
    };

    void writeToRing(const float* const* channels, int numChannels, int numSamples,
                     juce::int64 blockStartTimelineSample, bool anchorValid, bool loopOn) noexcept;
    void noteLoopState(bool loopOn) noexcept;
    bool drainOnce();
    juce::int64 framesOnDisk() const;
    bool writePeaksFile() const;

    juce::TimeSliceThread& writerThread_;
    const int ringCapacityFrames_;
    juce::AbstractFifo ring_;
    std::vector<float> ringStorage_;
    juce::AudioBuffer<float> drainScratch_;

    std::atomic<bool> capturing_{false};
    std::atomic<int> pushesInFlight_{0};
    std::atomic<bool> overrun_{false};
    std::atomic<juce::int64> capturedFrames_{0};
    std::atomic<juce::int64> writtenFrames_{0};
    std::atomic<int> captureChannels_{kMaxChannels};
    std::atomic<double> captureSampleRate_{0.0};
    std::atomic<bool> captureHalted_{false};
    std::atomic<bool> captureStartValid_{false};
    std::atomic<juce::int64> captureStartTimelineSample_{0};
    std::atomic<int> captureStartBlockOffset_{0};
    std::array<std::atomic<juce::int64>, kMaxLoopToggles> loopToggles_{};
    std::atomic<int> loopToggleCount_{0};
    std::atomic<bool> writeFailed_{false};

    juce::File wavFile_;
    juce::int64 wavHeaderBytes_ = 0;
    juce::File peaksFile_;
    std::unique_ptr<juce::AudioFormatWriter> writer_;
    mutable juce::CriticalSection peaksLock_;
    PeaksFile::Accumulator peaksAccumulator_{kPeakBucketSize, kMaxChannels};
    WriterClient writerClient_{*this};

    JUCE_DECLARE_NON_COPYABLE(TakeCaptureWriter)
};

} // namespace synth
