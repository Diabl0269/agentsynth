// The Parametric EQ card's band strip and selected-band row (docs/layout/module-card-layout.md): three real knobs and
// a power button on the selected chip that follow the one selection the curve, the strip and the knobs share; the card
// holds the same few widgets at 4 and at 24 bands, and its height is what the layout computes from the strip's wrapped
// rows.

#include "../../Accessibility/AccessibilityAudit.h"
#include "../../Accessibility/TabOrderHelpers.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../ModuleViews/EQChipTestSupport.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"

#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardBodyLanes.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/EQBandChip.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/EQWindow.h"
#include "UI/Theme/IconGlyphs.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace {

std::vector<juce::Slider*> bandSliders(ModuleComponent& card) {
    std::vector<juce::Slider*> out;
    for (auto* child : card.getChildren())
        if (auto* s = dynamic_cast<juce::Slider*>(child))
            if (card.findMidiLearnableParamForTest(s) != nullptr &&
                card.findMidiLearnableParamForTest(s)->paramID.startsWith("band"))
                out.push_back(s);
    return out;
}

std::vector<juce::ToggleButton*> bandToggles(ModuleComponent& card) {
    std::vector<juce::ToggleButton*> out;
    for (auto* child : card.getChildren())
        if (auto* t = dynamic_cast<juce::ToggleButton*>(child))
            if (card.findMidiLearnableParamForTest(t) != nullptr &&
                card.findMidiLearnableParamForTest(t)->paramID.startsWith("band"))
                out.push_back(t);
    return out;
}

template <class T>
T* firstOfType(ModuleComponent& card) {
    for (auto* child : card.getChildren())
        if (auto* t = dynamic_cast<T*>(child))
            return t;
    return nullptr;
}

synth::ui::EQBandStrip* stripOf(ModuleComponent& card) { return firstOfType<synth::ui::EQBandStrip>(card); }

void turnBandsOn(ParametricEQModule& eq, int count) {
    for (int b = 0; b < count; ++b) {
        eq.setBandEnabled(b, true);
        eq.setBandFreq(b, 40.0f * std::pow(1.25f, (float)b));
    }
}

} // namespace

TEST_F(ModuleComponentTest, TheEqCardHoldsOneSelectedBandRowAtAnyBandCount) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 24);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    card.setSize(card.getWidth(), card.getHeight());

    EXPECT_EQ(bandSliders(card).size(), 3u);
    EXPECT_EQ(bandToggles(card).size(), 0u) << "the band's On lives on the selected chip, not on the card";
    ASSERT_NE(stripOf(card), nullptr);
    EXPECT_EQ(stripOf(card)->getComponentID(), "eqCardStrip");
}

TEST_F(ModuleComponentTest, ClickingAStripChipRebindsTheKnobsToThatBand) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 10);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    ASSERT_NE(curve, nullptr);
    ASSERT_NE(strip, nullptr);
    curve->timerCallback();

    ASSERT_NE(strip->getChip(8), nullptr);
    synth::test::pressEqChip(*strip, 8);
    EXPECT_EQ(curve->getSelectedBand(), 8);

    eq.setBandFreq(8, 3000.0f);
    const auto sliders = bandSliders(card);
    ASSERT_EQ(sliders.size(), 3u);
    juce::StringArray ids;
    for (auto* s : sliders)
        ids.add(card.findMidiLearnableParamForTest(s)->paramID);
    EXPECT_TRUE(ids.contains("band9Freq"));
    EXPECT_TRUE(ids.contains("band9Gain"));
    EXPECT_TRUE(ids.contains("band9Q"));
    EXPECT_EQ(bandToggles(card).size(), 0u);
    const auto* power = card.findMidiLearnableParamForTest(&strip->getPowerButton());
    ASSERT_NE(power, nullptr) << "the chip's power button is the band's MIDI Learn control";
    EXPECT_EQ(power->paramID, "band9On");
}

