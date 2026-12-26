// NoteLengthKnobTests.cpp -- the synced LFO Rate and Delay Time: a length knob with S | T | D under it, standing where
// the free knob stands (docs/layout/module-card.md#faders-switches-and-steppers).

#include "../../../TestWait.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardBodyTestHelpers.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBodySwapTestSeam.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"

using namespace cardbody_test;
using synth::ui::NoteLengthKnob;
using synth::ui::NoteLengthSteps;

namespace {

juce::AudioParameterChoice* choiceParam(juce::AudioProcessor& module, const juce::String& id) {
    return dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&module, id));
}

struct Case {
    const char* type;
    const char* synced;
    const char* free;
    const char* sync;
};
const Case kCases[] = {{"LFO", "rateSync", "rateHz", "mode"}, {"Delay", "timeDiv", "time", "tempoSync"}};

struct Built {
    CardCanvas& canvas;
    NodeID id;
    ModuleComponent* card;
    NoteLengthKnob* knob;
    juce::AudioParameterChoice* param;
    juce::Slider* freeKnob;
    juce::AudioProcessorParameter* sync;

    void setSync(bool on) {
        sync->setValueNotifyingHost(on ? 1.0f : 0.0f);
        card->getCardBody()->flushPendingConditionUpdate();
    }
    void setName(const juce::String& name) {
        const int index = param->choices.indexOf(name);
        ASSERT_GE(index, 0) << name;
        param->setValueNotifyingHost(param->convertTo0to1((float)index));
        synth::test::flushMessageQueue();
    }
    juce::String name() const { return param->getCurrentChoiceName(); }
    void press(int key) { EXPECT_TRUE(knob->keyPressed(juce::KeyPress(key))); }
};

Built build(CardCanvas& canvas, const Case& c) {
    const auto id = canvas.add(synth::AIStateMapper::createModule(c.type), 0, 0);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    auto* body = card->getCardBody();
    Built built{canvas,
                id,
                card,
                dynamic_cast<NoteLengthKnob*>(body->findWidget(c.synced)),
                choiceParam(*canvas.processor(id), c.synced),
                dynamic_cast<juce::Slider*>(body->findWidget(c.free)),
                findParameterByID(canvas.processor(id), c.sync)};
    built.setSync(true);
    return built;
}

struct Gestures : juce::AudioProcessorParameter::Listener {
    int begun = 0;
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool starting) override { begun += starting ? 1 : 0; }
};

} // namespace

TEST(NoteLengthSteps, EveryEntryOfBothListsRoundTripsThroughFeelAndLength) {
    for (const auto* list : {&synth::envelopeNoteDivisions(), &synth::lfoRateDivisions()}) {
        const auto steps = NoteLengthSteps::of(*list);
        ASSERT_TRUE(steps.has_value());
        EXPECT_EQ(steps->count[0] + steps->count[1] + steps->count[2], list->size());
        for (int i = 0; i < list->size(); ++i) {
            SCOPED_TRACE((*list)[i]);
            EXPECT_EQ(steps->indexOf(steps->feelOf(i), steps->lengthOf(i)), i);
            const auto straight = (*list)[steps->indexOf(0, steps->lengthOf(i))];
            EXPECT_EQ((*list)[i].trimCharactersAtEnd("TD"), straight) << "the same length in every feel";
        }
    }
    const auto lfo = *NoteLengthSteps::of(synth::lfoRateDivisions());
    EXPECT_EQ(lfo.travel(), 11);
    EXPECT_EQ(lfo.count[1], 8) << "triplet and dotted stop at 1/1";
    EXPECT_FALSE(lfo.hasAllFeels(8));
    EXPECT_FALSE(NoteLengthSteps::of(juce::StringArray{"Sine", "Saw"}).has_value());
}

TEST(NoteLengthKnob, ItStandsExactlyWhereTheFreeKnobDoesWithThePickerUnderItAndAFlipResizesNothing) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        auto& picker = built.knob->getPicker();
        const auto cardBounds = built.card->getBounds();
        const auto knobBounds = built.knob->getBounds();
        EXPECT_TRUE(picker.isVisible());
        EXPECT_EQ(picker.getY(), knobBounds.getBottom() + NoteLengthKnob::kPickerGap);
        EXPECT_EQ(picker.getBounds().getCentreX(), knobBounds.getCentreX());
        EXPECT_TRUE(built.card->getLocalBounds().contains(picker.getBounds()));
        for (const auto& item : built.card->getCardBody()->getPlan().items)
            if (item.widget != nullptr && item.widget->isVisible() && item.widget != built.knob)
                EXPECT_FALSE(item.widget->getBounds().intersects(picker.getBounds())) << item.param->paramID;

        built.setSync(false);
        EXPECT_FALSE(built.knob->isVisible());
        EXPECT_FALSE(picker.isVisible()) << "the picker leaves with its knob";
        EXPECT_EQ(built.freeKnob->getBounds(), knobBounds) << "the same bounds, so nothing moves on a flip";
        EXPECT_EQ(built.card->getBounds(), cardBounds);
    }
}

