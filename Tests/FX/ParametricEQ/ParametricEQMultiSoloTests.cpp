// Soloing several EQ bands at once: what is heard (each soloed region, once, however many bands share it), that one
// band alone still is its own band-pass, that a change of the set neither clicks nor dips a band that stays, and that
// all 24 soloed cost no allocation. The one-band solo is in ParametricEQAudibleTests.cpp.
#include "../../ClickBoundHelpers.h"
#include "../../Modules/Filter/AllocationCounter.h"
#include "Modules/FX/ParametricEQ/ParametricEQSoloBank.h"
#include "ParametricEQTestHelpers.h"
#include <chrono>
#include <iostream>

using namespace eqtest;

namespace {

constexpr int kSoloChannels = 17; // audio + every CV jack, as the engine allocates them

constexpr std::uint32_t bandsOf(std::initializer_list<int> list) {
    std::uint32_t bits = 0;
    for (const int band : list)
        bits |= 1u << band;
    return bits;
}

/** Bands at 100 Hz, 440 Hz, 1.5 kHz and 6 kHz (slots 1, 2, 8 and 10), prepared at the test rate. */
void fourBands(ParametricEQModule& eq) {
    enableShapedBand(eq, 0, BandType::Peak, 100.0f, 6.0f, 2.0f, 12);
    enableShapedBand(eq, 1, BandType::Peak, 440.0f, 6.0f, 2.0f, 12);
    enableShapedBand(eq, 7, BandType::Peak, 1500.0f, -6.0f, 2.0f, 12);
    enableShapedBand(eq, 9, BandType::Peak, 6000.0f, 4.0f, 2.0f, 12);
    eq.setPlayConfigDetails(kSoloChannels, kSoloChannels, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
}

/** The click-bound render of `hz` through the four bands, `from` soloed at the start and `to` from the edge on. */
std::vector<float> renderChange(std::uint32_t from, std::uint32_t to, float hz) {
    ParametricEQModule eq;
    fourBands(eq);
    eq.setPlayConfigDetails(2, 2, clickbound::kRate, clickbound::kBlock);
    eq.prepareToPlay(clickbound::kRate, clickbound::kBlock);
    clickbound::Input in;
    in.hz = hz;
    return clickbound::render(eq, in, {0}, [&](int block) {
        if (block == 0)
            eq.setSoloBands(from);
        if (block == clickbound::kSettleBlocks)
            eq.setSoloBands(to);
    })[0];
}

float peak(const std::vector<float>& x, int start, int end) {
    float most = 0.0f;
    for (int i = start; i < end; ++i)
        most = std::max(most, std::abs(x[(size_t)i]));
    return most;
}

} // namespace

TEST(ParametricEQMultiSolo, EverySoloedRegionPlaysAndTheRestDrops) {
    ParametricEQModule eq;
    fourBands(eq);
    eq.setSoloBands(bandsOf({1, 9}));
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kSoloChannels), 0.0f, 0.5f);
    EXPECT_NEAR(measureGainDb(eq, 6000.0f, kSoloChannels), 0.0f, 0.5f);
    EXPECT_LT(measureGainDb(eq, 100.0f, kSoloChannels), -10.0f);
    EXPECT_LT(measureGainDb(eq, 1500.0f, kSoloChannels), -8.0f);

    eq.setSoloBands(bandsOf({1, 7, 9}));
    EXPECT_NEAR(measureGainDb(eq, 1500.0f, kSoloChannels), 0.0f, 0.5f) << "the added band is heard";
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kSoloChannels), 0.0f, 0.5f) << "and the first ones still are";
}

