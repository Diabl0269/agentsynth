// ParametricEQKeyTests.cpp (docs/modules/fx-modules.md#dynamic-bands): what a dynamic band listens to. Eight stereo
// keys on fixed channels, each band on its own one; a band whose key has no cable listens to the EQ's own sound; and
// "hear what it listens to", which replaces a solo.

#include "Modules/ModTargetList.h"
#include "ParametricEQTestHelpers.h"

using namespace eqtest;

namespace {

constexpr int kKeyChannels = ParametricEQModule::kTotalInputChannels;

int keyChannel(int key, int leg = 0) { return ParametricEQModule::kFirstKeyChannel + key * 2 + leg; }

void makeDynamic(ParametricEQModule& eq, int band, int key, float thresholdDb = -30.0f, bool below = false) {
    boolParamById(eq, bandId(band, "Dyn"))->setValueNotifyingHost(1.0f);
    setFloatParam(eq, bandId(band, "Thresh"), thresholdDb);
    setFloatParam(eq, bandId(band, "Ratio"), 20.0f);
    setFloatParam(eq, bandId(band, "Attack"), 1.0f);
    setFloatParam(eq, bandId(band, "Release"), 20.0f);
    for (auto* p : eq.getParameters())
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(p);
            choice != nullptr && choice->paramID == bandId(band, "When"))
            choice->setValueNotifyingHost(below ? 1.0f : 0.0f);
    eq.setBandKey(band, key);
}

/** One tone per input channel. */
struct Feed {
    int channel;
    float hz;
    float peak;
};

std::vector<float> render(ParametricEQModule& eq, const std::vector<Feed>& feeds, int numSamples = 24000) {
    eq.setPlayConfigDetails(kKeyChannels, 2, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int start = 0; start < numSamples; start += kBlockSize) {
        const int length = std::min(kBlockSize, numSamples - start);
        juce::AudioBuffer<float> buffer(kKeyChannels, length);
        buffer.clear();
        for (const auto& feed : feeds)
            for (int i = 0; i < length; ++i)
                buffer.addSample(feed.channel, i,
                                 feed.peak * (float)std::sin(juce::MathConstants<double>::twoPi * (double)feed.hz *
                                                             (start + i) / kSampleRate));
        eq.processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + length);
    }
    return out;
}

float gainNow(const ParametricEQModule& eq, int band) { return eq.getBandLiveState(band).gainNowDb; }

/** The peak of the last quarter. */
float settledPeak(const std::vector<float>& x) {
    float peak = 0.0f;
    for (size_t i = x.size() * 3 / 4; i < x.size(); ++i)
        peak = std::max(peak, std::abs(x[i]));
    return peak;
}

} // namespace

TEST(ParametricEQKeys, TheEightKeysSitOnFixedChannelsAboveEveryOldOne) {
    ParametricEQModule eq;
    EXPECT_EQ(ParametricEQModule::kFirstKeyChannel, 77);
    EXPECT_EQ(eq.getTotalNumInputChannels(), 93 + synth::kSnapJacks);
    for (int raw = 0; raw < 77; ++raw)
        EXPECT_EQ(eq.sidechainKeyIndexOf(raw), -1) << raw;
    for (int raw = 77; raw < 93; ++raw) {
        EXPECT_EQ(eq.sidechainKeyIndexOf(raw), (raw - 77) / 2) << raw;
        EXPECT_EQ(eq.mapInputChannel(raw).role, PortRole::Sidechain) << raw << ", with a jack or without";
    }
}

TEST(ParametricEQKeys, TheCardShowsKeyOneEveryWiredKeyAndTheNextFreeOne) {
    ParametricEQModule eq;
    EXPECT_EQ(eq.getShownKeys(), 0b1u);
    eq.setSidechainKeyMask(0b1);
    EXPECT_EQ(eq.getShownKeys(), 0b11u);
    eq.setSidechainKeyMask(0b10100);
    EXPECT_EQ(eq.getShownKeys(), 0b10101u);
    eq.setSidechainKeyMask(0xff);
    EXPECT_EQ(eq.getShownKeys(), 0xffu);

    for (const bool dual : {false, true}) {
        boolParamById(eq, "dualIO")->setValueNotifyingHost(dual ? 1.0f : 0.0f);
        eq.setSidechainKeyMask(0b10100);
        const int legs = dual ? 2 : 1;
        const int firstKeyJack = eq.getVisibleInputPortCount() - 3 * legs;
        const int shown[] = {0, 2, 4};
        for (int i = 0; i < 3; ++i) {
            const auto port = eq.mapInputChannel(keyChannel(shown[i]));
            EXPECT_EQ(port.visibleJackIndex, firstKeyJack + i * legs);
            EXPECT_EQ(eq.getInputPortLabel(port.visibleJackIndex),
                      "Key " + juce::String(shown[i] + 1) + (dual ? " L" : ""));
        }
        EXPECT_GE(eq.mapInputChannel(keyChannel(5)).visibleJackIndex, eq.getVisibleInputPortCount());
    }
}

