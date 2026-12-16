// The metronome's options, checked by render and not by ear: each test renders synth::Metronome's own output at
// 48 kHz, 120 BPM (24000 samples a beat) and measures it. No engine and no device are involved: the generator is
// driven with hand-built BlockTimeInfo blocks, so any energy measured is the click itself.

#include "Transport/Metronome.h"
#include "Transport/MetronomeOptions.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace {

using synth::BlockTimeInfo;
using synth::ClickSound;
using synth::Metronome;
using synth::MetronomeOptions;

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kOptSamplesPerBeat = 24000; // 120 BPM

BlockTimeInfo optionsInfo(double startPpq, bool playing = true, const synth::TempoMapData* map = nullptr) {
    BlockTimeInfo info;
    info.tempoMap = map;
    info.sampleRate = kRate;
    info.bpm = 120.0;
    info.playing = playing;
    info.startPpq = startPpq;
    info.numSamples = kBlock;
    info.endPpq = startPpq + (double)kBlock * info.beatsPerSample();
    return info;
}

// Renders `beats` beats from beat 0 and returns the left channel. `between` runs before each block (a live change).
std::vector<float> renderBeats(Metronome& metronome, double beats, bool playing = true,
                               const std::function<void(int)>& between = {}, const synth::TempoMapData* map = nullptr) {
    std::vector<float> out;
    const int blocks = (int)std::floor(beats * kOptSamplesPerBeat / kBlock); // stops short of the next beat
    double ppq = 0.0;
    for (int block = 0; block < blocks; ++block) {
        if (between)
            between(block);
        juce::AudioBuffer<float> buffer(2, kBlock);
        buffer.clear();
        const auto info = optionsInfo(ppq, playing, map);
        metronome.renderClicks(buffer, info);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kBlock);
        if (playing)
            ppq = info.endPpq;
    }
    return out;
}

float peakIn(const std::vector<float>& audio, int from, int to) {
    float peak = 0.0f;
    for (int i = from; i < to && i < (int)audio.size(); ++i)
        peak = std::max(peak, std::fabs(audio[(size_t)i]));
    return peak;
}

// The 2 ms after beat `beat`, the length of the longest click's attack: one click's worth of samples.
std::vector<float> clickAt(const std::vector<float>& audio, double beat) {
    const int from = (int)std::lround(beat * kOptSamplesPerBeat);
    return {audio.begin() + from, audio.begin() + std::min((int)audio.size(), from + 2000)};
}

void turnOn(Metronome& metronome, const MetronomeOptions& options = {}) {
    metronome.setOptions(options);
    metronome.setEnabled(true);
}

} // namespace

TEST(MetronomeOptionsTest, VolumeScalesTheClickPeaksAndZeroIsSilent) {
    float peaks[3] = {};
    const float volumes[3] = {1.0f, 0.5f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        Metronome metronome;
        MetronomeOptions options;
        options.volume = volumes[i];
        turnOn(metronome, options);
        peaks[i] = peakIn(renderBeats(metronome, 2.0), 0, 2 * kOptSamplesPerBeat);
    }
    EXPECT_GT(peaks[0], 0.2f);
    EXPECT_NEAR(peaks[1] / peaks[0], 0.5f, 0.02f);
    EXPECT_EQ(peaks[2], 0.0f);
}

TEST(MetronomeOptionsTest, AVolumeChangedWhileItPlaysIsHeardOnTheNextBeat) {
    Metronome metronome;
    turnOn(metronome);
    const int dropAtBlock = kOptSamplesPerBeat / kBlock + 2; // just after beat 1's click has rung out
    const auto audio = renderBeats(metronome, 3.0, true, [&](int block) {
        if (block == dropAtBlock) {
            MetronomeOptions quiet;
            quiet.volume = 0.25f;
            metronome.setOptions(quiet);
        }
    });
    const float beforeDrop = peakIn(audio, kOptSamplesPerBeat, kOptSamplesPerBeat + 600);
    const float afterDrop = peakIn(audio, 2 * kOptSamplesPerBeat, 2 * kOptSamplesPerBeat + 600);
    EXPECT_NEAR(afterDrop / beforeDrop, 0.25f, 0.02f);
}

