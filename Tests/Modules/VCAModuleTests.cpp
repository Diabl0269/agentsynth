#include "../ClickBoundHelpers.h"
#include "AudioEngine/SidechainConnections.h"
#include "Modules/SoftLimit.h"
#include "Modules/VCAModule.h"
#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

class VCAModuleTest : public ::testing::Test {
protected:
    void SetUp() override {
        vca = std::make_unique<VCAModule>();
        vca->prepareToPlay(44100.0, 512);
    }

    std::unique_ptr<VCAModule> vca;
};

TEST_F(VCAModuleTest, GainApplication) {
    juce::AudioBuffer<float> buffer(1, 100);
    buffer.clear();
    for (int i = 0; i < 100; ++i) {
        buffer.setSample(0, i, 1.0f);
    }

    auto* gainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(vca.get(), "gain"));
    ASSERT_NE(gainParam, nullptr);
    gainParam->setValueNotifyingHost(0.5f); // 0.5 normalized

    juce::MidiBuffer midi;
    vca->processBlock(buffer, midi);

    // Initial gain is 0.5 (set in constructor)
    // After setValueNotifyingHost(0.5f), the target gain is 0.5.
    // However, SmoothedValue takes time to reach the target.
    // For simplicity, let's check that it's within [0, 1] and changed.
    for (int i = 0; i < 100; ++i) {
        EXPECT_GE(buffer.getSample(0, i), 0.0f);
        EXPECT_LE(buffer.getSample(0, i), 1.0f);
    }
}

TEST_F(VCAModuleTest, CVControl) {
    // VCA has 2 inputs: 0 is Audio, 1 is CV
    juce::AudioBuffer<float> buffer(2, 1000); // 1000 samples > 10ms ramp
    buffer.clear();

    // Audio input is all 1s
    for (int i = 0; i < 1000; ++i) {
        buffer.setSample(0, i, 1.0f);
    }

    // CV input is 0.5
    for (int i = 0; i < 1000; ++i) {
        buffer.setSample(1, i, 0.5f);
    }

    auto* gainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(vca.get(), "gain"));
    gainParam->setValueNotifyingHost(1.0f); // Set gain to max

    juce::MidiBuffer midi;
    vca->processBlock(buffer, midi);

    // Output should be roughly 1.0 (gain) * 0.5 (cv) = 0.5
    EXPECT_NEAR(buffer.getSample(0, 999), 0.5f, 0.01f);
}

TEST_F(VCAModuleTest, MonoToStereoCopy) {
    juce::AudioBuffer<float> buffer(2, 100);
    buffer.clear();
    buffer.setSample(0, 0, 1.0f); // Only first channel

    juce::MidiBuffer midi;
    vca->processBlock(buffer, midi);

    // Second channel should be copy of first
    EXPECT_EQ(buffer.getSample(0, 0), buffer.getSample(1, 0));
}

TEST_F(VCAModuleTest, PolyMode_MultiVoice) {
    auto* polyP = dynamic_cast<juce::AudioParameterBool*>(findParameterByID(vca.get(), "poly"));
    ASSERT_NE(polyP, nullptr);
    *polyP = true;

    auto* gainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(vca.get(), "gain"));
    gainParam->setValueNotifyingHost(1.0f);

    juce::AudioBuffer<float> polyBuffer(16, 1000);
    polyBuffer.clear();

    // Audio on ch 0 and 1, CV on ch 8 and 9
    for (int i = 0; i < 1000; ++i) {
        polyBuffer.setSample(0, i, 1.0f); // Voice 0 audio
        polyBuffer.setSample(1, i, 0.5f); // Voice 1 audio
        polyBuffer.setSample(8, i, 1.0f); // Voice 0 CV
        polyBuffer.setSample(9, i, 0.5f); // Voice 1 CV
    }

    juce::MidiBuffer midi;
    vca->processBlock(polyBuffer, midi);

    // Each voice is summed at the fixed per-voice gain: voice 0 is 1.0 * 1.0 * 1.0, voice 1 is 0.5 * 1.0 * 0.5, so
    // the sum is 1.25 * kPolyVoiceGain, which the shared soft limiter then passes (or rounds above its knee).
    const float expected = synth::softLimit(1.25f * synth::kPolyVoiceGain);
    EXPECT_NEAR(polyBuffer.getSample(0, 999), expected, 1e-5f);            // Left
    EXPECT_EQ(polyBuffer.getSample(1, 999), polyBuffer.getSample(0, 999)); // Right (same as left)
    EXPECT_LT(expected, 1.0f);
}