// The power button is bound once per bind of the card's selected band: its MIDI Learn entry names the selected band.
TEST_F(ModuleComponentTest, TheCardRegistersTheSelectedBandsOnParameterForMidiLearn) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    curve->timerCallback();
    for (const int band : {0, 2, 3}) {
        curve->setSelectedBand(band);
        const auto expected = "band" + juce::String(band + 1) + "On";
        bool found = false;
        for (const auto& entry : card.midiLearnableEntriesForTest())
            found = found || entry.paramId == expected;
        EXPECT_TRUE(found) << "after selecting band " << band + 1 << " the entries hold " << expected;
        const auto entry = card.findMidiLearnableEntryForTest(&strip->getPowerButton());
        ASSERT_TRUE(entry.has_value());
        EXPECT_EQ(entry->paramId, expected);
    }
}

// A cable to a band whose knobs are not shown lands as a badge on the chip's outline at its top-right corner's 45
// degree point (the glyph stays whole); once the band is selected the cable moves to its Freq knob, and goes back to
// the chip when another band is picked.
TEST_F(ModuleComponentTest, ABandCablesDotSitsOnTheChipCornerUntilItsKnobsAreShown) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    ASSERT_NE(curve, nullptr);
    ASSERT_NE(strip, nullptr);
    curve->timerCallback();
    strip->completeGlideForTest();
    const int freqChannel = ParametricEQModule::bandCvChannel(1, 0);

    synth::test::pressEqChip(*strip, 0); // band 1 selected: band 2's knobs are not shown
    strip->completeGlideForTest();
    auto anchor = card.getModTargetKnobAnchor(freqChannel);
    ASSERT_TRUE(anchor.has_value());
    const auto chip = strip->getChip(1)->getBounds().toFloat() + strip->getPosition().toFloat();
    // The pill's corner is a quarter circle of radius half its (1 px inset) height: the dot's centre is on it at 45
    // deg.
    const float radius = (chip.getHeight() - 2.0f) * 0.5f;
    const juce::Point<float> arcCentre{chip.getRight() - 1.0f - radius, chip.getY() + 1.0f + radius};
    EXPECT_NEAR(anchor->getDistanceFrom(arcCentre), radius, 0.01f) << "on the chip's outline";
    EXPECT_NEAR(anchor->x - arcCentre.x, arcCentre.y - anchor->y, 0.01f) << "at the corner's 45 degree point";

    synth::test::pressEqChip(*strip, 1); // band 2 selected: the cable heads for its Freq knob
    strip->completeGlideForTest();
    anchor = card.getModTargetKnobAnchor(freqChannel);
    ASSERT_TRUE(anchor.has_value());
    EXPECT_FALSE(chip.expanded(6.0f).contains(*anchor)) << "off the chip";
    const auto sliders = bandSliders(card);
    ASSERT_EQ(sliders.size(), 3u);
    EXPECT_TRUE(sliders[0]->getBounds().toFloat().expanded(20.0f).contains(*anchor)) << "beside the Freq knob";

    synth::test::pressEqChip(*strip, 0);
    strip->completeGlideForTest();
    const auto closedChip = strip->getChip(1)->getBounds().toFloat() + strip->getPosition().toFloat();
    anchor = card.getModTargetKnobAnchor(freqChannel);
    ASSERT_TRUE(anchor.has_value());
    EXPECT_NEAR(anchor->x, closedChip.getRight() - 4.0f, 1.0f) << "back on the chip when another band is picked";
}

// Regression test for FRO1694: pressing a chip wrote the new band's frequency, gain and Q into the band the knobs had
// just left (the old attachment was still alive when the slider took the new value).
TEST_F(ModuleComponentTest, SelectingAnotherBandLeavesTheBandTheKnobsLeftUntouched) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 10);
    eq.setBandGain(0, 9.0f);
    eq.setBandGain(8, -9.0f);
    eq.setBandQ(8, 3.0f);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    curve->timerCallback();
    curve->setSelectedBand(0);
    const auto before = eq.getBandSnapshots()[0];

    synth::test::pressEqChip(*strip, 8);
    card.driveEqKnobGlideForTest(true, 1000.0);
    const auto after = eq.getBandSnapshots()[0];
    EXPECT_FLOAT_EQ(after.freqHz, before.freqHz);
    EXPECT_FLOAT_EQ(after.gainDb, before.gainDb);
    EXPECT_FLOAT_EQ(after.q, before.q);
    EXPECT_FLOAT_EQ(eq.getBandSnapshots()[8].gainDb, -9.0f);
}