TEST(ParametricEQMultiSolo, BandsOnOneSpotAreHeardOnceNotTwiceAsLoud) {
    for (const int count : {2, kMaxBands}) {
        ParametricEQModule eq;
        std::uint32_t all = 0;
        for (int band = 0; band < count; ++band) {
            enableShapedBand(eq, band, BandType::Peak, 1000.0f, 6.0f, 1.0f, 12);
            all |= 1u << band;
        }
        eq.setPlayConfigDetails(kSoloChannels, kSoloChannels, kSampleRate, kBlockSize);
        eq.prepareToPlay(kSampleRate, kBlockSize);
        eq.setSoloBands(all);
        EXPECT_NEAR(measureGainDb(eq, 1000.0f, kSoloChannels), 0.0f, 0.3f) << count << " bands";
        float loudest = -100.0f;
        for (float hz = 60.0f; hz < 18000.0f; hz *= 1.15f)
            loudest = std::max(loudest, measureGainDb(eq, hz, kSoloChannels));
        EXPECT_LT(loudest, count == 2 ? 1.5f : 6.0f) << count << " bands";
    }
}

TEST(ParametricEQMultiSolo, OneBandIsExactlyItsOwnFilter) {
    synth::eq::SoloBank bank;
    juce::dsp::IIR::Coefficients<float>::Ptr coefs = new juce::dsp::IIR::Coefficients<float>(1, 0, 0, 1, 0, 0);
    synth::eq::writeBiquad(BandType::BandPass, 700.0f, 0.0f, 3.0f, kSampleRate, coefs->getRawCoefficients());
    synth::eq::writeBiquad(BandType::BandPass, 700.0f, 0.0f, 3.0f, kSampleRate, bank.coefficients(5));
    juce::dsp::IIR::Filter<float> filter(coefs);
    juce::Random random(5);
    std::vector<float> banked(4096), expected;
    for (float& x : banked)
        x = random.nextFloat() - 0.5f;
    for (const float x : banked)
        expected.push_back(filter.processSample(x));
    bank.process(1u << 5, 1, banked.data(), (int)banked.size());
    EXPECT_EQ(banked, expected);
}

TEST(ParametricEQMultiSolo, BandsThatAreOffAreLeftOutAndRemovingOneKeepsTheOthers) {
    ParametricEQModule eq;
    fourBands(eq);
    eq.setSoloBands(bandsOf({1, 9, 15})); // 15 is off
    EXPECT_LT(measureGainDb(eq, 1500.0f, kSoloChannels), -8.0f);
    eq.setBandEnabled(9, false);
    EXPECT_EQ(eq.getSoloBands(), bandsOf({1, 15})) << "a removed band leaves the solo";
    EXPECT_LT(measureGainDb(eq, 6000.0f, kSoloChannels), -12.0f);
    eq.setBandEnabled(1, false);
    eq.setBandEnabled(15, false);
    EXPECT_EQ(eq.getSoloBands(), 0u);
    EXPECT_NEAR(measureGainDb(eq, 6000.0f, kSoloChannels), 0.0f, 0.5f) << "nothing soloed: the whole EQ plays";
}

TEST(ParametricEQMultiSolo, ASoloAndWhatABandListensToReplaceEachOther) {
    ParametricEQModule eq;
    fourBands(eq);
    eq.setSoloBands(bandsOf({1, 9}));
    eq.setKeyListenBand(7);
    EXPECT_EQ(eq.getSoloBands(), 0u);
    EXPECT_FALSE(eq.isBandSoloed(7));
    EXPECT_EQ(eq.getKeyListenBand(), 7);
    eq.setBandEnabled(1, false);
    EXPECT_EQ(eq.getKeyListenBand(), 7) << "another band going leaves it";
    eq.setBandEnabled(7, false);
    EXPECT_EQ(eq.getKeyListenBand(), -1);
    eq.setSoloBands(bandsOf({0, 9}));
    EXPECT_EQ(eq.getKeyListenBand(), -1);
    EXPECT_EQ(eq.getSoloBand(), 0) << "the lowest one speaks for the set";
}

