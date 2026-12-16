#include "Metronome.h"
#include "MetronomeOptions.h"
#include "TempoMap.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

// Epsilon-tolerant integer-beat scan: a beat position derived from an accumulated sample count can
// land a hair off an exact integer (see BlockTimeInfo's own beatFromSample conversions), so both the
// "is this the start of the scan" and "is this a downbeat" checks tolerate a tiny slop rather than
// silently skipping (or double-firing) a beat that was meant to be exact.
constexpr double kBeatEpsilon = 1.0e-7;

// A beat is always a quarter note regardless of the time signature's notated denominator — same
// convention TimelineTransportBar.cpp / TransportService::getPosition() use, duplicated rather than
// shared for the same reason noted there (a one-line formula, audio-thread-facing here vs. message-
// thread-facing there).
double beatsPerBarFrom(int numerator, int denominator) noexcept {
    const double v = (double)numerator * 4.0 / (double)std::max(1, denominator);
    return v > 0.0 ? v : 4.0;
}

// The smallest integer >= start, tolerant of start already being (within epsilon of) an integer —
// so a range beginning exactly on a beat includes that beat rather than skipping to the next one.
double firstIntegerBeatAtOrAfter(double start) noexcept { return std::ceil(start - kBeatEpsilon); }

bool isWholeBeat(double beat) noexcept { return std::fabs(beat - std::round(beat)) < kBeatEpsilon; }

bool isDownbeat(double beat, double beatsPerBar) noexcept {
    if (!(beatsPerBar > 0.0))
        return false;
    double remainder = std::fmod(beat, beatsPerBar);
    if (remainder < 0.0)
        remainder += beatsPerBar;
    return remainder < kBeatEpsilon || (beatsPerBar - remainder) < kBeatEpsilon;
}

// Beat -> block-relative sample offset, clamped into [baseOffset, lastSample]. Mirrors
// TimelineMidiSourceModule::beatToOffset exactly (same clamp, same reasoning: a locate plus a tempo
// change can make the raw beat distance astronomically large before llround ever sees it).
int beatToOffset(double beat, double rangeStart, double beatsPerSample, int baseOffset, int lastSample) noexcept {
    const double rel = juce::jlimit(-1.0e9, 1.0e9, (beat - rangeStart) / beatsPerSample);
    const std::int64_t offset = (std::int64_t)baseOffset + std::llround(rel);
    return (int)juce::jlimit<std::int64_t>(baseOffset, juce::jmax(baseOffset, lastSample), offset);
}

// One click voice: the pitch of the first beat and of the others, an optional inharmonic second partial, a share of
// noise and how long it rings (to -60 dB). `Beep` is the original click.
struct SoundSpec {
    const char* name;
    double downbeatHz;
    double beatHz;
    double partialRatio;
    float partialMix;
    float noiseMix;
    double decaySeconds;
};

constexpr SoundSpec kSounds[kClickSoundCount] = {
    {"Beep", 1600.0, 1050.0, 0.0, 0.0f, 0.0f, 0.004},
    {"Wood", 900.0, 600.0, 2.76, 0.6f, 0.0f, 0.012},
    {"Tick", 3000.0, 2300.0, 0.0, 0.0f, 0.7f, 0.002},
    {"Soft", 700.0, 520.0, 0.0, 0.0f, 0.0f, 0.015},
};

const SoundSpec& specFor(int sound) noexcept { return kSounds[juce::jlimit(0, kClickSoundCount - 1, sound)]; }

// A cheap deterministic noise source in [-1, 1] (xorshift), so a Tick renders the same every time.
float nextNoise(std::uint32_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return (float)((double)state / 2147483648.0 - 1.0);
}

} // namespace

const char* clickSoundName(ClickSound sound) noexcept { return specFor((int)sound).name; }

void Metronome::setOptions(const MetronomeOptions& options) noexcept {
    volume_.store(juce::jlimit(0.0f, MetronomeOptions::kMaxVolume, options.volume), std::memory_order_relaxed);
    sound_.store(juce::jlimit(0, kClickSoundCount - 1, (int)options.sound), std::memory_order_relaxed);
    accent_.store(options.accentFirstBeat, std::memory_order_relaxed);
    onlyWhileRecording_.store(options.onlyWhileRecording, std::memory_order_relaxed);
    halfBeat_.store(options.halfBeat, std::memory_order_relaxed);
}

MetronomeOptions Metronome::getOptions() const noexcept {
    MetronomeOptions options;
    options.volume = volume_.load(std::memory_order_relaxed);
    options.sound = (ClickSound)sound_.load(std::memory_order_relaxed);
    options.accentFirstBeat = accent_.load(std::memory_order_relaxed);
    options.onlyWhileRecording = onlyWhileRecording_.load(std::memory_order_relaxed);
    options.halfBeat = halfBeat_.load(std::memory_order_relaxed);
    return options;
}