// The card's strip chips, the selected chip's power and headphones buttons and the band's knobs are named, have
// tooltips and are Tab stops.
TEST_F(ModuleComponentTest, TheEqCardsBandControlsAreNamedHaveTooltipsAndAreTabStops) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 9);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    card.setSize(card.getWidth(), card.getHeight());
    auto* curve = firstOfType<EQCurveComponent>(card);
    curve->timerCallback();
    curve->setSelectedBand(8);

    int gaps = 0;
    juce::String listing;
    for (const auto& gap : synth::test::auditAccessibility(card))
        if (gap.path.contains("EQBandStrip") || gap.path.contains("EQBandChip") || gap.path.contains("B9") ||
            gap.path.contains("Band 9")) {
            ++gaps;
            listing << gap.path << "\n";
        }
    EXPECT_EQ(gaps, 0) << listing;

    const auto names = synth::test::walkTabOrder(card).names();
    EXPECT_TRUE(names.contains("Band 9, Bell, 213 Hz") || names.joinIntoString("|").contains("Band 9, Bell"))
        << names.joinIntoString(" | ");
    EXPECT_TRUE(names.joinIntoString("|").contains("Band 9 on")) << names.joinIntoString(" | ");
    EXPECT_TRUE(names.joinIntoString("|").contains("Solo band 9")) << names.joinIntoString(" | ");
    EXPECT_TRUE(names.contains("B9 Freq")) << names.joinIntoString(" | ");
}

TEST_F(ModuleComponentTest, TheDrawnJacksDoNotChangeWithTheSelectedBand) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 10);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    ASSERT_NE(curve, nullptr);
    curve->timerCallback();
    const auto before = card.drawnInputJackIndices();
    synth::test::pressEqChip(*strip, 8);
    EXPECT_EQ(card.drawnInputJackIndices(), before);
}

TEST_F(ModuleComponentTest, ChangingTheSelectedBandDoesNotJumpTheKnobs) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 10);
    eq.setBandGain(0, 9.0f);
    eq.setBandGain(8, -9.0f);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    curve->timerCallback();
    curve->setSelectedBand(0);

    juce::Slider* gain = nullptr;
    for (auto* s : bandSliders(card))
        if (card.findMidiLearnableParamForTest(s)->paramID.endsWith("Gain"))
            gain = s;
    ASSERT_NE(gain, nullptr);
    const double start = gain->getValue();
    card.driveEqKnobGlideForTest(true, 0.0);
    synth::test::pressEqChip(*strip, 8);
    EXPECT_NEAR(gain->getValue(), start, 1.5) << "the knob eases rather than jumping to the new band's gain";
    card.driveEqKnobGlideForTest(true, 1000.0);
    EXPECT_NEAR(gain->getValue(), -9.0, 0.5) << "and lands on the new band's gain";
}

TEST_F(ModuleComponentTest, TheEqCardHeightMatchesItsLayoutAtFourAndTwentyFourBands) {
    for (const int count : {4, 24}) {
        SCOPED_TRACE(count);
        AudioEngine engine;
        GraphEditor editor(engine);
        ParametricEQModule eq;
        turnBandsOn(eq, count);
        ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
        auto* strip = stripOf(card);
        ASSERT_NE(strip, nullptr);
        card.setSize(card.getWidth(), card.getHeight());
        card.resized();
        EXPECT_GT(strip->getHeight(), 0);
        EXPECT_GE(strip->getHeight(), strip->heightForWidth(strip->getWidth()));
        for (auto* child : card.getChildren())
            if (child->isVisible() && child != strip)
                EXPECT_FALSE(child->getBounds().intersects(strip->getBounds()) && child->getHeight() > 0 &&
                             child->getComponentID() != "")
                    << child->getComponentID();
        for (auto* child : card.getChildren())
            if (child->isVisible())
                EXPECT_LE(child->getBottom(), card.getHeight()) << child->getComponentID();
    }
}

