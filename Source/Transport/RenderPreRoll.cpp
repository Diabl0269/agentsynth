#include "RenderPreRoll.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth {

namespace {

constexpr double kBeatEps = 1.0e-6;

// The transport's own conversions (PiecewiseTempoMap), so a pre-roll planned here lands on the samples it will play.
std::int64_t sampleFromBeat(const TempoMapData& tempo, double sampleRate, double beat) {
    if (!tempo.hasTempoChanges())
        return (std::int64_t)std::llround(beat * 60.0 * sampleRate / tempo.segment(0).bpm);
    return (std::int64_t)std::llround(tempo.secondsFromBeat(beat) * sampleRate);
}

double beatFromSample(const TempoMapData& tempo, double sampleRate, std::int64_t sample) {
    if (!tempo.hasTempoChanges())
        return (double)sample * tempo.segment(0).bpm / (60.0 * sampleRate);
    return tempo.beatFromSeconds((double)sample / sampleRate);
}

} // namespace

RenderPreRollPlan planRenderPreRoll(const TempoMapData& tempo, const RenderPreRollInput& in) {
    RenderPreRollPlan plan;
    if (!(in.sampleRate > 0.0) || in.blockSize <= 0 || !(in.endBeat > in.startBeat))
        return plan;

    const bool loopCase = in.looping && in.loopEndBeat > in.loopStartBeat &&
                          std::abs(in.startBeat - in.loopStartBeat) <= kBeatEps &&
                          in.endBeat <= in.loopEndBeat + kBeatEps;
    if (!loopCase && !(in.startBeat > kBeatEps))
        return plan;

    const double wrapBeat = loopCase ? in.loopEndBeat : in.startBeat;
    const double fromBeat = loopCase ? in.loopStartBeat : 0.0;
    const std::int64_t wrapSample = sampleFromBeat(tempo, in.sampleRate, wrapBeat);
    const std::int64_t availableSamples = wrapSample - sampleFromBeat(tempo, in.sampleRate, fromBeat);
    const double capDouble = std::floor(in.maxSeconds * in.sampleRate);
    if (!(capDouble >= 1.0) || !(std::abs(wrapBeat) < 1.0e9))
        return plan;
    const std::int64_t capSamples = (std::int64_t)std::min(capDouble, 1.0e12);
    // Whatever the beats and the cap say, a pre-roll is at most kMaxPreRollBlocks long: a hard bound that an overflowed
    // sample count (32-bit long on Windows, a huge beat) cannot turn into a runaway render.
    const std::int64_t hardCapSamples = (std::int64_t)kMaxPreRollBlocks * in.blockSize;
    const std::int64_t blocks = std::min(std::min(availableSamples, capSamples), hardCapSamples) / in.blockSize;
    if (blocks < 1)
        return plan;

    plan.active = true;
    plan.blocks = (int)blocks;
    plan.wrapBeat = wrapBeat;
    plan.loopWrap = loopCase;
    plan.startBeat = beatFromSample(tempo, in.sampleRate, wrapSample - blocks * in.blockSize);
    return plan;
}

bool& renderPreRollEnabledForTest() {
    static bool enabled = true;
    return enabled;
}

void applyRenderPreRoll(StemSessionOptions& session, const TransportDoc& transport, const TempoMapData& tempo,
                        const BounceOptions& options) {
    if (!renderPreRollEnabledForTest())
        return;
    RenderPreRollInput in;
    in.startBeat = options.startBeat;
    in.endBeat = options.endBeat;
    in.looping = transport.loopEnabled;
    in.loopStartBeat = transport.loopStartBeat;
    in.loopEndBeat = transport.loopEndBeat;
    in.sampleRate = options.sampleRate;
    in.blockSize = options.blockSize;
    const auto plan = planRenderPreRoll(tempo, in);
    session.preRollBlocks = plan.blocks;
    session.preRollStartBeat = plan.startBeat;
    session.preRollWrapBeat = plan.wrapBeat;
}

} // namespace synth
