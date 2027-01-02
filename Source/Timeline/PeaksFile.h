#pragma once

#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <utility>
#include <vector>

namespace synth {

/**
 * @brief The ONE place that knows the ".agpk" waveform-peaks sidecar format.
 *
 * `RecordTapModule` (`Source/Modules/RecordTapModule.h/.cpp`) originated this format and wrote it
 * inline; this class is that logic factored out so a second consumer — `TimelineClipLaneArea`'s
 * clip-waveform painter — can read it without depending on the recorder, and so a future writer
 * (an offline bounce, an imported-file peaks cache) has the same single implementation to call
 * rather than a second copy of the bucket math.
 *
 * ### On-disk format (binary, LITTLE-ENDIAN throughout — unchanged from RecordTapModule's original)
 *
 *     offset  size  field
 *     0       4     magic, the ASCII bytes 'A','G','P','K'
 *     4       4     uint32  version           (currently 2; 1 is still read)
 *     8       4     uint32  bucketSize        (source samples per bucket, currently 256)
 *     12      4     uint32  numChannels
 *     16      ...   per bucket, per channel: float32 min, float32 max, and (version 2 only) float32 rms
 *
 * `rms` is the bucket's root-mean-square; a version 1 file has none (see PeaksFile.cpp).
 *
 * A bucket covers `bucketSize` SOURCE SAMPLES PER CHANNEL. The bucket count is
 * `ceil(lengthSamples / bucketSize)` — the final bucket is short rather than padded, and its
 * min/max cover only the samples that actually exist. A take of zero samples writes a header and
 * no buckets. `read()` cannot tell a short final bucket from a full one (that information is the
 * WAV's sample count, not this file's) — it only enforces the file's own STRUCTURE: every
 * recorded (min,max) pair belongs to some bucket, and every bucket has exactly `numChannels`
 * pairs. A short final bucket is therefore not something a reader ever "rejects"; it is simply a
 * bucket like any other, covering fewer source samples than the rest.
 */
class PeaksFile {
public:
    /** One fully-parsed (or about-to-be-written) .agpk file, in memory. `buckets` is
     *  CHANNEL-INTERLEAVED PER BUCKET, exactly the file's own byte order: for a stereo file,
     *  `buckets[2*i]` is bucket `i`'s channel-0 (min,max) and `buckets[2*i+1]` is its channel-1
     *  (min,max). `buckets.size()` is always a whole multiple of `numChannels`. */
    struct Data {
        int bucketSize = 0;
        int numChannels = 0;
        std::vector<std::pair<float, float>> buckets;
        /** One RMS value per `buckets` slot (same order), or EMPTY for a version 1 file / data without RMS. */
        std::vector<float> rms;
        /** The audio file's sample rate (0 = unknown); in-memory only, filled by the caller, never read from .agpk. */
        double sampleRate = 0.0;
        /** The loudest |sample| in `buckets`; in-memory only, filled by the caller (loudestOf), never read from .agpk.
         */
        float loudest = 0.0f;
    };

    static float loudestOf(const Data& data) noexcept;

    /** Peaks-file magic and version — format, not implementation detail. Bit-identical to the
     *  values `RecordTapModule` originally defined (`kPeaksMagic`/`kPeaksVersion`), which now
     *  alias these so every file this build has ever written still parses. */
    static constexpr std::uint32_t kMagic = 0x4b475041u; // 'A','G','P','K' little-endian
    static constexpr std::uint32_t kVersion = 2;
    static constexpr std::uint32_t kVersionNoRms = 1;

    /** Hard cap on a .agpk file's size, checked BEFORE the file is loaded into memory. A sidecar
     *  this large cannot be a real peaks file for any take this app would ever record (256 source
     *  samples/bucket * 2 floats * N channels), so it is rejected as cheaply as a bad magic rather
     *  than allocated first and discovered to be garbage afterwards. */
    static constexpr std::int64_t kMaxFileBytes = 64 * 1024 * 1024;

    /** Parses an .agpk file into `out`. Returns false — and leaves `out` untouched — on: a
     *  missing/unopenable file, a file over `kMaxFileBytes`, a bad magic or an unsupported version,
     *  a zero bucketSize or numChannels, or a payload whose byte count isn't a whole number of
     *  (min,max[,rms]) slots forming whole buckets (garbage/truncated). Accepts versions 1 and 2. Tolerant of a short
     * FINAL bucket in the musical sense (see the class comment) — that is not a structural defect, so it is never a
     * rejection reason. */
    static bool read(const juce::File& file, Data& out);

    /** Writes a complete .agpk file in one shot: the header, then `data.buckets` verbatim in
     *  file order. Creates parent directories if missing; truncates/overwrites an existing file.
     *  Returns false on any I/O failure or if `data.bucketSize`/`data.numChannels` is <= 0. */
    static bool write(const juce::File& file, const Data& data);

    /** Folds buckets into `numColumns` (min,max) pairs, every bucket kept (see PeaksFile.cpp). */
    static std::vector<std::pair<float, float>> aggregateToColumns(const std::vector<std::pair<float, float>>& buckets,
                                                                   int numChannels, int firstBucket, int bucketCount,
                                                                   int numColumns);