// The solo button is the headphones icon inside the selected chip; it is one button that moves from chip to chip.
TEST_F(ModuleComponentTest, TheEqCardsChipSoloButtonSolosTheSelectedBandAndShowsPressed) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 3);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    card.setSize(card.getWidth(), card.getHeight());
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* strip = stripOf(card);
    juce::Button& solo = strip->getSoloButton();
    EXPECT_EQ(solo.getComponentID(), "eqChipSolo");
    curve->timerCallback();
    curve->setSelectedBand(-1);
    EXPECT_FALSE(solo.isVisible()) << "nothing is selected: no chip hosts it";
    curve->setSelectedBand(1);
    strip->completeGlideForTest();

    EXPECT_TRUE(solo.isVisible());
    EXPECT_EQ(solo.getParentComponent(), strip->getChip(1));
    EXPECT_EQ(solo.getTitle(), "Solo band 2");
    EXPECT_FALSE(solo.getBounds().isEmpty());
    EXPECT_FALSE(solo.getToggleState());
    solo.onClick();
    EXPECT_EQ(eq.getSoloBand(), 1);
    EXPECT_TRUE(solo.getToggleState());
    solo.onClick();
    EXPECT_EQ(eq.getSoloBand(), -1);
    EXPECT_FALSE(solo.getToggleState());
}

TEST_F(ModuleComponentTest, ASoloStartedByAnotherCurveOnTheEqShowsPressedOnTheChipButton) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 3);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    juce::Button& solo = stripOf(card)->getSoloButton();
    curve->timerCallback();
    curve->setSelectedBand(2);

    EQCurveComponent windowCurve(eq); // the EQ window's own curve
    windowCurve.setSelectedBand(2);
    ASSERT_TRUE(windowCurve.toggleSoloSelectedBand());
    curve->timerCallback(); // the card's 30 Hz poll
    EXPECT_TRUE(solo.getToggleState());

    solo.onClick(); // the card ends a solo it did not start
    EXPECT_EQ(eq.getSoloBand(), -1);
    EXPECT_FALSE(solo.getToggleState());
}

namespace {

juce::Component* childById(ModuleComponent& card, const juce::String& id) {
    for (auto* child : card.getChildren())
        if (child->getComponentID() == id)
            return child;
    return nullptr;
}

juce::Slider* sliderById(ModuleComponent& card, const juce::String& id) {
    for (auto* child : card.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->getComponentID() == id)
            return slider;
    return nullptr;
}

juce::Label* captionLabel(ModuleComponent& card, const juce::String& text) {
    for (auto* child : card.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr &&
                                                             label->getComponentID() != "cardSectionHeader" &&
                                                             label->getText().equalsIgnoreCase(text))
            return label;
    return nullptr;
}

juce::Component* titleLabel(ModuleComponent& card, const juce::String& text) {
    for (auto* child : card.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child);
            label != nullptr && label->getComponentID() == "cardSectionHeader" && label->getText().startsWith(text))
            return label;
    return nullptr;
}

} // namespace

