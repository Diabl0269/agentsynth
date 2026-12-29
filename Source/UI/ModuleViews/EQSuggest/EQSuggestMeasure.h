// EQSuggestMeasure.h -- adds up what a Suggest in the EQ window hears until enough of it has sounded. No UI, no module.
// docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include "AudioEngine/Listening/ChannelListener.h"
#include "Modules/FX/ParametricEQ/ParametricEQSuggest.h"
#include <map>

namespace synth::ui {

class EQSuggestMeasure {
public:
    using Bands = synth::eq::EqMeasurement::Bands;
    static constexpr double kWantedSeconds = 8.0;

    /** Starts over. What is still on its way (a preview or a solo fading out, windows that hold some of it) is left
     *  out first. */
    void restart();

    /** `own` is the EQ's finished output, `compared` the frame of the ticked tracks (null without any), `curveDb` what
     *  the EQ's bands do now. A frame seen before only passes the time. */
    void add(double dtSeconds, const synth::ListenFrame* own, const synth::ListenFrame* compared, const Bands& curveDb);

    /** Seconds of sound so far, kWantedSeconds at most. */
    double heardSeconds() const noexcept;
    bool isDone() const noexcept { return heard_ >= kWantedSeconds; }
    /** The newest frame sounds, and nothing from before restart() is left in it. */
    bool isSounding() const noexcept { return sounding_; }

    /** The averages, by value. */
    synth::eq::EqMeasurement result() const;

private:
    using Sums = std::array<double, synth::kNumListenBands>;
    struct Compared {
        Sums power{}, clash{};
    };

    double sinceRestart_ = 0.0, sinceFrame_ = 0.0;
    double heard_ = 0.0, clashHeard_ = 0.0;
    std::uint64_t serial_ = 0;
    bool sounding_ = false;
    double binHz_ = 0.0;
    Sums ownPower_{}, stripPower_{}, curveDb_{};
    std::map<juce::String, Compared> compared_;
};

} // namespace synth::ui