// The on-card layout editor outlines the card's own cells: the length knob's holds its picker, and is the free knob's.
TEST(NoteLengthKnob, TheLayoutEditorsCellHoldsThePickerAndIsTheSameSizeWithSyncOnAndOff) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        const auto cellRect = [&built](const char* key) {
            for (const auto& cell : synth::ui::collectCells(*built.card))
                if (cell.key == key)
                    return cell.rect;
            return juce::Rectangle<int>();
        };
        const auto synced = cellRect(c.synced);
        EXPECT_TRUE(synced.contains(built.knob->getBounds()));
        EXPECT_TRUE(synced.contains(built.knob->getPicker().getBounds())) << synced.toString();
        built.setSync(false);
        EXPECT_EQ(cellRect(c.free), synced);
    }
}

TEST(NoteLengthKnob, KeysStepTheLengthAndMoveTheFeelEachAsOneGesture) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        built.setName("1/4");
        Gestures gestures;
        built.param->addListener(&gestures);
        built.press(juce::KeyPress::upKey);
        EXPECT_EQ(built.name(), "1/2");
        built.press(juce::KeyPress::rightKey);
        EXPECT_EQ(built.name(), "1/2T") << "Right moves the feel and keeps the length";
        built.press(juce::KeyPress::downKey);
        EXPECT_EQ(built.name(), "1/4T") << "Down steps the length and keeps the feel";
        built.press(juce::KeyPress::rightKey);
        EXPECT_EQ(built.name(), "1/4D");
        built.press(juce::KeyPress::leftKey);
        EXPECT_EQ(built.name(), "1/4T");
        EXPECT_EQ(gestures.begun, 5) << "one undo step a key";
        built.param->removeListener(&gestures);
    }
}

TEST(NoteLengthKnob, ATripletOrDottedStopsAtBothEndsWithoutLeavingItsFeel) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        for (const juce::String feel : {"T", "D"}) {
            built.setName("1/1" + feel);
            built.press(juce::KeyPress::upKey);
            EXPECT_EQ(built.name(), "1/1" + feel);
            built.press(juce::KeyPress::endKey);
            EXPECT_EQ(built.name(), "1/1" + feel);
            built.press(juce::KeyPress::homeKey);
            EXPECT_EQ(built.name(), "1/128" + feel);
            built.press(juce::KeyPress::downKey);
            EXPECT_EQ(built.name(), "1/128" + feel);
            // The end of the dial's travel (a drag to the stop) is 1/1 as well.
            built.knob->setValue(built.knob->proportionOfLengthToValue(1.0), juce::sendNotificationSync);
            EXPECT_EQ(built.name(), "1/1" + feel);
            EXPECT_EQ(built.knob->proportionOfLengthToValue(0.0), (double)built.param->choices.indexOf("1/128" + feel));
        }
    }
}

TEST(NoteLengthKnob, ALengthHasTheSameDialPlaceInEveryFeelAndPastOneBarOnlyStraightExists) {
    CardCanvas canvas;
    auto built = build(canvas, kCases[0]);
    ASSERT_NE(built.knob, nullptr);
    auto& picker = built.knob->getPicker();
    double place = -1.0;
    for (const char* name : {"1/4", "1/4T", "1/4D"}) {
        built.setName(name);
        const double now = built.knob->valueToProportionOfLength(built.knob->getValue());
        if (place >= 0.0)
            EXPECT_DOUBLE_EQ(now, place) << name;
        place = now;
    }
    built.setName("1/1");
    built.press(juce::KeyPress::upKey);
    EXPECT_EQ(built.name(), "2/1");
    EXPECT_TRUE(picker.getSegment(0)->isEnabled());
    EXPECT_FALSE(picker.getSegment(1)->isEnabled());
    EXPECT_FALSE(picker.getSegment(2)->isEnabled());
    EXPECT_EQ(picker.getTooltip(), "Triplet and dotted stop at 1/1");
    built.press(juce::KeyPress::rightKey);
    EXPECT_EQ(built.name(), "2/1") << "a dimmed feel takes no key";
    built.press(juce::KeyPress::endKey);
    EXPECT_EQ(built.name(), "8/1");
    built.press(juce::KeyPress::upKey);
    EXPECT_EQ(built.name(), "8/1");
    built.press(juce::KeyPress::homeKey);
    EXPECT_EQ(built.name(), "1/128");
    EXPECT_TRUE(picker.getSegment(1)->isEnabled());
    EXPECT_EQ(picker.getTooltip(), "Feel: S straight, T triplet, D dotted");
}