// The card never changes size when the selection changes (the lanes show one band, whichever it is), and grows only
// by the strip's chip rows: 12 bands wrap to a second row.
TEST_F(ModuleComponentTest, TheEqCardKeepsItsSizeWhenTheSelectionChangesAndGrowsOnlyByChipRows) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    curve->timerCallback();
    const int strip4 = stripOf(card)->heightForWidth(card.getWidth() - 24);
    const auto size = card.getBounds();
    const auto freqBounds =
        sliderById(card, "B1 Freq") != nullptr ? sliderById(card, "B1 Freq")->getBounds() : juce::Rectangle<int>();
    for (int band = 0; band < 4; ++band) {
        curve->setSelectedBand(band);
        card.driveEqKnobGlideForTest(true, 1000.0);
        EXPECT_EQ(card.getBounds(), size) << "band " << band + 1;
    }
    EXPECT_FALSE(freqBounds.isEmpty());

    turnBandsOn(eq, 12);
    curve->timerCallback();
    const int strip12 = stripOf(card)->heightForWidth(card.getWidth() - 24);
    EXPECT_GT(strip12, strip4) << "12 bands wrap to a second chip row";
    EXPECT_EQ(card.getHeight() - size.getHeight(), strip12 - strip4) << "the card grows by the chip rows, no more";
    EXPECT_EQ(card.getWidth(), size.getWidth());
}

// Regression test for FRO2340: a second chip row used to push Freq, Gain, Q, Output, Mix and Pan down 28 px in one
// frame under the pointer; the lanes now stay where they were drawn and ease to their place with the card's height.
TEST_F(ModuleComponentTest, WhenTheChipsWrapTheLanesAndTheCardEaseDownTogetherInsteadOfJumping) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    curve->timerCallback();
    auto* freq = sliderById(card, "B1 Freq");
    auto* mix = sliderById(card, "Mix");
    ASSERT_NE(freq, nullptr);
    ASSERT_NE(mix, nullptr);
    const int freqY = freq->getY();
    const int mixY = mix->getY();
    const int height = card.getHeight();

    turnBandsOn(eq, 12);
    curve->timerCallback();
    EXPECT_EQ(freq->getY(), freqY) << "frame 0: the knobs have not moved";
    EXPECT_EQ(mix->getY(), mixY) << "frame 0: the Out lane has not moved";
    EXPECT_EQ(card.getHeight(), height) << "frame 0: the card has not grown";

    card.driveEqKnobGlideForTest(false, 60.0);
    EXPECT_GT(freq->getY(), freqY) << "mid-glide: the knobs are on their way";
    const int midDelta = freq->getY() - freqY;
    EXPECT_EQ(mix->getY() - mixY, midDelta) << "the Out lane moves with the Main lane";
    EXPECT_EQ(card.getHeight() - height, midDelta) << "and the card's bottom edge keeps pace";

    card.driveEqKnobGlideForTest(false, 1000.0);
    EXPECT_GT(freq->getY() - freqY, midDelta) << "it lands on the laid-out place";
    EXPECT_EQ(card.getHeight() - height, freq->getY() - freqY);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

// The lanes' size is fixed: what sits under the strip is at the same distance from it whichever band is selected.
TEST_F(ModuleComponentTest, TheEqCardsMainLaneIsTitledAfterTheSelectedBandAndHoldsItsControlsEvenly) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    eq.setBandType(2, ParametricEQModule::BandType::Notch);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    curve->timerCallback();
    curve->setSelectedBand(1);
    ASSERT_NE(titleLabel(card, "Band 2"), nullptr);
    EXPECT_EQ(static_cast<juce::Label*>(titleLabel(card, "Band 2"))->getText(), "Band 2");
    curve->setSelectedBand(2);
    EXPECT_EQ(static_cast<juce::Label*>(titleLabel(card, "Band 3"))->getText(), "Band 3");

    auto* freq = sliderById(card, "B3 Freq");
    auto* gain = sliderById(card, "B3 Gain");
    auto* q = sliderById(card, "B3 Q");
    ASSERT_TRUE(freq != nullptr && gain != nullptr && q != nullptr);
    const int gapA = gain->getX() - freq->getRight();
    const int gapB = q->getX() - gain->getRight();
    EXPECT_LE(std::abs(gapA - gapB), 1) << "three even knobs";
    EXPECT_GT(freq->getWidth(), 70) << "larger than the Out lane's dials";
    EXPECT_EQ(freq->getBottom(), gain->getBottom());
}