TEST(ParametricEQSoloClick, ChangingTheSoloedSetHasNoClick) {
    const std::pair<std::uint32_t, std::uint32_t> changes[] = {
        {0u, bandsOf({1, 9})},
        {bandsOf({1}), bandsOf({1, 7})},
        {bandsOf({1, 7}), bandsOf({1, 7, 9})},
        {bandsOf({1, 7, 9}), bandsOf({7, 9})},
        {bandsOf({0, 1}), bandsOf({7, 9})},
        {bandsOf({1, 9}), 0u},
    };
    for (const auto& [from, to] : changes)
        EXPECT_NO_CLICK(clickbound::measure({renderChange(from, to, 440.0f)})) << from << " to " << to;
}

// Adding a band leaves the one already heard where it was: its tone neither dips nor swells while the sets change.
TEST(ParametricEQSoloClick, ABandThatStaysSoloedNeitherDipsNorSwells) {
    const auto out = renderChange(bandsOf({1}), bandsOf({1, 9}), 440.0f);
    const int edge = clickbound::kSettleBlocks * clickbound::kBlock;
    const int period = 101; // one cycle of 440 Hz at 44.1 kHz
    const float before = peak(out, edge - 10 * period, edge);
    for (int start = edge; start < edge + 6 * clickbound::kBlock; start += period) {
        const float now = peak(out, start, start + period);
        ASSERT_GT(now, 0.97f * before) << "sample " << start - edge;
        ASSERT_LT(now, 1.03f * before) << "sample " << start - edge;
    }
}

// The whole EQ is never heard on the way: a tone outside both sets stays as low as the sets themselves keep it.
TEST(ParametricEQSoloClick, ChangingTheSoloedSetNeverPassesTheUnsoloedSignal) {
    const auto low = bandsOf({0, 1}), high = bandsOf({0, 9});
    const int edge = clickbound::kSettleBlocks * clickbound::kBlock;
    const auto worst = [&](std::uint32_t from, std::uint32_t to) {
        const auto out = renderChange(from, to, 1500.0f);
        return peak(out, edge, (int)out.size());
    };
    const float changing = worst(low, high);
    EXPECT_LE(changing, 1.1f * std::max(worst(low, low), worst(high, high)));
    EXPECT_LT(changing, 0.2f) << "the EQ itself passes this tone at 0.25 and the input holds 0.5";
}

TEST(ParametricEQPerformance, EveryBandSoloedNeverAllocatesAndItsCostIsRecorded) {
    ParametricEQModule eq;
    for (int band = 0; band < kMaxBands; ++band)
        enableShapedBand(eq, band, BandType::Peak, ParametricEQModule::defaultFreqFor(band), 3.0f, 2.0f, 12);
    eq.setPlayConfigDetails(kSoloChannels, kSoloChannels, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
    juce::AudioBuffer<float> buffer(kSoloChannels, kBlockSize);
    juce::MidiBuffer midi;
    buffer.clear();
    eq.processBlock(buffer, midi);
    {
        synth::test::AllocationScope scope;
        for (int block = 0; block < 12; ++block) {
            eq.setSoloBands(block % 3 == 0 ? ParametricEQModule::kAllBands : 0x00ff00u << (block % 2));
            buffer.setSample(0, 0, 1.0f);
            eq.processBlock(buffer, midi);
        }
        EXPECT_EQ(scope.count(), 0);
    }
    const auto cost = [&](std::uint32_t soloed) {
        eq.setSoloBands(soloed);
        const auto start = std::chrono::steady_clock::now();
        for (int block = 0; block < 1000; ++block) {
            buffer.setSample(0, 0, 1.0f);
            eq.processBlock(buffer, midi);
        }
        const auto spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        return 100.0 * spent / (1000.0 * kBlockSize / kSampleRate);
    };
    const double none = cost(0), all = cost(ParametricEQModule::kAllBands);
    std::cout << "[  RECORD  ] Parametric EQ, 24 bells, stereo 48 kHz/512: " << none << "% of one core, " << all
              << "% with all 24 soloed\n";
}
