// CardWidthStepsTests.cpp -- the card width steps (1, 1.5, 2, 2.5 card columns): the pure rules over them and how a
// CardLayout stores one. Bug kind: legacy-default-leak (an absent width is today's width) and stale-record (a copy or
// rebuild of a layout that drops the field). docs/layout/card-width-steps.md.
#include "Modules/CardLayout.h"
#include "Modules/CardWidthSteps.h"
#include <gtest/gtest.h>

using synth::CardLayout;
namespace cw = synth::cardwidth;

namespace {

CardLayout oneKnobLayout() {
    CardLayout layout;
    synth::CardSection section;
    section.id = "main";
    synth::CardParamItem item;
    item.paramId = "cutoff";
    section.items.emplace_back(item);
    layout.sections.push_back(section);
    return layout;
}

juce::var withWidth(const juce::var& width) {
    auto layout = oneKnobLayout();
    layout.basedOn = juce::String("Filter@1"); // a width belongs to the v2 document
    auto json = layout.toVar();
    json.getDynamicObject()->setProperty("width", width);
    return json;
}

} // namespace

TEST(CardWidthSteps, TheStepsAreOneOnePointFiveTwoAndTwoPointFiveColumnsOf280) {
    EXPECT_EQ(cw::stepWidthPx(1.0), 280);
    EXPECT_EQ(cw::stepWidthPx(1.5), 420);
    EXPECT_EQ(cw::stepWidthPx(2.0), 560);
    EXPECT_EQ(cw::stepWidthPx(2.5), 700);
    for (const double step : cw::kSteps)
        EXPECT_TRUE(cw::isStep(step));
    for (const double notStep : {0.0, 0.5, 1.25, 3.0, -1.0})
        EXPECT_FALSE(cw::isStep(notStep)) << notStep;
}

TEST(CardWidthSteps, TheSmallestStepFittingIsTheNarrowestOneThatHoldsTheWidth) {
    EXPECT_EQ(cw::smallestStepFitting(0), 1.0);
    EXPECT_EQ(cw::smallestStepFitting(280), 1.0);
    EXPECT_EQ(cw::smallestStepFitting(281), 1.5);
    EXPECT_EQ(cw::smallestStepFitting(420), 1.5);
    EXPECT_EQ(cw::smallestStepFitting(500), 2.0);
    EXPECT_EQ(cw::smallestStepFitting(700), 2.5);
    EXPECT_EQ(cw::smallestStepFitting(900), 2.5) << "past the widest it stays the widest";
}

TEST(CardWidthSteps, SnappingTakesTheNearestStepButNeverOneNarrowerThanTheContentNeeds) {
    EXPECT_EQ(cw::snapToStep(300, 0), 1.0);
    EXPECT_EQ(cw::snapToStep(360, 0), 1.5) << "nearer 420 than 280";
    EXPECT_EQ(cw::snapToStep(500, 0), 2.0);
    EXPECT_EQ(cw::snapToStep(5000, 0), 2.5);
    EXPECT_EQ(cw::snapToStep(-50, 0), 1.0);
    EXPECT_EQ(cw::snapToStep(280, 336), 1.5)
        << "a drag narrower than the content needs snaps to the narrowest that fits";
    EXPECT_EQ(cw::snapToStep(600, 336), 2.0);
}

TEST(CardWidthSteps, SteppingMovesOneStepAndStopsAtTheContentsNeedAndTheWidest) {
    EXPECT_EQ(cw::stepBy(1.5, 1, 0), 2.0);
    EXPECT_EQ(cw::stepBy(1.5, -1, 0), 1.0);
    EXPECT_EQ(cw::stepBy(1.0, -1, 0), 1.0);
    EXPECT_EQ(cw::stepBy(2.5, 1, 0), 2.5);
    EXPECT_EQ(cw::stepBy(1.5, -1, 336), 1.5) << "336 needs 1.5: no narrower";
    EXPECT_EQ(cw::stepBy(2.0, -1, 336), 1.5);
}

TEST(CardWidthSteps, TheDrawnWidthIsTheStepsUnlessTheContentNeedsMoreAndAbsentIsTheContentsWidth) {
    EXPECT_EQ(cw::widthFor(336, std::nullopt), 336) << "absent = today's width";
    EXPECT_EQ(cw::widthFor(336, 1.5), 420);
    EXPECT_EQ(cw::widthFor(336, 1.0), 336) << "never narrower than the content";
    EXPECT_EQ(cw::widthFor(560, 1.0), 560);
    EXPECT_EQ(cw::widthFor(280, 2.5), 700);
}