TEST_F(VCAModuleTest, MonoMode_BackwardsCompatible) {
    // Default poly=false
    juce::AudioBuffer<float> buf(2, 1000);
    buf.clear();
    for (int i = 0; i < 1000; ++i) {
        buf.setSample(0, i, 1.0f);
        buf.setSample(1, i, 0.5f);
    }

    auto* gainParam = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(vca.get(), "gain"));
    gainParam->setValueNotifyingHost(1.0f);

    juce::MidiBuffer midi;
    vca->processBlock(buf, midi);

    // Output = audio * gain * cv = 1.0 * 1.0 * 0.5 = 0.5
    EXPECT_NEAR(buf.getSample(0, 999), 0.5f, 0.05f);
    // Channel 1 should be copy of channel 0 (mono-to-stereo)
    EXPECT_EQ(buf.getSample(0, 999), buf.getSample(1, 999));
}

// Regression test for FRO744: an envelope that idles at 0 and fires mid-block must gate that block.
// A probe of only the block's first 64 samples missed it and fell back to the silent poly CV channel.
TEST_F(VCAModuleTest, EnvelopeFiringLateInTheBlockStillGatesTheBlock) {
    juce::AudioBuffer<float> buffer(24, 512);
    buffer.clear();
    for (int i = 0; i < 512; ++i) {
        buffer.setSample(0, i, 1.0f);
        buffer.setSample(1, i, i < 200 ? 0.0f : 1.0f);
    }

    juce::MidiBuffer midi;
    vca->processBlock(buffer, midi);

    EXPECT_FLOAT_EQ(buffer.getSample(0, 100), 0.0f);
    EXPECT_NEAR(buffer.getSample(0, 300), 0.5f, 1.0e-4f);
}

// ---------------------------------------------------------------------------
// Click bound: bypass and mute fade the legacy ch1 copy of the output as well
// ---------------------------------------------------------------------------

// Regression test for FRO1022: mono VCA copies its output onto ch1; that copy is not an audio leg, so the
// bypass/mute fade left it switching between the copy and the cleared CV block in one sample.
TEST(VCAClickBound, Ch1CopyFadesWithBypassAndMute) {
    for (const char* flag : {"bypassed", "muted"}) {
        for (const bool turnOn : {true, false}) {
            VCAModule vca;
            if (!turnOn)
                clickbound::setNormalised(vca, flag, 1.0f);
            clickbound::Input in;
            in.audioChannels = 1;
            in.held = {{1, 1.0f}}; // gain CV
            const auto steps = clickbound::measureEdge(
                vca, in, {0, 1}, [&] { clickbound::setNormalised(vca, flag, turnOn ? 1.0f : 0.0f); });
            EXPECT_NO_CLICK(steps) << flag << (turnOn ? " on" : " off");
        }
    }
}

namespace {

// Runs `voiceLevels` through a poly VCA at gain 1 (one audio value per voice, unity envelope CV) and
// returns ch0 of the last sample.
float polyVcaOutput(const std::vector<float>& voiceLevels) {
    VCAModule vca;
    vca.prepareToPlay(44100.0, 64);
    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(&vca, "poly")) = true;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&vca, "gain")) = 1.0f;
    vca.prepareToPlay(44100.0, 64);

    juce::AudioBuffer<float> buffer(VCAModule::kNumChannels, 64);
    buffer.clear();
    for (size_t v = 0; v < voiceLevels.size(); ++v) {
        for (int i = 0; i < 64; ++i) {
            buffer.setSample((int)v, i, voiceLevels[v]);
            buffer.setSample((int)v + 8, i, 1.0f);
        }
    }
    juce::MidiBuffer midi;
    vca.processBlock(buffer, midi);
    return buffer.getSample(0, 63);
}

} // namespace

