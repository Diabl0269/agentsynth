// LoopStretchFile.cpp -- reads a loop, runs stretchLoop on it at the file's own rate and writes a 24-bit WAV copy.
#include "SoundBrowser/LoopStretchFile.h"
#include "SoundBrowser/SoundPreviewPlayer.h"
#include "UserSettings.h"
#include <algorithm>
#include <cmath>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

namespace synth::soundbrowser {

namespace {

constexpr int kBitsPerSample = 24;
// A reversed copy is 32-bit float: no rounding and no clipping, so reversing twice gives the original samples back.
constexpr int kReverseBitsPerSample = 32;

// The name carries the song tempo for the eye and a hash of everything the copy depends on, so two files with one stem
// or one file at two tempos or shifts never share a copy, and an edited source is rendered again.
juce::String cacheName(const juce::File& source, const LoopTarget& target) {
    const auto key = source.getFullPathName() + "|" + juce::String(source.getSize()) + "|" +
                     juce::String(source.getLastModificationTime().toMilliseconds()) + "|" +
                     juce::String(target.fileBpm, 3) + "|" + juce::String(target.songBpm, 3) + "|" +
                     juce::String(target.semitones);
    auto name = source.getFileNameWithoutExtension() + "-" + juce::String(juce::roundToInt(target.songBpm)) + "bpm";
    if (target.semitones != 0)
        name += (target.semitones > 0 ? "+" : "") + juce::String(target.semitones) + "st";
    return name + "-" + juce::String::toHexString(key.hashCode64()).paddedLeft('0', 8).substring(0, 8) + ".wav";
}

bool readWhole(const juce::File& source, juce::AudioBuffer<float>& data, double& rate) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 ||
        (double)reader->lengthInSamples > SoundPreviewPlayer::kMaxSeconds * reader->sampleRate)
        return false;
    const int channels = (int)juce::jmin<unsigned int>(2, reader->numChannels);
    data.setSize(channels, (int)reader->lengthInSamples);
    rate = reader->sampleRate;
    return reader->read(&data, 0, data.getNumSamples(), 0, true, channels > 1);
}

// The window [startSeconds, startSeconds + lengthSeconds) at the file's own rate, at most two channels; the reader
// fills whatever lies past the file's end with silence.
bool readWindow(const juce::File& source, double startSeconds, double lengthSeconds, juce::AudioBuffer<float>& data,
                double& rate) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return false;
    const auto first = (juce::int64)std::llround(startSeconds * reader->sampleRate);
    const auto count = (int)std::llround(lengthSeconds * reader->sampleRate);
    if (count <= 0)
        return false;
    const int channels = (int)juce::jmin<unsigned int>(2, reader->numChannels);
    data.setSize(channels, count);
    rate = reader->sampleRate;
    return reader->read(&data, 0, count, first, true, channels > 1);
}

// The part of [startSeconds, startSeconds + lengthSeconds) the file holds, in samples: first and count (count 0 when
// the window lies past the end).
struct HeldWindow {
    juce::int64 first = 0;
    juce::int64 count = 0;
};
HeldWindow heldWindow(const juce::AudioFormatReader& reader, double startSeconds, double lengthSeconds) {
    const auto first = (juce::int64)std::llround(startSeconds * reader.sampleRate);
    const auto wanted = (juce::int64)std::llround(lengthSeconds * reader.sampleRate);
    const auto count = std::min(wanted, reader.lengthInSamples - first);
    return count > 0 ? HeldWindow{first, count} : HeldWindow{};
}

bool writeWav(const juce::File& file, const juce::AudioBuffer<float>& data, double rate, int bits = kBitsPerSample) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), rate, (unsigned int)data.getNumChannels(), bits, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release(); // the writer owns it now
    return writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples());
}

} // namespace

juce::File stretchedLoopCacheFolder() {
    if (synth::automationUserFolders())
        return synth::userSettingsRootDirectory().getChildFile("Stretched Loops");
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Agent Synth Stretched Loops");
}

juce::File stretchedLoopFile(const juce::File& source, const LoopTarget& target, const juce::File& cacheFolder) {
    if (!target.needsStretch() || !source.existsAsFile())
        return source;
    const auto copy = cacheFolder.getChildFile(cacheName(source, target));
    if (copy.existsAsFile() && copy.getSize() > 0)
        return copy;
    if (!cacheFolder.createDirectory().wasOk())
        return source;

    juce::AudioBuffer<float> data;
    double rate = 0.0;
    if (!readWhole(source, data, rate))
        return source;
    const auto stretched = stretchLoop(data, rate, target.tempoRatio(), (double)target.semitones);

    // Written beside the copy and renamed, so a half-written file is never taken for a finished one.
    const auto partial = copy.withFileExtension("partial");
    const bool written = writeWav(partial, stretched, rate); // the writer closes the file when writeWav returns
    if (!written || !partial.moveFileTo(copy)) {
        partial.deleteFile();
        return source;
    }
    return copy;
}