    /** RMS twin of aggregateToColumns; `rms` is `Data::rms` (empty in, empty out). */
    static std::vector<float> aggregateRmsToColumns(const std::vector<float>& rms, int numChannels, int firstBucket,
                                                    int bucketCount, int numColumns);

    /** Like aggregateToColumns, but with fewer buckets than columns the outline is linearly interpolated between bucket
     *  centres instead of repeating a bucket (no flat steps when zoomed in). Identical to it otherwise. Only the
     *  columns [firstWanted, firstWanted + numWanted) are returned (numWanted below 0: all from firstWanted). */
    static std::vector<std::pair<float, float>> smoothToColumns(const std::vector<std::pair<float, float>>& buckets,
                                                                int numChannels, int firstBucket, int bucketCount,
                                                                int numColumns, int firstWanted = 0,
                                                                int numWanted = -1);

    /** RMS twin of smoothToColumns. */
    static std::vector<float> smoothRmsToColumns(const std::vector<float>& rms, int numChannels, int firstBucket,
                                                 int bucketCount, int numColumns, int firstWanted = 0,
                                                 int numWanted = -1);

    /** Exact per-column results from raw samples (see PeaksFile.cpp for the column span and channel fold). */
    struct SampleColumns {
        std::vector<std::pair<float, float>> minMax;
        std::vector<float> rms;
    };
    /** `block` holds file samples from `blockStart`; column x starts at `firstColumnStartSample + x *
     * samplesPerColumn`. */
    static SampleColumns sampleColumns(const juce::AudioBuffer<float>& block, std::int64_t blockStart,
                                       double firstColumnStartSample, double samplesPerColumn, int numColumns);

    /** sampleColumns at uneven positions: column x covers the file samples from edges[x] to edges[x + 1]. */
    static SampleColumns sampleColumnsBetween(const juce::AudioBuffer<float>& block, std::int64_t blockStart,
                                              const std::vector<double>& edges);

    /** Peak columns at uneven positions, for a waveform whose time does not run evenly: column x covers the buckets
     *  from edges[x] to edges[x + 1] (fractional indices into the whole file). A column of a bucket or more folds every
     *  bucket it touches, a narrower one blends the two bucket centres around its middle, and one past the data is
     *  silent. */
    static std::vector<std::pair<float, float>> columnsBetween(const std::vector<std::pair<float, float>>& buckets,
                                                               int numChannels, const std::vector<double>& edges);
    /** RMS twin of columnsBetween. */
    static std::vector<float> rmsBetween(const std::vector<float>& rms, int numChannels,
                                         const std::vector<double>& edges);

    /** Reads `numSamples` frames (all channels, silence past the end) from `startSample`; false if unreadable. */
    static bool readAudioSamples(const juce::File& audioFile, std::int64_t startSample, int numSamples,
                                 juce::AudioBuffer<float>& out);

    /** Peaks of an already-written audio file (a render), bucketed like a take's; false if unreadable or unwritable. */
    static bool writeForAudioFile(const juce::File& audioFile, const juce::File& peaksFile, int bucketSize);

    /**
     * @brief Incremental bucket accumulation — the math `RecordTapModule`'s drain step used to do
     *        inline (`accumulatePeaks`/`flushPartialBucket`), factored out so there is exactly one
     *        implementation of "turn a stream of sample chunks into (min,max) buckets".
     *
     * NOT thread-safe by itself: an owner that reads `getData()` from one thread while another
     * calls `addSamples()`/`flushPartial()` must supply its own lock (see
     * `RecordTapModule::copyLivePeaks()`, which is exactly that owner).
     */
    class Accumulator {
    public:
        /** `bucketSize`/`numChannels` are clamped to >= 1 — matching RecordTapModule's own
         *  `jlimit` clamps on the values it used to store directly. */
        Accumulator(int bucketSize, int numChannels);

        /** Consumes one chunk of already-de-interleaved audio (channel 0..numChannels-1, `chunk`
         *  may carry MORE channels than this accumulator was built with — only the leading
         *  `numChannels` are read, mirroring RecordTapModule's own capture-channel clamp).
         *  Updates the in-progress bucket's per-channel min/max and flushes it to `data_.buckets`
         *  every time `bucketSize` samples have been seen. */
        void addSamples(const juce::AudioBuffer<float>& chunk, int numFrames);

        /** Flushes whatever has accumulated into the in-progress bucket, even if it is short of
         *  `bucketSize` samples — the short-final-bucket rule the class comment documents. A
         *  no-op if nothing has been seen since construction or the last flush (never emits an
         *  empty bucket). */
        void flushPartial();

        /** Empties `data_.buckets` and the in-progress bucket, keeping the same bucketSize/
         *  numChannels — what a fresh take needs without reconstructing the accumulator (and
         *  without losing whatever numChannels this take actually needs, which can differ from
         *  the previous one). */
        void reset();

        const Data& getData() const noexcept { return data_; }

    private:
        int bucketSize_;
        int numChannels_;
        Data data_;
        int bucketFill_ = 0;
        std::vector<float> bucketMin_;
        std::vector<float> bucketMax_;
        std::vector<double> bucketSumSquares_;
    };

private:
    PeaksFile() = delete;
};

} // namespace synth
