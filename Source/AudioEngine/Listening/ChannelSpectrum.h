#pragma once

#include "ClashDetector.h"
#include "ListenTap.h"
#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <vector>

namespace synth {

/** One tap's spectrum, kept up to date by whoever calls update(): a worker thread, never the message thread's timer.
 *  Used from one thread at a time. */
class ChannelSpectrum {
public:
    /** Log-spaced from 20 Hz to 20 kHz, the points FrequencyGrid::indexToFreq(i, kNumPoints) names. */
    static constexpr int kNumPoints = 512;
    static constexpr float kMinDb = -80.0f;
    static constexpr float kMaxDb = 0.0f;
    static constexpr double kAttackSeconds = 0.010;
    static constexpr double kReleaseSeconds = 0.145;
    /** Longer without a new sample and the sound counts as stopped; a block may be longer than one update. */
    static constexpr double kStoppedSeconds = 0.25;

    explicit ChannelSpectrum(std::shared_ptr<ListenTap> tap);

    /** Reads the tap and moves the levels on by `dtSeconds`. True when it transformed a new window. */
    bool update(double dtSeconds);

    /** Smoothed levels for drawing, kNumPoints of them, kMinDb to kMaxDb. */
    const std::vector<float>& pointsDb() const noexcept { return pointsDb_; }
    /** The newest window's levels, unsmoothed; silent once the sound stops. */
    const BandLevels& bands() const noexcept { return bands_; }
    /** False until a full window has arrived, in silence and after the sound stops. */
    bool isSounding() const noexcept { return sounding_; }

    static float pointHz(int point) noexcept;

private:
    struct Span {
        int first = 0, last = -1; // bins inside the point's own stretch; none when last < first
        int below = 0;
        float frac = 0.0f;
    };
    void prepare(double sampleRate);
    void transform();
    void readPoints(double dtSeconds);
    void readBands();
    void fallSilent(double dtSeconds);

    std::shared_ptr<ListenTap> tap_;
    ListenTap::Cursor cursor_;
    double sampleRate_ = 0.0;
    double sinceFresh_ = 0.0;
    bool sounding_ = false;
    std::unique_ptr<juce::dsp::FFT> fft_;
    std::vector<float> window_, left_, right_;
    std::vector<juce::dsp::Complex<float>> in_, out_;
    std::vector<float> power_;   // per bin, 1 for a full-scale sine
    std::vector<double> summed_; // running total of power_
    std::vector<Span> spans_;
    std::vector<float> magnitude_, pointsDb_;
    BandLevels bands_;
};

} // namespace synth
