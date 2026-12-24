// Trying a suggestion (docs/modules/fx-modules.md#trying-a-suggestion): the extra bands are heard, come and go without
// a click, leave no trace in the saved state, and hand over to the EQ's own bands without a step.

#include "../../ClickBoundHelpers.h"
#include "../../Modules/Filter/AllocationCounter.h"
#include "ParametricEQTestHelpers.h"

using namespace eqtest;
using synth::eq::EqSuggestedBand;

namespace {

constexpr int kChannels = 17;
const int kOwner = 0;
const std::vector<EqSuggestedBand> kBands = {{BandType::Peak, 440.0f, -6.0f, 1.0f},
                                             {BandType::Peak, 5000.0f, 4.0f, 1.0f}};

void prepare(ParametricEQModule& eq, double rate = kSampleRate) {
    eq.setPlayConfigDetails(kChannels, kChannels, rate, kBlockSize);
    eq.prepareToPlay(rate, kBlockSize);
}

clickbound::Steps stepsOf(const std::function<void(ParametricEQModule&, int)>& atBlock) {
    ParametricEQModule eq;
    prepare(eq, clickbound::kRate);
    clickbound::Input in;
    return clickbound::measure(clickbound::render(eq, in, {0}, [&](int b) { atBlock(eq, b); }));
}

juce::MemoryBlock savedState(ParametricEQModule& eq) {
    juce::MemoryBlock state;
    eq.getStateInformation(state);
    return state;
}

} // namespace

TEST(ParametricEQPreview, IsHeardAtItsAmountAndGoneAfterClear) {
    ParametricEQModule eq;
    prepare(eq);
    ASSERT_TRUE(eq.setPreview(&kOwner, kBands, 1.0f));
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kChannels), -6.0f, 0.3f);
    EXPECT_NEAR(measureGainDb(eq, 5000.0f, kChannels), 4.0f, 0.3f);
    eq.setPreview(&kOwner, kBands, 0.5f);
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kChannels), -3.0f, 0.3f);
    eq.setPreview(&kOwner, kBands, 0.0f);
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kChannels), 0.0f, 0.05f);
    EXPECT_TRUE(eq.isPreviewShowing());
    eq.clearPreview(&kOwner);
    EXPECT_FALSE(eq.isPreviewShowing());
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kChannels), 0.0f, 0.01f);
}

TEST(ParametricEQPreview, BelongsToOneOwnerAtATime) {
    ParametricEQModule eq;
    prepare(eq);
    int second = 0;
    ASSERT_TRUE(eq.setPreview(&kOwner, kBands, 1.0f));
    EXPECT_FALSE(eq.setPreview(&second, {}, 1.0f));
    eq.clearPreview(&second);
    EXPECT_TRUE(eq.isPreviewShowing());
    EXPECT_NEAR(measureGainDb(eq, 440.0f, kChannels), -6.0f, 0.3f);
}

TEST(ParametricEQPreview, NewBandsReplaceTheOldOnesInTheSameSlots) {
    ParametricEQModule eq;
    prepare(eq);
    eq.setPreview(&kOwner, kBands, 1.0f);
    measureGainDb(eq, 440.0f, kChannels);
    eq.setPreview(&kOwner, {{BandType::Peak, 1500.0f, 5.0f, 1.0f}}, 1.0f);
    EXPECT_NEAR(measureGainDb(eq, 1500.0f, kChannels), 5.0f, 0.3f);
    EXPECT_GT(measureGainDb(eq, 440.0f, kChannels), -0.5f);
}

TEST(ParametricEQPreview, ComesAndGoesWithoutAClick) {
    const auto on = stepsOf([](auto& eq, int b) {
        if (b == clickbound::kSettleBlocks)
            eq.setPreview(&kOwner, kBands, 1.0f);
    });
    EXPECT_NO_CLICK(on);
    const auto off = stepsOf([](auto& eq, int b) {
        if (b == 0)
            eq.setPreview(&kOwner, kBands, 1.0f);
        if (b == clickbound::kSettleBlocks)
            eq.clearPreview(&kOwner);
    });
    EXPECT_NO_CLICK(off);
}