TEST(ParametricEQKeys, AKeyedBandFollowsItsKeyAndLeavesTheRestAlone) {
    ParametricEQModule eq;
    enableShapedBand(eq, 0, BandType::LowShelf, 120.0f, -12.0f, ParametricEQModule::kDefaultQ, 12);
    makeDynamic(eq, 0, 0);
    eq.setSidechainKeyMask(1);
    const std::vector<Feed> bass = {{0, 3000.0f, 0.1f}, {1, 3000.0f, 0.1f}};
    auto keyed = bass;
    keyed.push_back({keyChannel(0), 60.0f, 0.9f});
    const float untouched = settledPeak(render(eq, bass));
    EXPECT_NEAR(gainNow(eq, 0), 0.0f, 0.01f);
    const float ducked = settledPeak(render(eq, keyed));
    EXPECT_NEAR(gainNow(eq, 0), -12.0f, 0.1f);
    EXPECT_NEAR(juce::Decibels::gainToDecibels(ducked / untouched), 0.0f, 0.1f) << "3 kHz is not the shelf's";
}

TEST(ParametricEQKeys, TheKeyIsHeardThroughTheBandsOwnRangeOrAFreeOne) {
    ParametricEQModule eq;
    enableBand(eq, 1, 4000.0f, -12.0f, 2.0f);
    makeDynamic(eq, 1, 0);
    eq.setSidechainKeyMask(1);
    const std::vector<Feed> kick = {{keyChannel(0), 60.0f, 0.5f}};
    render(eq, kick);
    EXPECT_NEAR(gainNow(eq, 1), 0.0f, 0.1f) << "a kick has nothing at 4 kHz";
    for (auto* p : eq.getParameters())
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(p);
            choice != nullptr && choice->paramID == bandId(1, "ListenRange"))
            choice->setValueNotifyingHost(1.0f);
    setFloatParam(eq, bandId(1, "KeyFreq"), 60.0f);
    render(eq, kick);
    EXPECT_NEAR(gainNow(eq, 1), -12.0f, 0.1f);
}

TEST(ParametricEQKeys, TwoBandsOnTwoKeysMoveApartAndTwoOnOneMoveTogether) {
    ParametricEQModule eq;
    for (const int band : {1, 2, 5})
        enableBand(eq, band, 1000.0f, -12.0f, 1.0f);
    makeDynamic(eq, 1, 0);
    makeDynamic(eq, 2, 6);
    makeDynamic(eq, 5, 6);
    eq.setSidechainKeyMask(0b1000001);
    render(eq, {{keyChannel(0), 1000.0f, 0.5f}});
    EXPECT_NEAR(gainNow(eq, 1), -12.0f, 0.1f);
    EXPECT_NEAR(gainNow(eq, 2), 0.0f, 0.01f);
    render(eq, {{keyChannel(6, 1), 1000.0f, 0.5f}}); // the right leg alone counts
    EXPECT_NEAR(gainNow(eq, 1), 0.0f, 0.01f);
    EXPECT_NEAR(gainNow(eq, 2), -12.0f, 0.1f);
    EXPECT_FLOAT_EQ(gainNow(eq, 5), gainNow(eq, 2));
}

// With no cable JUCE may hand the channel any buffer, so what is on it must not be read at all.
TEST(ParametricEQKeys, ABandWhoseKeyHasNoCableListensToTheEQsOwnSound) {
    for (const bool below : {false, true}) {
        ParametricEQModule eq, plain;
        for (auto* each : {&eq, &plain})
            enableBand(*each, 1, 1000.0f, -12.0f, 1.0f);
        makeDynamic(eq, 1, 3, -30.0f, below);
        makeDynamic(plain, 1, -1, -30.0f, below);
        EXPECT_TRUE(eq.isBandSourceMissing(1));
        EXPECT_FALSE(plain.isBandSourceMissing(1));
        for (const float level : {0.5f, 0.001f}) {
            const std::vector<Feed> self = {{0, 1000.0f, level}, {1, 1000.0f, level}};
            auto stray = self;
            stray.push_back({keyChannel(3), 1000.0f, 0.9f});
            EXPECT_EQ(render(eq, stray), render(plain, self)) << (below ? "Below " : "Above ") << level;
        }
        EXPECT_EQ(eq.getBandKey(1), 3) << "the choice stays for when the source comes back";
        eq.setSidechainKeyMask(1u << 3);
        EXPECT_FALSE(eq.isBandSourceMissing(1));
    }
}

