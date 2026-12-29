#include "MainComponent/MakeASoundSlices.h"

#include "Modules/SamplerModule.h"
#include <algorithm>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace synth::makeasound {

namespace {

constexpr float kSilent = 1.0e-5f;           // the Sampler's own "this voice has gone quiet" peak
constexpr double kLongSilenceSeconds = 0.45; // under the 0.5 s the Sampler waits before it ends a quiet voice
constexpr int kOnsetHop = 256;
constexpr int kOnsetHistoryHops = 4;
constexpr float kOnsetRise = 2.8f; // about +9 dB over the last few hops
constexpr float kOnsetFloor = 0.02f;
constexpr double kMinOnsetGapSeconds = 0.08;
constexpr double kMinSliceSeconds = 0.03;
constexpr double kPreviewGapSeconds = 0.12;
// The Sampler sums its voices 9 dB down (SamplerInstrumentPlayer); each slice's region gives it back.
constexpr float kSliceVolumeDb = 9.0f;

float frameLevel(const juce::AudioBuffer<float>& audio, std::int64_t frame) {
    float level = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        level = std::max(level, std::abs(audio.getSample(ch, (int)frame)));
    return level;
}

// Where sound comes back after a long silence, set back by the blend so the attack lands on silence.
std::vector<std::int64_t> resumePoints(const juce::AudioBuffer<float>& audio, double sampleRate) {
    const auto longest = (std::int64_t)(kLongSilenceSeconds * sampleRate);
    std::vector<std::int64_t> points;
    std::int64_t quiet = 0;
    for (std::int64_t i = 0; i < audio.getNumSamples(); ++i) {
        if (frameLevel(audio, i) < kSilent) {
            ++quiet;
            continue;
        }
        if (quiet >= longest)
            points.push_back(i - kBlendFrames);
        quiet = 0;
    }
    return points;
}

bool isSilent(const juce::AudioBuffer<float>& audio, const Slice& slice) {
    for (auto i = slice.start; i < slice.end; ++i)
        if (frameLevel(audio, i) >= kSilent)
            return false;
    return true;
}

// Sorted cuts inside the file, none closer than `minLength` to the one before it or to either end.
std::vector<std::int64_t> spacedCuts(std::vector<std::int64_t> cuts, std::int64_t total, std::int64_t minLength) {
    std::sort(cuts.begin(), cuts.end());
    std::vector<std::int64_t> out;
    std::int64_t last = 0;
    for (const auto cut : cuts)
        if (cut - last >= minLength && total - cut >= minLength) {
            out.push_back(cut);
            last = cut;
        }
    return out;
}

void joinToFit(std::vector<Slice>& slices) {
    while ((int)slices.size() > kMaxSlices) {
        size_t best = 0;
        for (size_t i = 1; i + 1 < slices.size(); ++i)
            if (slices[i + 1].end - slices[i].start < slices[best + 1].end - slices[best].start)
                best = i;
        slices[best].end = slices[best + 1].end;
        slices.erase(slices.begin() + (std::ptrdiff_t)best + 1);
    }
}

} // namespace

bool readSound(const juce::File& file, juce::AudioBuffer<float>& audio, double& sampleRate) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 0x7fffffff)
        return false;
    audio.setSize((int)reader->numChannels, (int)reader->lengthInSamples);
    sampleRate = reader->sampleRate;
    return reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
}