TEST(CardWidthSteps, AnEditThatLeavesTheNeedAloneKeepsTheChosenWidthAndOneThatChangesItFitsTheStep) {
    EXPECT_EQ(cw::stepAfterEdit(2.5, 336, 336), 2.5) << "a width the person chose survives an unrelated edit";
    EXPECT_EQ(cw::stepAfterEdit(std::nullopt, 336, 336), std::nullopt);
    EXPECT_EQ(cw::stepAfterEdit(std::nullopt, 280, 340), 1.5) << "a row needs room: the next step that fits";
    EXPECT_EQ(cw::stepAfterEdit(std::nullopt, 280, 500), 2.0);
    EXPECT_EQ(cw::stepAfterEdit(2.5, 336, 500), 2.5) << "growing into room the card already has";
    EXPECT_EQ(cw::stepAfterEdit(1.5, 336, 500), 2.0);
    EXPECT_EQ(cw::stepAfterEdit(2.0, 500, 336), 1.5) << "controls removed: the smallest step that fits";
    EXPECT_EQ(cw::stepAfterEdit(2.0, 500, 280), 1.0);
    EXPECT_EQ(cw::stepAfterEdit(std::nullopt, 500, 336), std::nullopt) << "an automatic width follows the content down";
}

TEST(CardLayoutWidth, AWidthStepRoundTripsAndWritesAV2Document) {
    for (const double step : cw::kSteps) {
        auto layout = oneKnobLayout();
        layout.widthStep = step;
        EXPECT_TRUE(layout.usesV2Features()) << "a width has no v1 form, so a plain one-section card must not drop it";
        const auto json = layout.toVar();
        EXPECT_EQ(static_cast<int>(json.getDynamicObject()->getProperty("version")), 2);
        EXPECT_EQ(static_cast<double>(json.getDynamicObject()->getProperty("width")), step);
        const auto parsed = CardLayout::fromVar(json);
        ASSERT_EQ(parsed.status, CardLayout::ParseStatus::Ok);
        EXPECT_EQ(parsed.layout.widthStep, step);
        EXPECT_EQ(parsed.layout, layout);
    }
}

TEST(CardLayoutWidth, AnAbsentWidthIsTodaysWidthAndIsNotWritten) {
    const auto layout = oneKnobLayout();
    EXPECT_FALSE(layout.widthStep.has_value());
    EXPECT_FALSE(layout.usesV2Features()) << "adding the field changes no existing layout's version";
    EXPECT_FALSE(layout.toVar().getDynamicObject()->hasProperty("width"));
    auto v2 = oneKnobLayout();
    v2.hidden.add("resonance");
    EXPECT_FALSE(v2.toVar().getDynamicObject()->hasProperty("width"))
        << "additive: older files and writers stay as they were";
    const auto parsed = CardLayout::fromVar(v2.toVar());
    ASSERT_EQ(parsed.status, CardLayout::ParseStatus::Ok);
    EXPECT_FALSE(parsed.layout.widthStep.has_value());
}

TEST(CardLayoutWidth, AWidthThatIsNoStepRefusesTheWholeLayout) {
    for (const juce::var& bad : {juce::var(3), juce::var(0), juce::var(-1), juce::var(1.25), juce::var(2.6),
                                 juce::var("wide"), juce::var(true), juce::var(1.0e9)}) {
        EXPECT_EQ(CardLayout::fromVar(withWidth(bad)).status, CardLayout::ParseStatus::Malformed)
            << juce::JSON::toString(bad).toStdString();
    }
    EXPECT_EQ(CardLayout::fromVar(withWidth(juce::var(2))).status, CardLayout::ParseStatus::Ok)
        << "an integer step is a step";
    EXPECT_EQ(CardLayout::fromVar(withWidth(juce::var(1.5))).status, CardLayout::ParseStatus::Ok);
}

TEST(CardLayoutWidth, TwoLayoutsThatDifferOnlyInWidthAreNotEqualAndUpgradeKeepsIt) {
    auto a = oneKnobLayout();
    auto b = a;
    b.widthStep = 2.0;
    EXPECT_FALSE(a == b);
    CardLayout v1;
    v1.slots.push_back({"cutoff", -1, std::nullopt, synth::CardSlotKind::Auto});
    v1.widthStep = 1.5;
    EXPECT_EQ(synth::upgradeV1(v1, {}).widthStep, 1.5) << "an upgrade rebuilds the layout and must carry the width";
}