TEST(ParametricEQKeys, HearingWhatABandListensToPlaysItsSourceThroughItsRange) {
    ParametricEQModule eq;
    enableBand(eq, 1, 1000.0f, -12.0f, 4.0f);
    makeDynamic(eq, 1, 2);
    eq.setSidechainKeyMask(1u << 2);
    eq.setKeyListenBand(1);
    EXPECT_EQ(eq.getKeyListenBand(), 1);
    EXPECT_EQ(eq.getSoloBand(), -1);
    const std::vector<Feed> self = {{0, 5000.0f, 0.5f}, {1, 5000.0f, 0.5f}};
    auto feeds = self;
    feeds.push_back({keyChannel(2), 1000.0f, 0.25f});
    EXPECT_NEAR(settledPeak(render(eq, feeds)), 0.25f, 0.01f) << "the source, at its level";
    feeds.back().hz = 100.0f;
    EXPECT_LT(settledPeak(render(eq, feeds)), 0.02f) << "outside the range";

    eq.setSoloBand(1);
    EXPECT_EQ(eq.getKeyListenBand(), -1) << "a solo takes its place";
    EXPECT_EQ(eq.getSoloBand(), 1);
    eq.setKeyListenBand(1);
    EXPECT_EQ(eq.getSoloBand(), -1);
    eq.setBandEnabled(1, false);
    EXPECT_EQ(eq.getKeyListenBand(), -1) << "a deleted band is not left listening";
}

TEST(ParametricEQKeys, HearingItStartsAndStopsWithoutAStep) {
    ParametricEQModule eq;
    enableBand(eq, 1, 200.0f, 0.0f, 1.0f);
    makeDynamic(eq, 1, 0);
    eq.setSidechainKeyMask(1);
    eq.setPlayConfigDetails(kKeyChannels, 2, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
    juce::MidiBuffer midi;
    float roughest = 0.0f, a = 0.0f, b = 0.0f;
    for (int block = 0; block < 60; ++block) {
        if (block == 20)
            eq.setKeyListenBand(1);
        if (block == 40)
            eq.setKeyListenBand(-1);
        juce::AudioBuffer<float> buffer(kKeyChannels, kBlockSize);
        buffer.clear();
        for (int i = 0; i < kBlockSize; ++i) {
            const double t = (block * kBlockSize + i) / kSampleRate;
            buffer.setSample(0, i, 0.5f * (float)std::sin(juce::MathConstants<double>::twoPi * 150.0 * t));
            buffer.setSample(keyChannel(0), i, 0.5f * (float)std::cos(juce::MathConstants<double>::twoPi * 200.0 * t));
        }
        eq.processBlock(buffer, midi);
        for (int i = 0; i < kBlockSize; ++i) {
            const float x = buffer.getSample(0, i);
            if (block > 2)
                roughest = std::max(roughest, std::abs(x - 2.0f * a + b));
            b = a;
            a = x;
        }
    }
    EXPECT_LT(roughest, 0.01f);
}

TEST(ParametricEQKeys, HearingItIsNeverSaved) {
    ParametricEQModule eq, fresh;
    enableBand(eq, 1, 1000.0f, -12.0f);
    enableBand(fresh, 1, 1000.0f, -12.0f);
    eq.setKeyListenBand(1);
    juce::MemoryBlock saved, plain;
    eq.getStateInformation(saved);
    fresh.getStateInformation(plain);
    EXPECT_EQ(saved, plain);
    EXPECT_TRUE(eq.getExtraState().isVoid());
    fresh.setStateInformation(saved.getData(), (int)saved.getSize());
    EXPECT_EQ(fresh.getKeyListenBand(), -1);
}

TEST(ParametricEQKeys, ThePickedKeysAreSavedWithTheirSourcesName) {
    ParametricEQModule eq, loaded;
    EXPECT_TRUE(eq.getExtraState().isVoid());
    eq.setPickedKey(2, {"uuid-kick", "Kick"});
    loaded.setPickedKey(5, {"stale", "Stale"});
    loaded.setExtraState(juce::JSON::parse(juce::JSON::toString(eq.getExtraState())));
    EXPECT_EQ(loaded.getPickedKey(2).sourceUuid, "uuid-kick");
    EXPECT_EQ(loaded.getPickedKey(2).sourceName, "Kick");
    EXPECT_TRUE(loaded.getPickedKey(5).sourceUuid.isEmpty());
    loaded.setExtraState(juce::JSON::parse(R"({"pickedKeys":[{"key":99,"source":"x"},{"key":-3},7,"no"]})"));
    EXPECT_TRUE(loaded.getExtraState().isVoid()) << "nonsense is dropped";
}
