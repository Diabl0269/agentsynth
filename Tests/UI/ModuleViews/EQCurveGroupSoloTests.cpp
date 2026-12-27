// EQCurveGroupSoloTests.cpp -- soloing the selected EQ bands together: S, the headphones button and Option-click take
// the whole selection, the solo grows and shrinks with it, ends on a separate pick, and every surface marks each band.
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

constexpr std::uint32_t bits(std::initializer_list<int> list) {
    std::uint32_t out = 0;
    for (const int band : list)
        out |= 1u << band;
    return out;
}

/** The EQ window over four bands, 200 Hz to 8 kHz. */
struct GroupRig {
    GroupRig() {
        const float hz[] = {200.0f, 800.0f, 2500.0f, 8000.0f};
        for (int band = 0; band < 4; ++band) {
            eq.setBandFreq(band, hz[band]);
            eq.setBandEnabled(band, true);
        }
        window = std::make_unique<EQWindow>(eq);
        window->setSize(800, 560);
        curve().timerCallback();
    }
    EQCurveComponent& curve() { return window->getCurve(); }
    juce::Button& headphones() { return window->getStrip().getSoloButton(); }
    bool press(int code, int mods = 0) { return curve().keyPressed({code, juce::ModifierKeys(mods), 0}); }
    void click(int band, int mods) {
        const auto at = curve().getDrawnBandPosition(band);
        const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at,
                                 juce::ModifierKeys(mods | juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f,
                                 0.0f, 0.0f, &curve(), &curve(), juce::Time::getCurrentTime(), at,
                                 juce::Time::getCurrentTime(), 1, false);
        curve().mouseDown(e);
        curve().mouseUp(e);
    }
    juce::var stripState() {
        juce::DynamicObject::Ptr into = new juce::DynamicObject();
        window->getStrip().addTestModeState(*into);
        return juce::var(into.get());
    }

    juce::ScopedJuceInitialiser_GUI gui;
    ParametricEQModule eq;
    std::unique_ptr<EQWindow> window;
};

} // namespace

TEST(EQGroupSolo, SSolosEverySelectedBandAndAgainEndsIt) {
    GroupRig rig;
    rig.curve().setSelection({0, 2}, 2, 0);
    EXPECT_EQ(rig.headphones().getTitle(), "Solo 2 bands");
    EXPECT_TRUE(rig.press('s'));
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 2}));
    EXPECT_TRUE(rig.headphones().getToggleState());
    EXPECT_TRUE(rig.press('s'));
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);

    rig.headphones().onClick();
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 2})) << "the headphones button does the same";
    EXPECT_TRUE(rig.press(juce::KeyPress::escapeKey));
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);
}

TEST(EQGroupSolo, TheSoloFollowsASelectionThatGrowsAndShrinks) {
    GroupRig rig;
    rig.curve().setSelectedBand(1);
    rig.press('s');
    rig.press(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), bits({1, 2})) << "Shift+Right adds the next band to what is heard";
    rig.click(3, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), bits({1, 2, 3})) << "so does a Shift-click";
    rig.click(1, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), bits({2, 3})) << "and it drops one";
    EXPECT_TRUE(rig.curve().ownsSolo());

    rig.curve().setSelectedBand(0);
    EXPECT_EQ(rig.eq.getSoloBands(), 0u) << "a separate band is heard in the mix first";
}

TEST(EQGroupSolo, OptionClickOnADotOfAGroupSolosTheGroupAndElsewhereThatDot) {
    GroupRig rig;
    rig.curve().setSelection({0, 1}, 1, 0);
    rig.click(0, juce::ModifierKeys::altModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 1}));
    EXPECT_EQ(rig.curve().getSelectedBands().size(), 2u) << "the group stays selected";
    rig.click(1, juce::ModifierKeys::altModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);
    rig.click(3, juce::ModifierKeys::altModifier);
    EXPECT_EQ(rig.eq.getSoloBands(), bits({3}));
    EXPECT_EQ(rig.curve().getSelectedBands(), std::vector<int>{3});
}