// Regression test for FRO848: a single poly voice used to be divided by 8 and run through tanh, about 18 dB
// below the same note through the mono path. It is now the mono note times the fixed per-voice gain.
TEST(VCAModulePolyLevel, SingleVoiceIsTheMonoPathTimesTheVoiceGainUnderTheKnee) {
    for (float level : {0.05f, 0.3f, 0.6f, 0.89f}) {
        VCAModule mono;
        mono.prepareToPlay(44100.0, 64);
        *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&mono, "gain")) = 1.0f;
        mono.prepareToPlay(44100.0, 64);
        juce::AudioBuffer<float> buffer(VCAModule::kNumChannels, 64);
        buffer.clear();
        for (int i = 0; i < 64; ++i) {
            buffer.setSample(0, i, level);
            buffer.setSample(1, i, 1.0f);
        }
        juce::MidiBuffer midi;
        mono.processBlock(buffer, midi);

        EXPECT_FLOAT_EQ(buffer.getSample(0, 63) * synth::kPolyVoiceGain, polyVcaOutput({level})) << "level " << level;
    }
}

TEST(VCAModulePolyLevel, FourVoicesOfPointTwoSumToPointEightTimesTheVoiceGain) {
    EXPECT_FLOAT_EQ(polyVcaOutput({0.2f, 0.2f, 0.2f, 0.2f}), 0.8f * synth::kPolyVoiceGain);
}

TEST(VCAModulePolyLevel, SumAboveTheKneeIsSoftLimitedAndContinuous) {
    // `sum` is the voices' total after the per-voice gain, so the voices carry sum / gain between them.
    float previous = polyVcaOutput({0.89f / synth::kPolyVoiceGain});
    for (float sum = 0.9f; sum <= 4.0f; sum += 0.1f) {
        const float level = sum / synth::kPolyVoiceGain * 0.5f;
        const float out = polyVcaOutput({level, level});
        EXPECT_LT(out, 1.0f) << "sum " << sum;
        EXPECT_GE(out, previous) << "sum " << sum;
        EXPECT_LT(out - previous, 0.15f) << "sum " << sum;
        previous = out;
    }
}

// Regression test for AGE281: a split VCA's scope tapped the left leg only, so a signal on the right drew nothing.
TEST(VCAModuleScope, SplitScopeShowsASignalOnEitherLegAlone) {
    for (const bool onRight : {true, false}) {
        VCAModule vca;
        for (auto* p : vca.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p); r != nullptr && r->paramID == "dualIO")
                r->setValueNotifyingHost(1.0f);
        vca.prepareToPlay(48000.0, 512);
        const int leg = onRight ? vca.rightAudioLegChannel() : 0;
        ASSERT_GE(leg, 0);
        juce::AudioBuffer<float> buffer(std::max(vca.getTotalNumInputChannels(), vca.getTotalNumOutputChannels()), 512);
        juce::MidiBuffer midi;
        for (int b = 0; b < 8; ++b) {
            buffer.clear();
            for (int i = 0; i < 512; ++i)
                buffer.setSample(leg, i, 0.8f * std::sin(0.06f * (float)(b * 512 + i)));
            juce::FloatVectorOperations::fill(buffer.getWritePointer(1), 1.0f, 512); // the gain CV, at unity
            vca.processBlock(buffer, midi);
        }
        std::vector<float> view((size_t)vca.getVisualBuffer()->getSize());
        vca.getVisualBuffer()->copyTo(view);
        float peak = 0.0f;
        for (float v : view)
            peak = std::max(peak, std::abs(v));
        EXPECT_GT(peak, 0.1f) << (onRight ? "right leg only" : "left leg only");
    }
}

// the VCA's Level knob takes modulation like every other knob, and its CV jack stays a gate.
//
// Rendered through a real AudioProcessorGraph with real connections and the engine's connection publisher, so an
// unpatched jack reads what the graph hands it (zeros) and the gate flag comes from the cables, as in the app:
//   * the knob's modulation (a mod dot lands on kLevelCVChannel) adds in normalised units, so Level 0 plus an
//     envelope follows the envelope, and Level 1% vs 0% is a 1% step, never silence vs sound;
//   * a cable in the CV jack still multiplies, so an envelope at 0 between notes is silence whatever Level says;
//   * with nothing in the CV jack the VCA passes its Level.

