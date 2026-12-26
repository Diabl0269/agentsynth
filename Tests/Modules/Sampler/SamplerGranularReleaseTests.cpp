// SamplerGranularReleaseTests.cpp
// How a Granular note ends: a short release ramp on key release, trigger fall and All Notes Off, for the one cloud
// and for chord voices, with grains still spawning under it.
//
// The source is DC and the cloud is 20 ms grains at 100 a second: two Hann grains half a grain apart sum to exactly
// 1, so once the first grain is in, the output is the module's envelope times a constant.

#include "../../TestAudioHelpers.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <gtest/gtest.h>

namespace {

constexpr int kRelBlock = 512;
constexpr int kNoteEnd = 22150;    // mid-block
constexpr double kRelease = 0.030; // seconds

void setRelParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

std::unique_ptr<SamplerModule> releaseModule(double rate, bool chords, int mode = SamplerModule::kModeGranular) {
    auto module = std::make_unique<SamplerModule>();
    module->prepareToPlay(rate, kRelBlock);
    module->installSample(sampler_test::dcSample(0.5f, 400000), false);
    module->setMidiInputWired(true);
    setRelParam(*module, "playMode", (float)mode);
    setRelParam(*module, "chords", chords ? 1.0f : 0.0f);
    setRelParam(*module, "spray", 0.0f);
    setRelParam(*module, "density", 100.0f);
    setRelParam(*module, "grainSize", 20.0f);
    setRelParam(*module, "level", 1.0f);
    return module;
}

struct Event {
    int at = 0;
    juce::MidiMessage message;
};

Event on(int at, int note = 60) { return {at, juce::MidiMessage::noteOn(1, note, 1.0f)}; }
Event off(int at, int note = 60) { return {at, juce::MidiMessage::noteOff(1, note)}; }

// The left leg of `samples` samples; `gate`, when set, patches the Trigger jack.
std::vector<float> renderNotes(SamplerModule& module, int samples, const std::vector<Event>& events,
                               const std::function<bool(int)>& gate = {}) {
    std::vector<float> out;
    for (int start = 0; start < samples; start += kRelBlock) {
        const int n = juce::jmin(kRelBlock, samples - start);
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, n);
        block.clear();
        if (gate)
            for (int i = 0; i < n; ++i)
                block.setSample(SamplerModule::kTriggerCh, i, gate(start + i) ? 1.0f : 0.0f);
        juce::MidiBuffer midi;
        for (const auto& e : events)
            if (e.at >= start && e.at < start + n)
                midi.addEvent(e.message, e.at - start);
        module.processBlock(block, midi);
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + n);
    }
    return out;
}

float largestStep(const std::vector<float>& x, int from, int to) {
    float m = 0.0f;
    for (int i = from; i < to; ++i)
        m = std::max(m, std::abs(x[(size_t)i] - x[(size_t)i - 1]));
    return m;
}

// A straight ramp from the held level to silence, `kRelease` long, starting at `end`.
void expectReleaseRamp(const std::vector<float>& out, double rate, int end) {
    const int length = (int)std::lround(kRelease * rate);
    const float held = out[(size_t)end - 1];
    ASSERT_GT(held, 0.3f) << "the note is playing when it ends";
    for (const double part : {0.25, 0.5, 0.75}) {
        const int k = (int)(part * length);
        EXPECT_NEAR(out[(size_t)(end + k)], held * (1.0 - part), 0.02 * held) << "at " << part << " of the release";
    }
    EXPECT_LT(largestStep(out, end, end + length + 8), 2.0f * held / (float)length) << "no tick";
    for (int i = end + length + 2; i < (int)out.size(); ++i)
        ASSERT_EQ(out[(size_t)i], 0.0f) << "silent after the release, at " << i - end;
}

} // namespace

// Regression test for FRO3270: a Granular note stopped within 64 samples of its key release, an audible tick.
TEST(SamplerGranularRelease, NoteOffFadesTheSingleCloud) {
    auto module = releaseModule(44100.0, false);
    expectReleaseRamp(renderNotes(*module, 26000, {on(0), off(kNoteEnd)}), 44100.0, kNoteEnd);
    EXPECT_FALSE(module->isPlaying());
}

TEST(SamplerGranularRelease, NoteOffFadesAChordVoice) {
    auto module = releaseModule(44100.0, true);
    expectReleaseRamp(renderNotes(*module, 26000, {on(0), off(kNoteEnd)}), 44100.0, kNoteEnd);
    EXPECT_FALSE(module->isPlaying());
}

TEST(SamplerGranularRelease, TriggerFallFadesTheSingleCloud) {
    auto module = releaseModule(44100.0, false);
    const auto out = renderNotes(*module, 26000, {}, [](int i) { return i >= 100 && i < kNoteEnd; });
    expectReleaseRamp(out, 44100.0, kNoteEnd);
}

TEST(SamplerGranularRelease, AllNotesOffFadesBothPaths) {
    for (const bool chords : {false, true}) {
        auto module = releaseModule(44100.0, chords);
        const auto out = renderNotes(*module, 26000, {on(0), {kNoteEnd, juce::MidiMessage::allNotesOff(1)}});
        SCOPED_TRACE(chords ? "chords" : "single cloud");
        expectReleaseRamp(out, 44100.0, kNoteEnd);
    }
}

TEST(SamplerGranularRelease, TheReleaseIsTheSameTimeAtNinetySixKilohertz) {
    for (const bool chords : {false, true}) {
        auto module = releaseModule(96000.0, chords);
        SCOPED_TRACE(chords ? "chords" : "single cloud");
        expectReleaseRamp(renderNotes(*module, 56000, {on(0), off(48100)}), 96000.0, 48100);
    }
}

TEST(SamplerGranularRelease, RetriggerDuringTheReleaseDoesNotJump) {
    for (const bool chords : {false, true}) {
        auto module = releaseModule(44100.0, chords);
        const int again = kNoteEnd + 441; // a third of the way down
        const auto out = renderNotes(*module, 26000, {on(0), off(kNoteEnd), on(again)});
        SCOPED_TRACE(chords ? "chords" : "single cloud");
        const float held = out[(size_t)kNoteEnd - 1];
        EXPECT_NEAR(out[(size_t)again - 1], held * (2.0f / 3.0f), 0.02f * held) << "releasing when the key returns";
        EXPECT_LT(largestStep(out, kNoteEnd, again + 512), 1.5f * held / 64.0f) << "no jump";
        for (int i = again; i < again + 2000; ++i)
            ASSERT_GT(out[(size_t)i], 0.6f * held) << "no dip, at " << i - again;
        EXPECT_NEAR(out.back(), held, 0.02f * held);
    }
}

TEST(SamplerGranularRelease, SampleModeStillStopsIn64Samples) {
    auto module = releaseModule(44100.0, false, SamplerModule::kModeSample);
    const auto out = renderNotes(*module, 26000, {on(0), off(kNoteEnd)});
    EXPECT_GT(out[(size_t)kNoteEnd + 31], 0.0f);
    for (int i = kNoteEnd + 64; i < (int)out.size(); ++i)
        ASSERT_EQ(out[(size_t)i], 0.0f) << i - kNoteEnd;
}
