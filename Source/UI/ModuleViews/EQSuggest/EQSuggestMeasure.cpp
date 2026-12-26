#include "EQSuggestMeasure.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kFadeSeconds = 0.06;       // the preview's 20 ms or the solo's 15 ms, and a device block or two
constexpr double kPassSeconds = 0.034;      // one pass of the listening thread
constexpr double kLongestFrame = 0.1;       // a stalled message thread must not give one window seconds of weight
constexpr double kClashSettleSeconds = 1.0; // a clash falls this slowly (ClashSettings::fallSeconds)

double powerOf(float db) { return db <= synth::kSilentBandDb ? 0.0 : std::pow(10.0, (double)db * 0.1); }

float meanDb(double power, double seconds) {
    if (power <= 0.0 || seconds <= 0.0)
        return synth::kSilentBandDb;
    return std::max(synth::kSilentBandDb, (float)(10.0 * std::log10(power / seconds)));
}
} // namespace

void EQSuggestMeasure::restart() {
    const auto seen = serial_;
    *this = {};
    serial_ = seen;
}

double EQSuggestMeasure::heardSeconds() const noexcept { return std::min(heard_, kWantedSeconds); }

void EQSuggestMeasure::add(double dtSeconds, const synth::ListenFrame* own, const synth::ListenFrame* compared,
                           const Bands& curveDb) {
    sinceRestart_ += dtSeconds;
    sinceFrame_ += dtSeconds;
    if (own == nullptr || own->serial == serial_)
        return;
    serial_ = own->serial;
    const double weight = std::min(sinceFrame_, kLongestFrame);
    sinceFrame_ = 0.0;

    const auto& bands = own->edited.bands;
    const double window = bands.binHz > 0.0 ? 1.0 / bands.binHz : 0.0;
    const double settled = kFadeSeconds + window + kPassSeconds;
    sounding_ = own->edited.sounding && window > 0.0 && sinceRestart_ >= settled;
    if (!sounding_ || isDone())
        return;

    binHz_ = bands.binHz;
    heard_ += weight;
    const bool clashSettled = sinceRestart_ >= settled + kClashSettleSeconds;
    if (clashSettled)
        clashHeard_ += weight;
    for (size_t b = 0; b < ownPower_.size(); ++b) {
        ownPower_[b] += weight * powerOf(bands.db[b]);
        curveDb_[b] += weight * (double)curveDb[b];
        if (compared != nullptr)
            stripPower_[b] += weight * powerOf(compared->edited.bands.db[b]);
    }
    if (compared == nullptr)
        return;
    for (const auto& channel : compared->compared) {
        auto& sums = compared_[channel.id];
        for (size_t b = 0; b < sums.power.size(); ++b) {
            sums.power[b] += weight * powerOf(channel.bands.db[b]);
            if (clashSettled)
                sums.clash[b] += weight * (double)channel.clashStrength[b];
        }
    }
}

synth::eq::EqMeasurement EQSuggestMeasure::result() const {
    synth::eq::EqMeasurement mean;
    if (heard_ <= 0.0)
        return mean;
    mean.binHz = binHz_;
    for (size_t b = 0; b < ownPower_.size(); ++b) {
        mean.balanceDb[b] = meanDb(ownPower_[b], heard_);
        mean.editedStripDb[b] = meanDb(stripPower_[b], heard_);
        mean.curveDb[b] = (float)(curveDb_[b] / heard_);
        for (const auto& [id, sums] : compared_) {
            mean.otherDb[b] = std::max(mean.otherDb[b], meanDb(sums.power[b], heard_));
            if (clashHeard_ > 0.0)
                mean.clash[b] = std::max(mean.clash[b], (float)(sums.clash[b] / clashHeard_));
        }
    }
    return mean;
}

} // namespace synth::ui
