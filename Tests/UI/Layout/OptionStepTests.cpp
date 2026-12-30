// OptionStepTests.cpp -- Option+arrows step to the neighbouring control from every stop of every dialog and module
// card, one that keeps its plain arrows included, so no control is a trap (docs/control/keyboard-rules.md). Dialogs
// come from the theme sweep registry and cards from the module factory, so a new one is swept without being listed.
// Side panes built on PaneKeys are held to the same rule by PaneKeysWalk.h. Where an item has the keys, Option+arrows
// still move it: that half is tested beside the other meaning of each surface.
#include "../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "../Theme/ThemeSweep/ThemeSweepSurfaces.h"
#include "KeyboardReachFixture.h"
#include "RealKeyDelivery.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ArrowKeyNavigation.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/ModuleViews/EQBandStrip.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include <gtest/gtest.h>

using namespace synth::test::real_keys;
using synth::test::theme_sweep::buildCard;
using synth::test::theme_sweep::dialogSurfaces;
using synth::test::theme_sweep::moduleTypeNames;
using synth::test::theme_sweep::SweepEnvironment;

namespace {

juce::KeyPress option(int code) { return juce::KeyPress(code, juce::ModifierKeys::altModifier, 0); }
const juce::KeyPress kOptionUp = option(juce::KeyPress::upKey);
const juce::KeyPress kOptionDown = option(juce::KeyPress::downKey);
const juce::KeyPress kTab(juce::KeyPress::tabKey);
const juce::KeyPress kShiftTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);

juce::String nameOf(const juce::Component& c) {
    return c.getTitle().isNotEmpty() ? c.getTitle() : c.getName() + " " + c.getComponentID();
}

bool holds(const juce::Component& stop, const juce::Component* focused) {
    return focused != nullptr && (&stop == focused || stop.isParentOf(focused));
}

// A curve and the EQ's band chips are points: Option+arrows move them (keyboard-rules.md), so they are left by Tab.
bool isPointItem(const juce::Component& c) {
    // The curve editor is matched by its type name: its header is too widely reaching to include for a cast.
    const juce::String type(typeid(c).name());
    if (type.contains("CurveEditorComponent") || type.contains("ShapeDropCurve") ||
        dynamic_cast<const EQCurveComponent*>(&c) != nullptr)
        return true;
    return c.findParentComponentOfClass<synth::ui::EQBandStrip>() != nullptr && c.getTitle().startsWith("Band ");
}

// The nearest stop after (step 1) or before (step -1) `from` that can be used now, or -1.
int usableStop(const std::vector<juce::Component*>& stops, size_t from, int step) {
    for (int i = static_cast<int>(from) + step; i >= 0 && i < static_cast<int>(stops.size()); i += step)
        if (stops[static_cast<size_t>(i)]->isVisible() && stops[static_cast<size_t>(i)]->isEnabled())
            return i;
    return -1;
}

class OptionStepDialogs : public KeyboardReachDialogFixture {};

} // namespace

TEST(OptionStep, IsExactlyOptionAndATextFieldKeepsItsWordSteps) {
    juce::Component control;
    juce::TextEditor editor;
    EXPECT_EQ(synth::ui::optionStepDirection(kOptionUp, &control), -1);
    EXPECT_EQ(synth::ui::optionStepDirection(kOptionDown, &control), 1);
    EXPECT_EQ(synth::ui::optionStepDirection(option(juce::KeyPress::leftKey), &control), -1);
    EXPECT_EQ(synth::ui::optionStepDirection(option(juce::KeyPress::rightKey), &control), 1);
    EXPECT_EQ(synth::ui::optionStepDirection(option(juce::KeyPress::leftKey), &editor), 0);
    EXPECT_EQ(synth::ui::optionStepDirection(kOptionDown, &editor), 1);
    EXPECT_EQ(synth::ui::optionStepDirection(juce::KeyPress(juce::KeyPress::downKey), &control), 0);
    const int shiftToo = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
    EXPECT_EQ(synth::ui::optionStepDirection(juce::KeyPress(juce::KeyPress::downKey, shiftToo, 0), &control), 0);
}