void Metronome::renderVoiceInto(juce::AudioBuffer<float>& buffer, Voice& voice, int fromSample,
                                int numSamplesInBlock) noexcept {
    if (voice.samplesRemaining <= 0 || fromSample >= numSamplesInBlock)
        return;

    const int numChannels = buffer.getNumChannels();
    const int numToRender = std::min(voice.samplesRemaining, numSamplesInBlock - fromSample);

    for (int i = 0; i < numToRender; ++i) {
        float tone = (float)std::sin(voice.phase);
        if (voice.partialMix > 0.0f)
            tone = (tone + voice.partialMix * (float)std::sin(voice.phase2)) / (1.0f + voice.partialMix);
        if (voice.noiseMix > 0.0f)
            tone = (1.0f - voice.noiseMix) * tone + voice.noiseMix * nextNoise(voice.noiseState);
        const float sample = voice.amp * tone;
        const int index = fromSample + i;
        for (int channel = 0; channel < numChannels; ++channel)
            buffer.getWritePointer(channel)[index] += sample;

        voice.phase += voice.phaseInc;
        if (voice.phase > juce::MathConstants<double>::twoPi)
            voice.phase -= juce::MathConstants<double>::twoPi;
        voice.phase2 += voice.phaseInc2;
        if (voice.phase2 > juce::MathConstants<double>::twoPi)
            voice.phase2 -= juce::MathConstants<double>::twoPi;
        voice.amp *= voice.decayMul;
        --voice.samplesRemaining;
    }
}

Metronome::Voice& Metronome::allocateVoice() noexcept {
    int bestIndex = 0;
    int bestRemaining = voices_[0].samplesRemaining;
    for (int i = 0; i < kNumVoices; ++i) {
        if (voices_[i].samplesRemaining <= 0)
            return voices_[i]; // a free slot beats stealing anything
        if (voices_[i].samplesRemaining < bestRemaining) {
            bestRemaining = voices_[i].samplesRemaining;
            bestIndex = i;
        }
    }
    return voices_[bestIndex];
}

void Metronome::startClick(juce::AudioBuffer<float>& buffer, int offset, int numSamplesInBlock, ClickKind kind,
                           double sampleRate) noexcept {
    if (!(sampleRate > 0.0))
        return;

    clickCount_.fetch_add(1, std::memory_order_relaxed);
    Voice& voice = allocateVoice();
    const auto& spec = specFor(sound_.load(std::memory_order_relaxed));
    // With the accent off, beat 1 is a plain beat: the same pitch and level as the others.
    const bool accented = kind == ClickKind::Downbeat && accent_.load(std::memory_order_relaxed);
    const double frequency = accented ? spec.downbeatHz : spec.beatHz;
    const int decaySamples = juce::jmax(1, (int)std::lround(spec.decaySeconds * sampleRate));

    voice.phase = 0.0;
    voice.phaseInc = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    voice.phase2 = 0.0;
    voice.phaseInc2 = voice.phaseInc * spec.partialRatio;
    voice.partialMix = spec.partialMix;
    voice.noiseMix = spec.noiseMix;
    voice.noiseState = 0x9E3779B9u; // the same seed every click, so every click of a sound is identical
    const float level = accented
                            ? kDownbeatAmplitude
                            : (kind == ClickKind::Half ? kOtherBeatAmplitude * kHalfBeatLevel : kOtherBeatAmplitude);
    voice.amp = level * volume_.load(std::memory_order_relaxed);
    // amp * decayMul^decaySamples == amp * 10^(kDecayFloorDb/20) -> decayMul = 10^(kDecayFloorDb / 20 / decaySamples).
    voice.decayMul = (float)std::pow(10.0, kDecayFloorDb / 20.0 / (double)decaySamples);
    voice.samplesRemaining = decaySamples;

    renderVoiceInto(buffer, voice, offset, numSamplesInBlock);
}

void Metronome::scanRange(juce::AudioBuffer<float>& buffer, double rangeStart, double rangeEnd, int baseOffset,
                          double beatsPerSample, double beatsPerBar, int lastSample, int numSamplesInBlock,
                          double sampleRate) noexcept {
    if (!(rangeEnd > rangeStart))
        return;

    const double perBeat = halfBeat_.load(std::memory_order_relaxed) ? 2.0 : 1.0;
    for (double beat = firstIntegerBeatAtOrAfter(rangeStart * perBeat) / perBeat; beat < rangeEnd - kBeatEpsilon;
         beat += 1.0 / perBeat) {
        const int offset = beatToOffset(beat, rangeStart, beatsPerSample, baseOffset, lastSample);
        ClickKind kind = ClickKind::Beat;
        if (!isWholeBeat(beat))
            kind = ClickKind::Half;
        else if (isDownbeat(beat, beatsPerBar))
            kind = ClickKind::Downbeat;
        startClick(buffer, offset, numSamplesInBlock, kind, sampleRate);
    }
}