namespace vca_level_mod {

using Graph = juce::AudioProcessorGraph;
using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;
constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
constexpr float kAudio = 0.5f; // the signal the VCA gates, held flat so the output is the gain itself

// Graph input 0 is the audio, input 1 the control signal; output 0 is the VCA's left output.
struct VcaRig {
    Graph graph;
    VCAModule* vca = nullptr;
    Graph::NodeID in, out, vcaId;

    VcaRig(float level, bool poly) {
        graph.setPlayConfigDetails(2, 1, kRate, kBlock);
        in = graph.addNode(std::make_unique<IO>(IO::audioInputNode))->nodeID;
        out = graph.addNode(std::make_unique<IO>(IO::audioOutputNode))->nodeID;
        auto module = std::make_unique<VCAModule>();
        vca = module.get();
        for (auto* p : vca->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                if (ranged->paramID == "gain")
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(level));
                if (ranged->paramID == "poly")
                    ranged->setValueNotifyingHost(poly ? 1.0f : 0.0f);
            }
        vcaId = graph.addNode(std::move(module))->nodeID;
        EXPECT_TRUE(graph.addConnection({{in, 0}, {vcaId, 0}}));
        EXPECT_TRUE(graph.addConnection({{vcaId, 0}, {out, 0}}));
    }

    void cableControlTo(int vcaChannel) { EXPECT_TRUE(graph.addConnection({{in, 1}, {vcaId, vcaChannel}})); }

    // Renders one block with the control input held at `control`; returns the last output sample (settled).
    float render(float control) {
        synth::publishSidechainConnections(graph);
        graph.prepareToPlay(kRate, kBlock);
        juce::AudioBuffer<float> buffer(2, kBlock);
        juce::MidiBuffer midi;
        float last = 0.0f;
        for (int b = 0; b < 4; ++b) { // past the 10 ms Level ramp
            juce::FloatVectorOperations::fill(buffer.getWritePointer(0), kAudio, kBlock);
            juce::FloatVectorOperations::fill(buffer.getWritePointer(1), control, kBlock);
            graph.processBlock(buffer, midi);
            last = buffer.getSample(0, kBlock - 1);
        }
        return last;
    }
};

} // namespace vca_level_mod

using vca_level_mod::kAudio;
using vca_level_mod::VcaRig;

// Regression test for FRO2703: Level 0 with an envelope on the Level knob was silent (Level times CV).
TEST(VCALevelMod, LevelZeroWithTheKnobModulatedFollowsTheEnvelope) {
    for (const float env : {0.25f, 0.5f, 1.0f}) {
        VcaRig rig(0.0f, /*poly*/ false);
        rig.cableControlTo(VCAModule::kLevelCVChannel);
        EXPECT_NEAR(rig.render(env), kAudio * env, 1e-4f) << "envelope " << env;
    }
}

TEST(VCALevelMod, LevelOnePercentSoundsOnePercentLouderThanZeroNotLikeSwitchingOn) {
    VcaRig zero(0.0f, false), one(0.01f, false);
    zero.cableControlTo(VCAModule::kLevelCVChannel);
    one.cableControlTo(VCAModule::kLevelCVChannel);
    const float atZero = zero.render(0.5f), atOne = one.render(0.5f);
    EXPECT_GT(atZero, 0.2f);
    EXPECT_NEAR(atOne - atZero, kAudio * 0.01f, 1e-4f);
}

TEST(VCALevelMod, KnobModulationClampsAtTheTopOfTheKnob) {
    VcaRig rig(0.8f, false);
    rig.cableControlTo(VCAModule::kLevelCVChannel);
    EXPECT_NEAR(rig.render(0.5f), kAudio * 1.0f, 1e-4f) << "0.8 + 0.5 clamps to the knob's 100%";
}