// A band's filter keeps what it held when it was switched off; a bell at 0 dB must not play it back.
TEST(ParametricEQPreview, ABandSwitchedOnAgainDoesNotPlayWhatItHeldBefore) {
    const auto on = stepsOf([](auto& eq, int b) {
        if (b == 0)
            enableShapedBand(eq, 9, BandType::LowCut, 3000.0f, 0.0f, 1.0f, 12);
        if (b == 2)
            eq.setBandEnabled(9, false);
        if (b == clickbound::kSettleBlocks) {
            eq.setBandType(9, BandType::Peak);
            eq.setBandEnabled(9, true);
        }
    });
    EXPECT_NO_CLICK(on);
}

// Apply writes the bands into slots that last held something else, and ends the preview: the level must not move.
TEST(ParametricEQPreview, HandsOverToRealBandsInReusedSlotsWithoutAClickOrADip) {
    ParametricEQModule eq;
    prepare(eq, clickbound::kRate);
    clickbound::Input in;
    const auto out = clickbound::render(eq, in, {0}, [&](int b) {
        if (b == 0) {
            enableShapedBand(eq, 9, BandType::LowCut, 3000.0f, 9.0f, 4.0f, 48);
            eq.setPreview(&kOwner, kBands, 1.0f);
        }
        if (b == 2)
            eq.setBandEnabled(9, false);
        if (b == clickbound::kSettleBlocks) {
            for (size_t i = 0; i < kBands.size(); ++i) {
                const int slot = 9 + (int)i;
                eq.setBandType(slot, kBands[i].type);
                eq.setBandFreq(slot, kBands[i].freqHz);
                eq.setBandQ(slot, kBands[i].q);
                eq.setBandGain(slot, 0.0f);
                eq.setBandEnabled(slot, true);
                eq.setBandGain(slot, kBands[i].gainDb);
            }
            eq.clearPreview(&kOwner);
        }
    });
    EXPECT_NO_CLICK(clickbound::measure(out));
    const auto peakOf = [&](int block) {
        float peak = 0.0f;
        for (int i = 0; i < clickbound::kBlock; ++i)
            peak = std::max(peak, std::abs(out[0][(size_t)(block * clickbound::kBlock + i)]));
        return peak;
    };
    const float before = peakOf(clickbound::kSettleBlocks - 1);
    for (int b = 0; b < 6; ++b)
        EXPECT_NEAR(juce::Decibels::gainToDecibels(peakOf(clickbound::kSettleBlocks + b) / before), 0.0f, 0.6f) << b;
}

TEST(ParametricEQPreview, LeavesNoTraceInTheSavedState) {
    ParametricEQModule eq;
    prepare(eq);
    enableBand(eq, 1, 300.0f, 6.0f);
    const auto state = savedState(eq);
    const auto extra = juce::JSON::toString(eq.getExtraState());
    eq.setPreview(&kOwner, kBands, 1.0f);
    measureGainDb(eq, 440.0f, kChannels);
    EXPECT_EQ(savedState(eq), state);
    EXPECT_EQ(juce::JSON::toString(eq.getExtraState()), extra);
}

TEST(ParametricEQPreview, RendersWithoutAllocating) {
    ParametricEQModule eq;
    prepare(eq);
    juce::AudioBuffer<float> buffer(kChannels, kBlockSize);
    buffer.clear();
    juce::MidiBuffer midi;
    eq.processBlock(buffer, midi);
    eq.setPreview(&kOwner, kBands, 1.0f);
    int allocations = 0;
    {
        const synth::test::AllocationScope scope;
        for (int b = 0; b < 8; ++b)
            eq.processBlock(buffer, midi);
        allocations = scope.count();
    }
    EXPECT_EQ(allocations, 0);
    eq.clearPreview(&kOwner);
    {
        const synth::test::AllocationScope scope;
        for (int b = 0; b < 40; ++b)
            eq.processBlock(buffer, midi);
        allocations = scope.count();
    }
    EXPECT_EQ(allocations, 0);
}