TEST(MetronomeOptionsTest, AccentOnMakesBeatOneDifferentAndAccentOffMakesItEqualToTheOthers) {
    for (const bool accent : {true, false}) {
        Metronome metronome;
        MetronomeOptions options;
        options.accentFirstBeat = accent;
        turnOn(metronome, options);
        const auto audio = renderBeats(metronome, 4.0);
        const auto first = clickAt(audio, 0.0);
        const auto second = clickAt(audio, 1.0);
        ASSERT_EQ(first.size(), second.size());
        float biggestGap = 0.0f;
        for (size_t i = 0; i < first.size(); ++i)
            biggestGap = std::max(biggestGap, std::fabs(first[i] - second[i]));
        if (accent) {
            EXPECT_GT(peakIn(first, 0, 2000), peakIn(second, 0, 2000) * 1.2f);
            EXPECT_GT(biggestGap, 0.05f);
        } else {
            EXPECT_LT(biggestGap, 1.0e-6f) << "beat 1 must equal the other beats";
        }
    }
}

TEST(MetronomeOptionsTest, HalfBeatDoublesTheClicksAndTheExtraOnesAreSofter) {
    Metronome plain;
    turnOn(plain);
    const auto plainAudio = renderBeats(plain, 4.0);
    EXPECT_EQ(plain.getClickCount(), 4u);

    Metronome halves;
    MetronomeOptions options;
    options.halfBeat = true;
    turnOn(halves, options);
    const auto halfAudio = renderBeats(halves, 4.0);
    EXPECT_EQ(halves.getClickCount(), 8u);

    // A click sits half a beat after the first, and it is quieter than the plain beat after it.
    const int halfBeat = kOptSamplesPerBeat / 2;
    const float betweenBeats = peakIn(halfAudio, halfBeat, halfBeat + 600);
    const float onBeat = peakIn(halfAudio, kOptSamplesPerBeat, kOptSamplesPerBeat + 600);
    EXPECT_GT(betweenBeats, 0.02f);
    EXPECT_LT(betweenBeats, onBeat * 0.8f);
    // The plain render has nothing there.
    EXPECT_LT(peakIn(plainAudio, halfBeat + 3000, kOptSamplesPerBeat - 100), 1.0e-6f);
}

TEST(MetronomeOptionsTest, HalfBeatsAlsoClickWhenTheMeterChanges) {
    // Four beats of 4/4, then bars of 3/4: the scan that walks bars steps in halves too.
    synth::TempoChangeList changes;
    changes.items[0] = {1, 0.0, 3, 4};
    changes.count = 1;
    const synth::TempoMapData map(120.0, 4, 4, changes);
    ASSERT_TRUE(map.hasMeterChanges());
    Metronome plain;
    turnOn(plain);
    renderBeats(plain, 8.0, true, {}, &map);
    EXPECT_EQ(plain.getClickCount(), 8u); // beats 0..7

    Metronome halves;
    MetronomeOptions options;
    options.halfBeat = true;
    turnOn(halves, options);
    renderBeats(halves, 8.0, true, {}, &map);
    EXPECT_EQ(halves.getClickCount(), 16u);
}

TEST(MetronomeOptionsTest, OnlyWhileRecordingIsSilentOnPlayAndClicksWhileRecording) {
    Metronome metronome;
    MetronomeOptions options;
    options.onlyWhileRecording = true;
    turnOn(metronome, options);

    const auto plainPlay = renderBeats(metronome, 2.0);
    EXPECT_EQ(peakIn(plainPlay, 0, (int)plainPlay.size()), 0.0f);
    EXPECT_EQ(metronome.getClickCount(), 0u);

    metronome.setRecording(true);
    const auto recording = renderBeats(metronome, 2.0);
    EXPECT_GT(peakIn(recording, 0, (int)recording.size()), 0.2f);
    EXPECT_EQ(metronome.getClickCount(), 2u);

    metronome.setRecording(false);
    EXPECT_EQ(peakIn(renderBeats(metronome, 1.0), 0, kOptSamplesPerBeat), 0.0f);
}

