// The fit behind the EQ window's Suggest button (docs/modules/fx-modules.md#suggesting-bands): what it answers to noise
// with a known fault, to held notes, to gaps in the sound, to a clash with another track and to a full EQ. The sounds
// go through the same listening tap and spectrum the window uses.

#include "AudioEngine/Listening/ChannelSpectrum.h"
#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include "Modules/FX/ParametricEQ/ParametricEQSuggest.h"
#include "Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h"
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <random>

using namespace synth;
using namespace synth::eq;

namespace {

constexpr double kRate = 48000.0;
constexpr double kSeconds = 8.5;
using Sound = std::vector<float>;

Sound render(const std::function<float(double)>& at) {
    Sound out((size_t)(kRate * kSeconds));
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = at((double)i / kRate);
    return out;
}

Sound noise(unsigned seed = 1) {
    std::mt19937 random(seed);
    std::normal_distribution<float> level(0.0f, 0.05f);
    return render([&](double) { return level(random); });
}

Sound through(Sound in, const EqSuggestedBand& band) {
    float c[5];
    writeBiquad(band.type, band.freqHz, band.gainDb, band.q, kRate, c);
    double z1 = 0.0, z2 = 0.0;
    for (auto& x : in) {
        const double y = c[0] * x + z1;
        z1 = c[1] * x - c[3] * y + z2;
        z2 = c[2] * x - c[4] * y;
        x = (float)y;
    }
    return in;
}

/** The mean power of every band over the whole sound, as the window measures it. */
EqMeasurement listen(const Sound& sound) {
    const auto tap = std::make_shared<ListenTap>();
    const ListenHandle listening(tap);
    ChannelSpectrum spectrum(tap);
    std::array<double, kNumListenBands> power{};
    int passes = 0;
    constexpr int kHop = 1600;
    for (size_t at = 0; at + kHop <= sound.size(); at += kHop) {
        tap->push(sound.data() + at, sound.data() + at, kHop, kRate);
        spectrum.update(kHop / kRate);
        if (!spectrum.isSounding())
            continue;
        ++passes;
        for (size_t b = 0; b < power.size(); ++b)
            power[b] += std::pow(10.0, spectrum.bands().db[b] / 10.0);
    }
    EqMeasurement heard;
    heard.binHz = spectrum.bands().binHz;
    for (size_t b = 0; b < power.size(); ++b)
        heard.balanceDb[b] =
            std::max(kSilentBandDb, (float)(10.0 * std::log10(power[b] / std::max(1, passes) + 1e-30)));
    return heard;
}

float sine(double t, double hz) { return 0.2f * (float)std::sin(juce::MathConstants<double>::twoPi * hz * t); }
float saw(double t, double hz) { return 0.2f * (float)(t * hz - std::floor(t * hz) - 0.5); }

std::string described(const std::vector<EqSuggestedBand>& bands) {
    juce::String text;
    for (const auto& band : bands)
        text << juce::roundToInt(band.freqHz) << " Hz " << juce::String(band.gainDb, 1) << " dB Q "
             << juce::String(band.q, 1) << "; ";
    return text.toStdString();
}

/** Levels that fall away evenly, for the tests that need no sound. */
EqMeasurement level(float peakDb = -30.0f) {
    EqMeasurement heard;
    heard.binHz = 5.0;
    for (size_t b = 0; b < heard.balanceDb.size(); ++b)
        heard.balanceDb[b] = peakDb - 0.3f * (float)b;
    return heard;
}

void bumpAt(EqMeasurement& heard, float hz, float db) {
    const EqSuggestedBand bump{BandType::Peak, hz, db, 1.5f};
    for (int b = 0; b < kNumListenBands; ++b)
        heard.balanceDb[(size_t)b] += suggestedResponseDb({bump}, ListenBand::centreHz(b));
}

int bandOf(float hz) {
    int nearest = 0;
    for (int b = 0; b < kNumListenBands; ++b)
        if (std::abs(std::log(ListenBand::centreHz(b) / hz)) < std::abs(std::log(ListenBand::centreHz(nearest) / hz)))
            nearest = b;
    return nearest;
}

} // namespace

TEST(ParametricEQSuggest, ABumpInNoiseIsCutWithinAThirdOfAnOctave) {
    for (const float hz : {60.0f, 120.0f, 300.0f, 1000.0f, 3000.0f, 9000.0f}) {
        const auto bands = suggestBands(listen(through(noise(), {BandType::Peak, hz, 8.0f, 1.5f})), 24);
        const auto deepest = std::min_element(bands.begin(), bands.end(),
                                              [](const auto& a, const auto& b) { return a.gainDb < b.gainDb; });
        ASSERT_NE(deepest, bands.end()) << hz;
        EXPECT_LT(deepest->gainDb, -1.5f) << hz << ": " << described(bands);
        EXPECT_LT(std::abs(std::log2(deepest->freqHz / hz)), 1.0f / 3.0f) << hz << ": " << described(bands);
    }
}

TEST(ParametricEQSuggest, EvenNoiseGetsNothing) {
    EXPECT_EQ(described(suggestBands(listen(noise()), 24)), "");
    float dark = 0.0f;
    std::mt19937 random(2);
    std::normal_distribution<float> step(0.0f, 0.02f);
    const auto falling = render([&](double) { return dark = 0.97f * dark + step(random); });
    EXPECT_EQ(described(suggestBands(listen(falling), 24)), "") << "a sound that falls away with frequency is even";
}