bool writeSound(const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate) {
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions()
                             .withSampleRate(sampleRate)
                             .withNumChannels(audio.getNumChannels())
                             .withBitsPerSample(24);
    const auto writer = wav.createWriterFor(stream, options);
    return writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

std::vector<std::int64_t> findOnsets(const juce::AudioBuffer<float>& audio, double sampleRate) {
    const auto minGap = (std::int64_t)(kMinOnsetGapSeconds * sampleRate);
    std::vector<float> history;
    std::vector<std::int64_t> onsets;
    std::int64_t last = 0;
    for (std::int64_t start = 0; start + kOnsetHop <= audio.getNumSamples(); start += kOnsetHop) {
        float peak = 0.0f;
        for (auto i = start; i < start + kOnsetHop; ++i)
            peak = std::max(peak, frameLevel(audio, i));
        if ((int)history.size() == kOnsetHistoryHops) {
            float before = 0.0f;
            for (const auto value : history)
                before += value / (float)kOnsetHistoryHops;
            if (peak > kOnsetFloor && peak > before * kOnsetRise && start - last >= minGap) {
                onsets.push_back(start);
                last = start;
            }
            history.erase(history.begin());
        }
        history.push_back(peak);
    }
    return onsets;
}

std::vector<Slice> planSlices(const juce::AudioBuffer<float>& audio, double sampleRate,
                              const std::vector<std::int64_t>& edges, const std::vector<std::int64_t>& fallback) {
    const auto total = (std::int64_t)audio.getNumSamples();
    if (total <= 0 || sampleRate <= 0.0)
        return {};
    auto cuts = edges;
    if (cuts.empty())
        cuts = findOnsets(audio, sampleRate);
    if (cuts.empty())
        cuts = fallback;
    const auto resumes = resumePoints(audio, sampleRate);
    cuts.insert(cuts.end(), resumes.begin(), resumes.end());
    cuts = spacedCuts(std::move(cuts), total, (std::int64_t)(kMinSliceSeconds * sampleRate));
    cuts.push_back(total);

    std::vector<Slice> slices;
    std::int64_t start = 0;
    for (const auto end : cuts) {
        const Slice slice{start, end};
        if (!isSilent(audio, slice))
            slices.push_back(slice);
        start = end;
    }
    joinToFit(slices);
    return slices;
}

juce::AudioBuffer<float> sliceAudio(const juce::AudioBuffer<float>& audio, const Slice& slice) {
    const auto length = (int)(slice.end - slice.start);
    juce::AudioBuffer<float> out(audio.getNumChannels(), length + kBlendFrames);
    out.clear();
    const auto available = std::min(out.getNumSamples(), audio.getNumSamples() - (int)slice.start);
    for (int ch = 0; ch < out.getNumChannels(); ++ch)
        out.copyFrom(ch, 0, audio, ch, (int)slice.start, available);
    return out;
}

juce::AudioBuffer<float> previewSlices(const juce::AudioBuffer<float>& audio, const std::vector<Slice>& slices,
                                       double sampleRate) {
    const auto gap = (int)(kPreviewGapSeconds * sampleRate);
    int total = 0;
    for (const auto& slice : slices)
        total += (int)(slice.end - slice.start) + gap;
    juce::AudioBuffer<float> out(audio.getNumChannels(), total);
    out.clear();
    int at = 0;
    for (const auto& slice : slices) {
        const auto length = (int)(slice.end - slice.start);
        const int fade = std::min(kBlendFrames, length / 2);
        for (int ch = 0; ch < out.getNumChannels(); ++ch) {
            out.copyFrom(ch, at, audio, ch, (int)slice.start, length);
            out.applyGainRamp(ch, at, fade, 0.0f, 1.0f);
            out.applyGainRamp(ch, at + length - fade, fade, 1.0f, 0.0f);
        }
        at += length + gap;
    }
    return out;
}

bool configureSliceSampler(SamplerModule& sampler, const juce::StringArray& files, double sampleRate) {
    if (files.isEmpty() || files.size() > kMaxSlices || sampleRate <= 0.0 || !sampler.loadInstrumentFromFiles(files))
        return false;
    auto regions = sampler.getInstrumentRegions();
    if ((int)regions.size() != files.size())
        return false;
    for (auto& region : regions) {
        const int index = files.indexOf(region.samplePath);
        if (index < 0)
            return false;
        region.loKey = region.hiKey = region.rootKey = kFirstSliceKey + index;
        region.loVel = 1;
        region.hiVel = 127;
        region.seqLength = region.seqPosition = 1;
        region.tuneCents = 0.0f;
        region.volumeDb = kSliceVolumeDb;
        region.loop = synth::sampler::RegionSpec::Loop::OneShot;
        region.loopStart = region.loopEnd = -1;
        region.releaseTrigger = false;
    }
    if (!sampler.editInstrumentRegions(regions))
        return false;
    const auto set = [&sampler](const juce::String& id, float value) {
        if (auto* param = findParameterByID(&sampler, id))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set("attack", (float)(kBlendFrames / sampleRate));
    set("level", 1.0f);
    return true;
}

} // namespace synth::makeasound