TEST_F(ModuleComponentTest, TheEqCardsSpectrumAndWindowAreIconTogglesInARowAboveTheCurveWithTitlesAndTooltips) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    auto* spectrum = dynamic_cast<synth::ui::CardIconToggle*>([&]() -> juce::Component* {
        for (auto* child : card.getChildren())
            if (child->getTitle() == "Show Spectrum")
                return child;
        return nullptr;
    }());
    auto* window = dynamic_cast<synth::ui::CardIconToggle*>(childById(card, "eqPopOut"));
    ASSERT_NE(spectrum, nullptr);
    ASSERT_NE(window, nullptr);
    EXPECT_EQ(window->getTitle(), "Open EQ Window");
    for (auto* icon : {spectrum, window}) {
        EXPECT_TRUE(icon->isVisible());
        EXPECT_TRUE(icon->getWantsKeyboardFocus()) << icon->getTitle();
        EXPECT_TRUE(icon->getTooltip().startsWith(icon->getTitle())) << icon->getTooltip();
        const auto box = synth::ui::cardChipIn(icon->getBounds()).toNearestInt(); // the painted chip
        EXPECT_LT(box.getBottom(), curve->getY()) << "in a row above the curve, outside the plot";
        EXPECT_GE(curve->getY() - box.getBottom(), 4) << "clear of the curve";
    }
    const auto chipOf = [](juce::Component* c) { return synth::ui::cardChipIn(c->getBounds()).toNearestInt(); };
    EXPECT_EQ(curve->getRight(), chipOf(window).getRight()) << "the window icon is flush with the curve's right edge";
    EXPECT_GE(chipOf(window).getX() - chipOf(spectrum).getRight(), 4) << "the chips stand clear of each other";
    EXPECT_LT(spectrum->getX(), window->getX());
    EXPECT_GT(chipOf(window).getX(), chipOf(spectrum).getRight());

    const bool shown = curve->getShowSpectrum();
    spectrum->setToggleState(!shown, juce::dontSendNotification);
    spectrum->onClick();
    EXPECT_NE(curve->getShowSpectrum(), shown) << "the toggle turns the spectrum on and off";
    EXPECT_EQ(spectrum->getToggleState(), curve->getShowSpectrum());

    EXPECT_TRUE(window->onClick != nullptr) << "the window icon is wired to open the EQ window";
}

// The window button draws the Detach glyph every pop-out button shares (the bottom dock tabs, the modulator
// row), inside the chip's glyph inset, and its tooltip names the double-click.
TEST_F(ModuleComponentTest, TheEqCardsWindowButtonDrawsTheSharedDetachGlyphInsideItsChip) {
    AudioEngine engine;
    GraphEditor editor(engine);
    const auto node =
        engine.getGraph().addNode(std::make_unique<ParametricEQModule>()); // the window shows EQs in the graph
    ModuleComponent card(node->getProcessor(), node->nodeID, editor);
    auto* window = dynamic_cast<synth::ui::CardIconToggle*>(childById(card, "eqPopOut"));
    ASSERT_NE(window, nullptr);
    EXPECT_TRUE(window->getTooltip().containsIgnoreCase("double-click")) << window->getTooltip();

    const auto bounds = window->getLocalBounds();
    juce::Image image(juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        window->paintEntireComponent(g, false);
    }
    const auto chip = synth::ui::cardChipIn(bounds);
    const auto glyphArea = chip.reduced(synth::ui::kCardChipGlyphInset);
    juce::Image mask(juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(mask);
        synth::theme::paintGlyph(g, synth::theme::Glyph::Detach, glyphArea, juce::Colours::white);
    }
    const auto fill = image.getPixelAt(juce::roundToInt(glyphArea.getX()), juce::roundToInt(glyphArea.getY()));
    int onMask = 0;
    int differingOnMask = 0;
    int differingOffMask = 0;
    const auto inside = chip.toNearestInt().reduced(2); // clear of the chip's own edge
    for (int y = inside.getY(); y < inside.getBottom(); ++y)
        for (int x = inside.getX(); x < inside.getRight(); ++x) {
            const bool inked = image.getPixelAt(x, y) != fill;
            if (mask.getPixelAt(x, y).getAlpha() > 200) {
                ++onMask;
                differingOnMask += inked ? 1 : 0;
            } else if (mask.getPixelAt(x, y).getAlpha() == 0) {
                differingOffMask += inked ? 1 : 0;
            }
        }
    EXPECT_GT(onMask, 10);
    EXPECT_GE(differingOnMask * 10, onMask * 9) << "the chip carries the Detach strokes";
    EXPECT_LE(differingOffMask, 4) << "and nothing else (no old window frame)";
}