TEST(OptionStep, StepsOffASettingsControlThatKeepsItsPlainArrows) {
    juce::Component scope;
    scope.setSize(200, 200);
    juce::Slider slider;
    juce::TextButton next("Next");
    for (auto* c : std::initializer_list<juce::Component*>{&slider, &next}) {
        scope.addAndMakeVisible(c);
        c->setWantsKeyboardFocus(true);
    }
    slider.setBounds(0, 0, 100, 20);
    next.setBounds(0, 30, 100, 20);
    synth::ui::ArrowKeyNavigation navigation(scope);
    juce::Component* focused = &slider;
    navigation.setFocusHooksForTest({[&focused] { return focused; }, [&focused](juce::Component& c) { focused = &c; }});

    EXPECT_FALSE(static_cast<juce::Component&>(slider).keyPressed(kOptionDown)) << "the slider lets Option through";
    EXPECT_TRUE(navigation.keyPressed(kOptionDown, &scope));
    EXPECT_EQ(focused, &next);
    EXPECT_FALSE(navigation.keyPressed(kOptionDown, &scope)) << "at the end the key goes on to the window";
    EXPECT_EQ(focused, &next);
    EXPECT_TRUE(navigation.keyPressed(kOptionUp, &scope));
    EXPECT_EQ(focused, &slider);
}

TEST_F(OptionStepDialogs, OptionDownAndUpStepFromEveryControlOfEveryDialog) {
    const auto theme = synth::test::theme_sweep::sweepThemes().front();
    int walked = 0;
    for (const auto& surface : dialogSurfaces()) {
        if (!surface.open)
            continue;
        SweepEnvironment env(theme);
        auto* window = surface.open(env);
        ASSERT_NE(window, nullptr) << surface.name;
        synth::test::flushMessageQueue();
        auto* resizable = dynamic_cast<juce::ResizableWindow*>(window);
        auto& root = resizable != nullptr && resizable->getContentComponent() != nullptr
                         ? *resizable->getContentComponent()
                         : *window;
        const auto stops = synth::ui::tabStopsOf(root);
        for (size_t i = 0; i + 1 < stops.size(); ++i) {
            if (isPointItem(*stops[i]) || !takeFocus(*stops[i]))
                continue;
            // Focus can grey other stops: on a morph map's ring it shows the blend, and the buttons that act on one
            // shape go off. So the expected neighbour is the nearest one that is usable at the moment of the press.
            const int next = usableStop(stops, i, 1);
            if (next < 0)
                continue;
            auto& after = *stops[static_cast<size_t>(next)];
            ++walked;
            deliver(*stops[i], kOptionDown);
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            EXPECT_TRUE(holds(after, focused))
                << surface.name << " / " << nameOf(*stops[i]) << ": Option+Down did not reach " << nameOf(after) << " ("
                << typeid(after).name() << ")";
            if (!holds(after, focused) || isPointItem(after))
                continue;
            const int back = usableStop(stops, static_cast<size_t>(next), -1);
            ASSERT_GE(back, 0) << surface.name << " / " << nameOf(after);
            deliver(after, kOptionUp);
            EXPECT_TRUE(holds(*stops[static_cast<size_t>(back)], juce::Component::getCurrentlyFocusedComponent()))
                << surface.name << " / " << nameOf(after) << ": Option+Up did not come back to "
                << nameOf(*stops[static_cast<size_t>(back)]);
        }
    }
    EXPECT_GT(walked, 20) << "the sweep walked the dialogs";
}

TEST(OptionStepCards, OptionDownAndUpWalkEveryControlOfEveryModuleCard) {
    // Keys go from the control up to its card, as the window delivers them.
    const auto deliverUp = [](juce::Component& from, juce::Component& card, const juce::KeyPress& key) {
        for (auto* c = &from; c != nullptr; c = c->getParentComponent())
            if (c->keyPressed(key) || c == &card)
                return;
    };
    for (const auto& type : moduleTypeNames()) {
        std::string whyNot;
        auto rig = buildCard(type, whyNot);
        ASSERT_NE(rig, nullptr) << type << ": " << whyNot;
        auto* card = dynamic_cast<ModuleComponent*>(&rig->card());
        ASSERT_NE(card, nullptr) << type;
        card->setRecordFocusForTest(true);
        const auto stops = card->getKeyboardControls();
        if (stops.empty() || !card->enterFromKeyboard())
            continue;
        for (size_t i = 0; i + 1 < stops.size(); ++i) {
            // A point keeps Option for moving itself, so it is left with Tab.
            deliverUp(*stops[i], *card, isPointItem(*stops[i]) ? kTab : kOptionDown);
            EXPECT_EQ(card->getRecordedFocusForTest(), stops[i + 1])
                << type << " / " << nameOf(*stops[i]) << ": Option+Down did not step on to " << nameOf(*stops[i + 1])
                << " but to "
                << (card->getRecordedFocusForTest() != nullptr ? nameOf(*card->getRecordedFocusForTest()) : "nothing");
        }
        for (size_t i = stops.size(); i-- > 1;) {
            deliverUp(*stops[i], *card, isPointItem(*stops[i]) ? kShiftTab : kOptionUp);
            EXPECT_EQ(card->getRecordedFocusForTest(), stops[i - 1])
                << type << " / " << nameOf(*stops[i]) << ": Option+Up did not step back";
        }
    }
}