// With a known tempo only the key is rendered (at the loop's own tempo); the tempo is left to the clip. Without one
// there is nothing to follow, so the copy is what it always was.
TrackLoop loopForTrack(const juce::File& source, const LoopTarget& target, const juce::File& cacheFolder) {
    if (!(target.fileBpm > 0.0) || !(target.songBpm > 0.0))
        return {stretchedLoopFile(source, target, cacheFolder), 0.0};
    auto keyOnly = target;
    keyOnly.songBpm = target.fileBpm;
    return {stretchedLoopFile(source, keyOnly, cacheFolder), target.fileBpm};
}

namespace {
std::map<juce::String, double>& loopTempos() {
    static std::map<juce::String, double> tempos;
    return tempos;
}
} // namespace

void rememberLoopTempo(const juce::File& file, double bpm) {
    if (bpm > 0.0)
        loopTempos()[file.getFullPathName()] = bpm;
    else
        loopTempos().erase(file.getFullPathName());
}

double rememberedLoopTempo(const juce::File& file) {
    const auto it = loopTempos().find(file.getFullPathName());
    return it != loopTempos().end() ? it->second : 0.0;
}

// The clip-stretch path: unlike stretchedLoopFile it reads only a window (a clip may already be trimmed) and writes
// where the caller says, which then imports the copy into the project. Same write-then-rename as above.
bool renderStretchedWindow(const juce::File& source, double startSeconds, double lengthSeconds, double tempoRatio,
                           const juce::File& dest) {
    if (!(tempoRatio > 0.0) || !std::isfinite(tempoRatio) || !(lengthSeconds > 0.0) ||
        lengthSeconds > kMaxStretchWindowSeconds || !(startSeconds >= 0.0) || !source.existsAsFile())
        return false;
    juce::AudioBuffer<float> data;
    double rate = 0.0;
    if (!readWindow(source, startSeconds, lengthSeconds, data, rate))
        return false;
    const auto stretched = stretchLoop(data, rate, tempoRatio, 0.0);
    if (!dest.getParentDirectory().createDirectory().wasOk())
        return false;
    const auto partial = dest.withFileExtension("partial");
    const bool written = writeWav(partial, stretched, rate);
    if (!written || !partial.moveFileTo(dest)) {
        partial.deleteFile();
        return false;
    }
    return true;
}

bool renderReversedWindow(const juce::File& source, double startSeconds, double lengthSeconds, const juce::File& dest) {
    if (!std::isfinite(startSeconds) || !std::isfinite(lengthSeconds) || !(lengthSeconds > 0.0) ||
        lengthSeconds > kMaxReverseWindowSeconds || !(startSeconds >= 0.0) || !source.existsAsFile())
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return false;
    const auto held = heldWindow(*reader, startSeconds, lengthSeconds);
    if (held.count <= 0)
        return false;
    const int channels = (int)juce::jmin<unsigned int>(2, reader->numChannels);
    juce::AudioBuffer<float> data(channels, (int)held.count);
    if (!reader->read(&data, 0, (int)held.count, held.first, true, channels > 1))
        return false;
    for (int channel = 0; channel < channels; ++channel)
        std::reverse(data.getWritePointer(channel), data.getWritePointer(channel) + data.getNumSamples());
    if (!dest.getParentDirectory().createDirectory().wasOk())
        return false;
    const auto partial = dest.withFileExtension("partial");
    const bool written = writeWav(partial, data, reader->sampleRate, kReverseBitsPerSample);
    if (!written || !partial.moveFileTo(dest)) {
        partial.deleteFile();
        return false;
    }
    return true;
}

float windowPeak(const juce::File& source, double startSeconds, double lengthSeconds) {
    if (!std::isfinite(startSeconds) || !std::isfinite(lengthSeconds) || !(lengthSeconds > 0.0) ||
        !(startSeconds >= 0.0) || !source.existsAsFile())
        return -1.0f;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return -1.0f;
    const auto held = heldWindow(*reader, startSeconds, lengthSeconds);
    if (held.count <= 0)
        return -1.0f;
    constexpr int kBlock = 1 << 16;
    const int channels = (int)juce::jmin<unsigned int>(2, reader->numChannels);
    juce::AudioBuffer<float> block(channels, kBlock);
    float peak = 0.0f;
    for (juce::int64 done = 0; done < held.count; done += kBlock) {
        const int n = (int)std::min<juce::int64>(kBlock, held.count - done);
        if (!reader->read(&block, 0, n, held.first + done, true, channels > 1))
            return -1.0f;
        peak = std::max(peak, block.getMagnitude(0, n));
    }
    return peak;
}

} // namespace synth::soundbrowser