// Opening the window is a native window, so it needs a display (a headless runner has none and the card then does
// nothing; the card does not crash it).
TEST_F(ModuleComponentTest, TheEqCardsWindowIconOpensTheEqWindowAndOnAHeadlessHostDoesNothing) {
    AudioEngine engine;
    GraphEditor editor(engine);
    // On the canvas: the window finds the EQ by its node.
    const auto node = engine.getGraph().addNode(std::make_unique<ParametricEQModule>());
    ModuleComponent card(node->getProcessor(), node->nodeID, editor);
    auto* window = dynamic_cast<synth::ui::CardIconToggle*>(childById(card, "eqPopOut"));
    ASSERT_NE(window, nullptr);
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    window->onClick();
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr) {
        SUCCEED() << "no display: the icon opened nothing and the process is alive";
        return;
    }
    EXPECT_NE(editor.getCardKeyboard().getAllEqs().getBody(), nullptr) << "the icon opens the EQ window";
}

// The Out lane: Mix, Pan, Output in one row at the right, a title centred over them and a hairline between it and the
// Main lane that keep the shared clear space; their dials sit on Freq, Gain and Q's centre line.
TEST_F(ModuleComponentTest, TheEqCardsOutLaneHoldsMixPanAndOutputInOneRowAtTheRight) {
    namespace cb = synth::cardbody;
    constexpr int kOutCellGap = 4;                            // the card's gap between the three dial cells
    constexpr int kLaneZoneHeight = cb::kLaneTitleBand + 104; // a lane's title band over its row of knobs
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* mix = sliderById(card, "Mix");
    auto* pan = sliderById(card, "Pan");
    auto* output = sliderById(card, "Output");
    ASSERT_TRUE(mix != nullptr && pan != nullptr && output != nullptr);
    EXPECT_EQ(mix->getY(), pan->getY()) << "one row";
    EXPECT_EQ(pan->getY(), output->getY());
    EXPECT_LT(mix->getX(), pan->getX());
    EXPECT_LT(pan->getX(), output->getX());
    EXPECT_EQ(pan->getX() - mix->getRight(), kOutCellGap);
    EXPECT_EQ(output->getX() - pan->getRight(), kOutCellGap);
    EXPECT_EQ(output->getWidth(), cb::kSmallKnobCellWidth);
    EXPECT_GT(mix->getX(), card.getWidth() / 2) << "on the right";
    EXPECT_LE(output->getBottom(), card.getHeight() - 8) << "inside the card";
    EXPECT_TRUE(output->getTooltip().endsWith(cb::kOutputControlTip)) << output->getTooltip();
    EXPECT_EQ(pan->getTextFromValue(0.0), "C") << "Pan reads L, C, R like every Pan knob";
    EXPECT_EQ(pan->getTextFromValue(pan->getMinimum()).substring(0, 1), "L");

    auto* outTitle = titleLabel(card, "Out");
    ASSERT_NE(outTitle, nullptr);
    EXPECT_LE(outTitle->getBottom(), mix->getY()) << "the title is above the first dial";
    const int spanLeft = mix->getX();
    const int spanRight = output->getRight();
    EXPECT_NEAR(outTitle->getBounds().getCentreX(), (spanLeft + spanRight) / 2, 1)
        << "the title is centred over the cells";

    // A dial's centre is the middle of its slider above the value box.
    auto* freq = sliderById(card, "B1 Freq");
    ASSERT_NE(freq, nullptr);
    const int freqDial = freq->getY() + (freq->getHeight() - freq->getTextBoxHeight()) / 2;
    for (auto* dial : {mix, pan, output}) {
        const int centre = dial->getY() + (dial->getHeight() - dial->getTextBoxHeight()) / 2;
        EXPECT_NEAR(centre, freqDial, 1) << dial->getComponentID().toStdString() << "'s dial is level with Freq's";
        ASSERT_NE(captionLabel(card, dial->getComponentID()), nullptr);
        EXPECT_GE(captionLabel(card, dial->getComponentID())->getY(), outTitle->getBottom());
    }
    // Nothing of the Out lane's controls comes near the hairline between the lanes.
    juce::Component* divider = nullptr;
    for (auto* child : card.getChildren())
        if (child->getWidth() == cb::kLaneRuleWidth && child->getHeight() == kLaneZoneHeight)
            divider = child;
    ASSERT_NE(divider, nullptr);
    EXPECT_GE(mix->getX() - divider->getRight(), cb::kLaneClear);
    EXPECT_GE(divider->getX() - sliderById(card, "B1 Q")->getRight(), cb::kLaneClear);
}

