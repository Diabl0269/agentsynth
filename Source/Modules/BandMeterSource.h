#pragma once

#include "Modules/GainReductionMeterSource.h"
#include <array>

/** Live per-band gain telemetry for a multiband dynamics module's card view (the Multiband Compressor).
 *
 *  Same threading contract as GainReductionMeterSource: the audio thread writes, any thread reads, every getter is a
 *  lock-free atomic load. Each band reports two readings, both in positive decibels: how far it is being turned down
 *  right now (cut) and how far it is being turned up (lift). Band 0 is the lowest.
 */
class BandMeterSource {
public:
    static constexpr int kMaxBands = 3;

    virtual ~BandMeterSource() = default;
    virtual int getNumMeterBands() const = 0;
    /** The band's name on the meter ("Low", "Mid", "High"). */
    virtual const char* getMeterBandName(int band) const = 0;
    virtual float getBandCutDb(int band) const = 0;
    virtual float getBandLiftDb(int band) const = 0;
};

namespace synth {

/** The audio-thread half of a BandMeterSource: one hang-and-fall meter per band for each direction. */
class BandMeters {
public:
    /** Audio thread: the block's deepest cut and highest lift of `band`, in decibels (either sign; negative counts 0).
     */
    void push(int band, float cutDb, float liftDb, int numSamples, double sampleRate) noexcept {
        cut_[(size_t)band].push(cutDb, numSamples, sampleRate);
        lift_[(size_t)band].push(liftDb, numSamples, sampleRate);
    }

    /** Audio thread: every meter reads 0 again (bypass, mute, reset). */
    void clear() noexcept {
        for (auto& m : cut_)
            m.clear();
        for (auto& m : lift_)
            m.clear();
    }

    float cut(int band) const noexcept { return cut_[(size_t)band].get(); }
    float lift(int band) const noexcept { return lift_[(size_t)band].get(); }

private:
    std::array<GainReductionMeter, BandMeterSource::kMaxBands> cut_;
    std::array<GainReductionMeter, BandMeterSource::kMaxBands> lift_;
};

} // namespace synth