TEST(NoteLengthKnob, SyncedAndFreeValuesAreBothRememberedAndAFlipIsOneGesture) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        built.setName("1/8D");
        built.setSync(false);
        built.freeKnob->setValue(built.freeKnob->proportionOfLengthToValue(0.25), juce::sendNotificationSync);
        const double free = built.freeKnob->getValue();
        built.setSync(true);
        EXPECT_EQ(built.name(), "1/8D");
        built.setSync(false);
        EXPECT_NEAR(built.freeKnob->getValue(), free, 1.0e-6);
    }
}

TEST(NoteLengthKnob, TabReadsSyncThenTheKnobThenThePickerAndTheFreeKnobKeepsSyncBeforeIt) {
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        auto* button = built.card->getCardBody()->findWidget(c.sync);
        const auto at = [&built](const juce::Component* target) {
            const auto stops = built.card->getKeyboardControls();
            return (int)(std::find(stops.begin(), stops.end(), target) - stops.begin());
        };
        EXPECT_EQ(at(built.knob), at(button) + 1);
        EXPECT_EQ(at(&built.knob->getPicker()), at(button) + 2);
        built.setSync(false);
        EXPECT_EQ(at(built.freeKnob), at(button) + 1);
    }
}

TEST(NoteLengthKnob, AFlipKeepsTheDialAndCrossFadesTheNumberAndPicker) {
    synth::cardbody_test::setAnimateSwapOffScreen(true);
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        // A free value away from the length's place, so the pointer has somewhere to travel.
        built.freeKnob->setValue(built.freeKnob->proportionOfLengthToValue(0.2), juce::sendNotificationSync);
        synth::cardbody_test::stepSwap(*built.card, 10000.0);
        built.setSync(false);
        auto* free = dynamic_cast<synth::ui::CardKnobSlider*>(built.freeKnob);
        ASSERT_NE(free, nullptr);
        EXPECT_TRUE(synth::cardbody_test::isSwapRunning(*built.card));
        EXPECT_TRUE(synth::cardbody_test::swapGhostRects(*built.card).empty()) << "nothing shrinks away";
        EXPECT_TRUE(free->isVisible());
        EXPECT_FLOAT_EQ(free->getAlpha(), 1.0f);
        EXPECT_TRUE(free->getTransform().isIdentity()) << "nothing grows in";
        EXPECT_TRUE(free->valueGlide()->isActive()) << "the pointer glides from the length's place";
        synth::cardbody_test::stepSwap(*built.card, 10000.0);
        EXPECT_FALSE(synth::cardbody_test::isSwapRunning(*built.card));
        built.setSync(true);
        EXPECT_TRUE(built.knob->getPicker().isVisible());
        synth::cardbody_test::stepSwap(*built.card, 20000.0);
    }
    synth::cardbody_test::setAnimateSwapOffScreen(false);
}

// Part-way through a flip the number and picker are neither the old picture nor the new one, in both directions.
TEST(NoteLengthKnob, PartWayThroughAFlipTheNumberAndPickerAreBetweenTheTwoPictures) {
    synth::cardbody_test::setAnimateSwapOffScreen(true);
    const auto differ = [](const juce::Image& a, const juce::Image& b) {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                    return true;
        return false;
    };
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.type);
        CardCanvas canvas;
        auto built = build(canvas, c);
        ASSERT_NE(built.knob, nullptr);
        synth::cardbody_test::stepSwap(*built.card, 10000.0);
        const auto area = (built.knob->valueBox()->getBounds() + built.knob->getPosition())
                              .withBottom(built.knob->getPicker().getBottom());
        const auto picture = [&] { return built.card->createComponentSnapshot(area, true, 1.0f); };
        for (const bool on : {false, true}) {
            SCOPED_TRACE(on ? "sync on" : "sync off");
            const auto before = picture();
            built.setSync(on);
            synth::cardbody_test::stepSwap(*built.card, 50.0);
            const auto partWay = picture();
            synth::cardbody_test::stepSwap(*built.card, 10000.0);
            const auto after = picture();
            EXPECT_TRUE(differ(partWay, before)) << "the new picture is coming in";
            EXPECT_TRUE(differ(partWay, after)) << "the old picture has not gone at once";
        }
    }
    synth::cardbody_test::setAnimateSwapOffScreen(false);
}