// The card's own Tab order: the curve's icons, the strip, the Main lane column first (Freq, Gain, Q),
// then Out (Mix, Pan, Output).
TEST_F(ModuleComponentTest, TheEqCardsTabOrderIsIconsStripOpenChipButtonsMainLaneThenOut) {
    AudioEngine engine;
    GraphEditor editor(engine);
    ParametricEQModule eq;
    turnBandsOn(eq, 4);
    ModuleComponent card(&eq, juce::AudioProcessorGraph::NodeID(1), editor);
    auto* curve = firstOfType<EQCurveComponent>(card);
    curve->timerCallback();
    curve->setSelectedBand(0);
    std::vector<juce::Component*> stops = card.getKeyboardControls();
    const auto indexOf = [&](const juce::String& title) {
        for (size_t i = 0; i < stops.size(); ++i)
            if (stops[i]->getTitle() == title || stops[i]->getComponentID() == title)
                return (int)i;
        return -1;
    };
    const int spectrum = indexOf("Show Spectrum");
    const int window = indexOf("Open EQ Window");
    const int freq = indexOf("B1 Freq");
    const int gain = indexOf("B1 Gain");
    const int q = indexOf("B1 Q");
    const int mix = indexOf("Mix");
    const int pan = indexOf("Pan");
    const int output = indexOf("Output");
    for (int stop : {spectrum, window, freq, gain, q, mix, pan, output})
        ASSERT_GE(stop, 0);
    EXPECT_LT(spectrum, window);
    EXPECT_LT(window, freq);
    EXPECT_LT(freq, gain);
    EXPECT_LT(gain, q);
    EXPECT_LT(q, mix) << "Out comes after the whole Main lane";
    EXPECT_LT(mix, pan);
    EXPECT_LT(pan, output);
    // The strip's chips come between the curve's icons and the Main lane.
    bool chipBetween = false;
    for (int i = window + 1; i < freq; ++i)
        chipBetween =
            chipBetween || dynamic_cast<synth::ui::EQBandStrip*>(stops[(size_t)i]->getParentComponent()) != nullptr;
    EXPECT_TRUE(chipBetween);
    // The open chip's power then headphones buttons follow that chip, before the next chip and the lanes.
    const int power = indexOf("eqChipPower");
    const int solo = indexOf("eqChipSolo");
    ASSERT_GE(power, 0) << "Tab reaches the power button";
    ASSERT_GE(solo, 0) << "Tab reaches the headphones button";
    auto* strip = firstOfType<synth::ui::EQBandStrip>(card);
    ASSERT_NE(strip, nullptr);
    EXPECT_EQ(stops[(size_t)power - 1], strip->getPowerButton().getParentComponent()) << "power follows its chip";
    EXPECT_EQ(solo, power + 1);
    EXPECT_LT(solo, freq);
}