TEST(MetronomeOptionsTest, TheCountInClicksThroughOnlyWhileRecordingAndANeverOnMetronomeStaysQuiet) {
    Metronome metronome;
    MetronomeOptions options;
    options.onlyWhileRecording = true;
    metronome.setOptions(options);
    metronome.setEnabled(false);
    metronome.setForcedOn(true); // the count-in's pre-roll
    EXPECT_GT(peakIn(renderBeats(metronome, 1.0), 0, kOptSamplesPerBeat), 0.2f);

    metronome.setForcedOn(false);
    metronome.setRecording(true); // recording alone, with the metronome off, is not a request for a click
    EXPECT_EQ(peakIn(renderBeats(metronome, 1.0), 0, kOptSamplesPerBeat), 0.0f);
}

TEST(MetronomeOptionsTest, EachSoundIsDifferentAndAudible) {
    std::vector<std::vector<float>> clicks;
    std::vector<int> lengths;
    for (int sound = 0; sound < synth::kClickSoundCount; ++sound) {
        Metronome metronome;
        MetronomeOptions options;
        options.sound = (ClickSound)sound;
        turnOn(metronome, options);
        const auto audio = renderBeats(metronome, 1.0);
        clicks.push_back(clickAt(audio, 0.0));
        EXPECT_GT(peakIn(clicks.back(), 0, 2000), 0.05f) << synth::clickSoundName((ClickSound)sound);
        int audible = 0;
        for (const float v : clicks.back())
            audible += std::fabs(v) > 1.0e-3f ? 1 : 0;
        lengths.push_back(audible);
    }
    for (size_t a = 0; a < clicks.size(); ++a)
        for (size_t b = a + 1; b < clicks.size(); ++b) {
            float gap = 0.0f;
            for (size_t i = 0; i < clicks[a].size(); ++i)
                gap = std::max(gap, std::fabs(clicks[a][i] - clicks[b][i]));
            EXPECT_GT(gap, 0.02f) << synth::clickSoundName((ClickSound)a) << " vs "
                                  << synth::clickSoundName((ClickSound)b);
        }
    // How long each rings tells them apart too: the tick is shortest, the soft click longest.
    EXPECT_LT(lengths[(size_t)ClickSound::Tick], lengths[(size_t)ClickSound::Beep]);
    EXPECT_GT(lengths[(size_t)ClickSound::Soft], lengths[(size_t)ClickSound::Wood]);
}

TEST(MetronomeOptionsTest, TheDefaultOptionsKeepTheOriginalClick) {
    Metronome metronome;
    metronome.setEnabled(true);
    const auto audio = renderBeats(metronome, 1.0);
    // The first click is the original 1600 Hz sine at up to 0.35, decaying over about 4 ms.
    EXPECT_GT(peakIn(audio, 0, 400), 0.2f);
    EXPECT_LE(peakIn(audio, 0, 400), 0.35f);
    EXPECT_EQ(metronome.getOptions().sound, ClickSound::Beep);
    EXPECT_FLOAT_EQ(metronome.getOptions().volume, 1.0f);
    EXPECT_TRUE(metronome.getOptions().accentFirstBeat);
}

TEST(MetronomeOptionsTest, OptionsRoundTripAndAreClamped) {
    Metronome metronome;
    MetronomeOptions options;
    options.volume = 9.0f;
    options.sound = ClickSound::Wood;
    options.halfBeat = true;
    options.onlyWhileRecording = true;
    options.accentFirstBeat = false;
    metronome.setOptions(options);
    const auto back = metronome.getOptions();
    EXPECT_FLOAT_EQ(back.volume, MetronomeOptions::kMaxVolume);
    EXPECT_EQ(back.sound, ClickSound::Wood);
    EXPECT_TRUE(back.halfBeat);
    EXPECT_TRUE(back.onlyWhileRecording);
    EXPECT_FALSE(back.accentFirstBeat);
}