TEST(EQGroupSolo, ABandSwitchedOffLeavesTheSoloAndComesBackWithIt) {
    GroupRig rig;
    rig.curve().setSelection({0, 1, 2}, 2, 0);
    rig.press('s');
    rig.eq.setBandSwitchedOff(1); // its power, or an undo
    rig.curve().timerCallback();
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 2}));
    EXPECT_TRUE(rig.curve().ownsSolo());
    rig.eq.setBandEnabled(1, true);
    rig.curve().timerCallback();
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 1, 2}));

    rig.curve().removeBand(2);
    rig.curve().timerCallback();
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 1})) << "removing one keeps the others";
    rig.eq.setBandSwitchedOff(0);
    rig.eq.setBandSwitchedOff(1);
    rig.curve().timerCallback();
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);
    EXPECT_FALSE(rig.curve().ownsSolo());
}

TEST(EQGroupSolo, TheHeadphonesStayLitAndWorkWhileAnyOfTheGroupIsHeard) {
    GroupRig rig;
    rig.curve().setSelection({0, 1, 2}, 2, 0);
    rig.press('s');
    rig.window->getStrip().getPowerButton().onClick(); // the open chip's own band goes off
    ASSERT_FALSE(rig.eq.isBandEnabled(2));
    EXPECT_EQ(rig.eq.getSoloBands(), bits({0, 1}));
    EXPECT_TRUE(rig.headphones().getToggleState());
    ASSERT_TRUE(rig.headphones().isEnabled());
    rig.headphones().onClick();
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);
    EXPECT_FALSE(rig.headphones().getToggleState());
}

TEST(EQGroupSolo, ClosingTheWindowRightAfterABandIsRemovedStillEndsTheSolo) {
    GroupRig rig;
    rig.curve().setSelection({0, 2}, 2, 0);
    rig.press('s');
    rig.eq.setBandEnabled(2, false); // no poll in between
    ASSERT_EQ(rig.eq.getSoloBands(), bits({0}));
    rig.window.reset();
    EXPECT_EQ(rig.eq.getSoloBands(), 0u);
}

TEST(EQGroupSolo, EverySoloedDotIsRungAndOnlyTheOthersDim) {
    GroupRig rig;
    rig.curve().getSoloEaseForTest().forceAnimateForTest(true);
    rig.curve().setSelection({0, 2}, 2, 0);
    rig.press('s');
    EXPECT_LT(rig.curve().getSoloLook(0).x, 1.0f) << "the ring eases in";
    rig.curve().getSoloEaseForTest().stepForTest(1000.0);
    for (const int band : {0, 2})
        EXPECT_EQ(rig.curve().getSoloLook(band), juce::Point<float>(1.0f, 0.0f)) << band;
    for (const int band : {1, 3})
        EXPECT_EQ(rig.curve().getSoloLook(band), juce::Point<float>(0.0f, 1.0f)) << band;

    const auto state = rig.stripState();
    ASSERT_EQ(state["soloBands"].size(), 2);
    EXPECT_EQ((int)state["soloBands"][0], 1);
    EXPECT_EQ((int)state["soloBands"][1], 3);
    EXPECT_EQ((double)state["soloRing"], 1.0);
    EXPECT_EQ((double)state["othersDimmed"], 1.0);
}

TEST(EQGroupSolo, ASoloIsNotInWhatTheAssistantSeesOrAPatchHolds) {
    juce::AudioProcessorGraph graph;
    auto node = graph.addNode(synth::AIStateMapper::createModule("Parametric EQ"));
    auto* eq = dynamic_cast<ParametricEQModule*>(node->getProcessor());
    ASSERT_NE(eq, nullptr);
    for (const int band : {0, 1, 2})
        eq->setBandEnabled(band, true);
    const auto before = juce::JSON::toString(synth::AIStateMapper::graphToJSON(graph));
    eq->setSoloBands(bits({0, 2}));
    EXPECT_EQ(juce::JSON::toString(synth::AIStateMapper::graphToJSON(graph)), before);
}