// A held note is a row of narrow peaks with holes between them, not a fault of the sound.
TEST(ParametricEQSuggest, HeldNotesAndChordsGetNothing) {
    const std::vector<std::pair<const char*, std::function<float(double)>>> held = {
        {"sine", [](double t) { return sine(t, 440.0); }},
        {"low saw", [](double t) { return saw(t, 110.0); }},
        {"saw", [](double t) { return saw(t, 440.0); }},
        {"saw chord", [](double t) { return saw(t, 220.0) + saw(t, 261.63) + saw(t, 329.63); }},
        {"sine chord", [](double t) { return sine(t, 220.0) + sine(t, 277.18) + sine(t, 329.63) + sine(t, 440.0); }}};
    for (const auto& [name, at] : held)
        EXPECT_EQ(described(suggestBands(listen(render(at)), 24)), "") << name;
}

TEST(ParametricEQSuggest, NothingIsBoostedWhereThereIsNoSound) {
    auto heard = level();
    for (int b = bandOf(500.0f); b <= bandOf(1500.0f); ++b)
        heard.balanceDb[(size_t)b] = kSilentBandDb;
    bumpAt(heard, 4000.0f, 8.0f);
    const auto bands = suggestBands(heard, 24);
    for (int b = bandOf(600.0f); b <= bandOf(1300.0f); ++b)
        EXPECT_LT(suggestedResponseDb(bands, ListenBand::centreHz(b)), 0.5f) << described(bands);
    EXPECT_TRUE(suggestBands(EqMeasurement{}, 24).empty()) << "silence";
}

TEST(ParametricEQSuggest, AmountZeroChangesNothingAndHalfIsHalfTheGain) {
    const std::vector<EqSuggestedBand> bands = {{BandType::LowShelf, 80.0f, 3.0f, 0.7f},
                                                {BandType::Peak, 900.0f, -5.0f, 1.2f}};
    for (int b = 0; b < kNumListenBands; ++b)
        EXPECT_FLOAT_EQ(suggestedResponseDb(bands, ListenBand::centreHz(b), 0.0f), 0.0f);
    EXPECT_NEAR(suggestedResponseDb({bands[1]}, 900.0f, 0.5f), -2.5f, 0.05f);
}

// The mixer's fader changes the channel's level against the other track, never what the EQ itself should do.
TEST(ParametricEQSuggest, TheAnswerDependsOnBalanceNotOnLevelOrFader) {
    auto heard = level();
    bumpAt(heard, 1000.0f, 8.0f);
    heard.editedStripDb = heard.balanceDb;
    const auto before = suggestBands(heard, 24);
    ASSERT_FALSE(before.empty());
    for (auto& db : heard.editedStripDb)
        db -= 15.0f;
    EXPECT_EQ(suggestBands(heard, 24), before) << "the fader";
    for (auto& db : heard.balanceDb)
        db -= 12.0f;
    EXPECT_EQ(described(suggestBands(heard, 24)), described(before)) << "a quieter part";
}

TEST(ParametricEQSuggest, AClashIsCutOnlyWhereTheOtherTrackIsAtLeastAsLoudInTheMix) {
    auto heard = level();
    heard.editedStripDb = heard.balanceDb;
    heard.otherDb = heard.balanceDb;
    const int from = bandOf(200.0f), to = bandOf(320.0f);
    for (int b = from; b <= to; ++b)
        heard.clash[(size_t)b] = 1.0f;
    const float cut = suggestedResponseDb(suggestBands(heard, 24), 250.0f);
    EXPECT_LT(cut, -1.0f);
    EXPECT_GT(cut, -4.0f) << "room for the other track, not a hole";
    for (auto& db : heard.otherDb)
        db -= 3.0f;
    EXPECT_TRUE(suggestBands(heard, 24).empty()) << "the edited track is the louder one there";
}

TEST(ParametricEQSuggest, NeverMoreBandsThanFreeSlotsOrThanSix) {
    auto heard = level();
    for (const float hz : {60.0f, 300.0f, 1500.0f, 7000.0f})
        bumpAt(heard, hz, 7.0f);
    const auto all = suggestBands(heard, 24);
    EXPECT_GT(all.size(), 2u);
    EXPECT_LE(all.size(), (size_t)kMaxSuggestedBands);
    EXPECT_LE(suggestBands(heard, 2).size(), 2u);
    EXPECT_TRUE(suggestBands(heard, 0).empty());
}

TEST(ParametricEQSuggest, SuggestingAgainAfterApplyDoesNotGoOnForEver) {
    auto heard = level();
    bumpAt(heard, 1000.0f, 12.0f);
    float total = 0.0f;
    for (int press = 0; press < 6; ++press) {
        const auto bands = suggestBands(heard, 24);
        for (int b = 0; b < kNumListenBands; ++b) {
            const float change = suggestedResponseDb(bands, ListenBand::centreHz(b));
            heard.balanceDb[(size_t)b] += change;
            heard.curveDb[(size_t)b] += change;
            total = std::min(total, heard.curveDb[(size_t)b]);
        }
    }
    EXPECT_GT(total, -8.0f);
}