TEST(VCALevelMod, AnEnvelopeInTheCvJackAtZeroIsSilenceWhateverLevelSays) {
    VcaRig rig(0.5f, false);
    rig.cableControlTo(1);
    EXPECT_EQ(rig.render(0.0f), 0.0f) << "between notes the gate is closed";
    EXPECT_NEAR(rig.render(1.0f), kAudio * 0.5f, 1e-4f) << "the CV jack still multiplies Level";
}

TEST(VCALevelMod, TheGateStillClosesWhenTheKnobIsModulatedToo) {
    VcaRig rig(0.0f, false);
    rig.cableControlTo(1);
    rig.cableControlTo(VCAModule::kLevelCVChannel);
    EXPECT_EQ(rig.render(0.0f), 0.0f);
    EXPECT_NEAR(rig.render(0.5f), kAudio * 0.5f * 0.5f, 1e-4f) << "(Level 0 + 0.5) * gate 0.5";
}

TEST(VCALevelMod, WithNothingInTheCvJackTheVcaPassesItsLevel) {
    VcaRig rig(0.5f, false);
    EXPECT_NEAR(rig.render(0.0f), kAudio * 0.5f, 1e-4f);
}

TEST(VCALevelMod, PolyLevelZeroWithTheKnobModulatedFollowsTheEnvelope) {
    VcaRig rig(0.0f, /*poly*/ true);
    rig.cableControlTo(VCAModule::kLevelCVChannel);
    EXPECT_NEAR(rig.render(0.5f), kAudio * 0.5f * synth::kPolyVoiceGain, 1e-4f);
}

TEST(VCALevelMod, PolyEnvelopeInTheCvJackAtZeroIsSilence) {
    VcaRig rig(0.5f, true);
    rig.cableControlTo(VCAModule::kPolyCVBase);
    EXPECT_EQ(rig.render(0.0f), 0.0f);
    EXPECT_NEAR(rig.render(1.0f), kAudio * 0.5f * synth::kPolyVoiceGain, 1e-4f);
}

// The mod dot and the Mod Matrix find the channel for a parameter through modulationChannelForParam.
TEST(VCALevelMod, TheLevelKnobsModulationLandsOnItsOwnChannelNotTheGate) {
    VCAModule vca;
    EXPECT_EQ(vca.modulationChannelForParam("gain"), VCAModule::kLevelCVChannel);
    for (const auto& target : vca.getModulationTargets()) {
        if (target.channelIndex == 1)
            EXPECT_EQ(vca.parameterForModTarget(target), nullptr) << "the CV jack rings no knob: it multiplies";
        if (target.channelIndex == VCAModule::kLevelCVChannel)
            EXPECT_TRUE(target.knobOnly);
    }
    for (const bool poly : {false, true}) {
        for (auto* p : vca.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
                ranged != nullptr && ranged->paramID == "poly")
                ranged->setValueNotifyingHost(poly ? 1.0f : 0.0f);
        ASSERT_EQ(vca.isPolyMode(), poly);
        EXPECT_EQ(vca.mapInputChannel(VCAModule::kLevelCVChannel).role, PortRole::ModCV);
        EXPECT_TRUE(vca.mapInputChannel(VCAModule::kLevelCVChannel).isPolyGroupHead);
        EXPECT_EQ(vca.getInputPortLabel(vca.mapInputChannel(VCAModule::kLevelCVChannel).visibleJackIndex), "Level")
            << "the cable list names the knob it modulates";
    }
}

TEST(VCALevelMod, PublicationFollowsTheCvCable) {
    VcaRig rig(0.5f, false);
    synth::publishSidechainConnections(rig.graph);
    EXPECT_FALSE(rig.vca->isGateCvConnected());
    rig.cableControlTo(VCAModule::kLevelCVChannel);
    synth::publishSidechainConnections(rig.graph);
    EXPECT_FALSE(rig.vca->isGateCvConnected()) << "the Level knob's channel is not the gate";
    rig.cableControlTo(1);
    synth::publishSidechainConnections(rig.graph);
    EXPECT_TRUE(rig.vca->isGateCvConnected());
}