void Metronome::scanBars(juce::AudioBuffer<float>& buffer, const TempoMapData& map, double rangeStart, double rangeEnd,
                         int baseOffset, double beatsPerSample, int lastSample, int numSamplesInBlock,
                         double sampleRate) noexcept {
    if (!(rangeEnd > rangeStart))
        return;

    const double step = halfBeat_.load(std::memory_order_relaxed) ? 0.5 : 1.0;
    for (auto bar = map.barAtBeat(rangeStart); map.beatOfBar(bar) < rangeEnd - kBeatEpsilon; ++bar) {
        const double barStart = map.beatOfBar(bar);
        const double length = map.segmentAtBar(bar).beatsPerBar();
        for (double inBar = 0.0; inBar < length - kBeatEpsilon; inBar += step) {
            const double beat = barStart + inBar;
            if (beat < rangeStart - kBeatEpsilon || beat >= rangeEnd - kBeatEpsilon)
                continue;
            const auto kind =
                inBar == 0.0 ? ClickKind::Downbeat : (isWholeBeat(inBar) ? ClickKind::Beat : ClickKind::Half);
            startClick(buffer, beatToOffset(beat, rangeStart, beatsPerSample, baseOffset, lastSample),
                       numSamplesInBlock, kind, sampleRate);
        }
    }
}

void Metronome::renderClicks(juce::AudioBuffer<float>& buffer, const BlockTimeInfo& info) noexcept {
    // The count-in's forced click bypasses "only while recording": it is the pre-roll of that very take.
    const bool userWants =
        enabled_.load(std::memory_order_relaxed) &&
        (!onlyWhileRecording_.load(std::memory_order_relaxed) || recording_.load(std::memory_order_relaxed));
    const bool active =
        !muted_.load(std::memory_order_relaxed) && (userWants || forcedOn_.load(std::memory_order_relaxed));
    if (!active) {
        // Fully disabled: touch nothing, including voice state, so a stale ringing voice never
        // resumes with a pop when the metronome is re-enabled later (see DisabledMetronomeIsSilentAndFree).
        for (auto& voice : voices_)
            voice.samplesRemaining = 0;
        return;
    }

    const int numSamples = info.numSamples;
    if (numSamples <= 0 || buffer.getNumChannels() <= 0)
        return;

    // Continue whatever was already ringing from the previous call, from sample 0 — this is what
    // lets a click span a block boundary with no discontinuity.
    for (auto& voice : voices_)
        renderVoiceInto(buffer, voice, 0, numSamples);

    // New crossings only while playing: a paused transport crosses no beats, but the voices above
    // still finish naturally regardless of the playing flag.
    if (!info.playing)
        return;

    const double beatsPerSample = info.beatsPerSample();
    if (!(beatsPerSample > 0.0))
        return;

    const bool barsVary = info.tempoMap != nullptr && info.tempoMap->hasMeterChanges();

    const double beatsPerBar = beatsPerBarFrom(info.timeSigNumerator, info.timeSigDenominator);
    const int lastSample = juce::jmax(0, numSamples - 1);
    const bool wraps = info.loopWrapSample >= 0;

    // Primary range, capped at the loop end when this block wraps — mirrors
    // TimelineMidiSourceModule::emitBlock exactly (info.endPpq is the UNWRAPPED virtual end and
    // would emit beats the transport never actually reaches).
    const auto scan = [&](double start, double end, int baseOffset, double perSample) {
        if (barsVary)
            scanBars(buffer, *info.tempoMap, start, end, baseOffset, perSample, lastSample, numSamples,
                     info.sampleRate);
        else
            scanRange(buffer, start, end, baseOffset, perSample, beatsPerBar, lastSample, numSamples, info.sampleRate);
    };
    scan(info.startPpq, wraps ? info.loopEndPpq : info.endPpq, 0, beatsPerSample);

    if (!wraps)
        return;

    const int wrapOffset = juce::jlimit(0, lastSample, info.loopWrapSample);
    // The wrapped range's end, derived the same way TimelineMidiSourceModule derives it (samples
    // remaining after the wrap, converted to beats) — BlockTimeInfo reports only the FIRST wrap in a
    // block, so a loop shorter than the remainder degrades to "some repeats missing", never a leak.
    const double afterWrap = info.beatsPerSampleAfterWrap();
    const double wrappedRangeEnd = info.loopStartPpq + (double)(numSamples - wrapOffset) * afterWrap;
    scan(info.loopStartPpq, wrappedRangeEnd, wrapOffset, afterWrap);
}

} // namespace synth
