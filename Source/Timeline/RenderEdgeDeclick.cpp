#include "RenderEdgeDeclick.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace synth {

bool& renderEdgeFadesEnabledForTest() {
    static bool enabled = true;
    return enabled;
}

float peakAroundSeconds(juce::AudioFormatReader& reader, double seconds, double halfWindowSeconds) {
    const double rate = reader.sampleRate;
    if (!(rate > 0.0) || reader.lengthInSamples <= 0)
        return 0.0f;
    const juce::int64 first = std::max<juce::int64>(0, (juce::int64)std::floor((seconds - halfWindowSeconds) * rate));
    const juce::int64 last =
        std::min<juce::int64>(reader.lengthInSamples, (juce::int64)std::ceil((seconds + halfWindowSeconds) * rate) + 1);
    if (last <= first)
        return 0.0f;
    const int count = (int)(last - first);
    juce::AudioBuffer<float> window((int)std::max<unsigned int>(1u, reader.numChannels), count);
    window.clear();
    reader.read(&window, 0, count, first, true, true);
    float peak = 0.0f;
    for (int ch = 0; ch < window.getNumChannels(); ++ch)
        peak = std::max(peak, window.getMagnitude(ch, 0, count));
    return peak;
}

RenderEdgeFades measureRenderEdgeFades(juce::AudioFormatReader& reader, const TempoMapData& tempo, double startBeat,
                                       double endBeat, double startSeconds, double endSeconds) {
    RenderEdgeFades fades;
    if (peakAroundSeconds(reader, startSeconds, kRenderEdgeWindowSeconds) > kRenderEdgeSilentPeak)
        fades.fadeInBeats =
            tempo.beatFromSeconds(tempo.secondsFromBeat(startBeat) + kRenderEdgeFadeSeconds) - startBeat;
    if (peakAroundSeconds(reader, endSeconds, kRenderEdgeWindowSeconds) > kRenderEdgeSilentPeak)
        fades.fadeOutBeats = endBeat - tempo.beatFromSeconds(tempo.secondsFromBeat(endBeat) - kRenderEdgeFadeSeconds);
    // Two fades never overlap on a clip shorter than both.
    const double half = std::max(0.0, endBeat - startBeat) * 0.5;
    fades.fadeInBeats = std::min(fades.fadeInBeats, half);
    fades.fadeOutBeats = std::min(fades.fadeOutBeats, half);
    return fades;
}

RenderEdgeFades measureRenderEdgeFades(const juce::File& file, const TempoMapData& tempo, double startBeat,
                                       double endBeat, double startSeconds, double endSeconds) {
    juce::WavAudioFormat wav;
    // createReaderFor dereferences its stream, so an unopenable file must never reach it as nullptr.
    auto stream = file.createInputStream();
    if (stream == nullptr)
        return {};
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(stream.release(), true));
    if (reader == nullptr)
        return {};
    return measureRenderEdgeFades(*reader, tempo, startBeat, endBeat, startSeconds, endSeconds);
}

namespace {
std::unique_ptr<juce::AudioFormatReader> openWav(const juce::File& file) {
    juce::WavAudioFormat wav;
    auto stream = file.createInputStream();
    if (stream == nullptr)
        return nullptr;
    return std::unique_ptr<juce::AudioFormatReader>(wav.createReaderFor(stream.release(), true));
}
} // namespace

bool isSilentBetween(const juce::File& file, double fromSeconds, double toSeconds) {
    const auto reader = openWav(file);
    if (reader == nullptr)
        return false;
    const double half = std::max(0.0, toSeconds - fromSeconds) * 0.5;
    // One frame in from each end: an edge's own sample belongs to the range that stops or starts there.
    const double inner = half - 1.0 / reader->sampleRate;
    return !(inner > 0.0) || peakAroundSeconds(*reader, fromSeconds + half, inner) <= kRenderEdgeSilentPeak;
}

bool trimWav(const juce::File& file, double startSeconds, double endSeconds) {
    auto reader = openWav(file);
    if (reader == nullptr)
        return false;
    const auto first = std::max<juce::int64>(0, std::llround(startSeconds * reader->sampleRate));
    const auto last = std::min<juce::int64>(reader->lengthInSamples, std::llround(endSeconds * reader->sampleRate));
    if (last <= first)
        return false;
    juce::TemporaryFile temp(file);
    {
        juce::WavAudioFormat wav;
        auto stream = temp.getFile().createOutputStream();
        if (stream == nullptr)
            return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(
            stream.get(), reader->sampleRate, reader->numChannels, (int)reader->bitsPerSample, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release(); // the writer owns it now
        if (!writer->writeFromAudioReader(*reader, first, last - first))
            return false;
    }
    reader.reset();
    return temp.overwriteTargetFileWithTemporary();
}

} // namespace synth
