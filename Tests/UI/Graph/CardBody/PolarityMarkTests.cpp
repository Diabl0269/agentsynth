// PolarityMarkTests.cpp -- a Macros controller set to Bi carries a mark on its control and a sign on its jack
// (docs/layout/polarity-mark.md), end to end on real cards: the right-click "Bipolar" item through the real mouse
// path, the fade on a flip and on its undo, the names a screen reader hears, the signed value, every built-in layout
// (Row, Grid, Faders, XY), the keyboard path to the item, a card built for a project that was saved bipolar, and the XY
// pad's strips, chip words and Y key.
//
// Also: every card body host (a module card and a folded macro's face) answers a polarity chip click, the U key and
// undo the same way, on the face with a knob added by "+ New knob of your own"; and a source guard that no host
// leaves a CardBodyHost call empty without a reason.

#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/PressProbe.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "CardBodyTestHelpers.h"
#include "MacroFace.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/OscillatorModule.h"
#include "ProjectBundle.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeInput.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardLayoutOverride.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/PolarityChip.h"
#include "UI/Graph/CardBody/PolarityMarks.h"
#include "UI/Graph/CardBody/PolarityMenuItem.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutAddPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditor.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/PolarityJackMark.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/ModuleViews/MorphMap/MorphPlot.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BipolarMark.h"
#include "UI/Theme/ThemeManager.h"
#include <gtest/gtest.h>
#include <regex>

using namespace cardbody_test;

namespace {

synth::CardLayout macrosPreset(const juce::String& name) {
    for (const auto& [preset, layout] : synth::DefaultCardLayouts::builtIn().find("Macros")->presets)
        if (preset == name)
            return layout;
    ADD_FAILURE() << "no Macros preset " << name;
    return {};
}

// Animating off screen for the test's lifetime, so a flip fades as it does on a card the user sees.
struct AnimateOffScreen {
    AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }
};

struct MacrosCard {
    CardCanvas canvas;
    NodeID id;
    MacroControlModule* module = nullptr;

    explicit MacrosCard(std::optional<synth::CardLayout> layout = std::nullopt,
                        std::function<void(MacroControlModule&)> saved = {}) {
        auto macros = std::make_unique<MacroControlModule>();
        module = macros.get();
        if (saved)
            saved(*module); // the state a project load sets before the card exists
        id = canvas.add(std::move(macros), 400, 300, std::move(layout));
        canvas.editor.updateComponents();
    }

    ModuleComponent& card() { return *canvas.card(id); }
    synth::PolarityMarks& marks() { return *card().getCardBody()->polarityMarksForTest(); }
    juce::Component* widget(const juce::String& paramId) { return card().getCardBody()->findWidget(paramId); }
    juce::Slider& slider(const juce::String& paramId) { return *dynamic_cast<juce::Slider*>(widget(paramId)); }
    synth::ui::CardXYPad* pad() {
        for (auto* child : card().getChildren())
            if (auto* p = dynamic_cast<synth::ui::CardXYPad*>(child))
                return p;
        return nullptr;
    }
    juce::StringArray jackNames() {
        juce::StringArray names;
        for (auto* port : card().getPortAccessiblesForTest())
            names.add(port->getTitle());
        return names;
    }
    void setBipolar(int index, bool on) {
        module->getBipolarParameter(index)->setValueNotifyingHost(on ? 1.0f : 0.0f);
        marks().refreshNow(); // the listener's async hop, run now
    }
};

// The right-click menu of `control` on the card, through the real mouse handlers.
juce::PopupMenu menuOf(ModuleComponent& card, juce::Component& control) { return rightClickOnCard(card, control); }

} // namespace

TEST(PolarityMark, OnlyASourceWhosePolarityIsASwitchCountsAndItsJackNameSaysItsRange) {
    MacroControlModule macros;
    LFOModule lfo;
    OscillatorModule osc;
    EXPECT_EQ(synth::switchablePolarity(macros, 0), std::optional<bool>(false));
    EXPECT_EQ(synth::switchablePolarity(lfo, 0), std::optional<bool>(true)) << "an LFO starts bipolar";
    EXPECT_FALSE(synth::switchablePolarity(osc, 0).has_value()) << "an oscillator's range is fixed by what it is";
    EXPECT_EQ(synth::polarityRangeWords(macros, 0), ", 0 to 1");
    EXPECT_EQ(synth::polarityRangeWords(lfo, 0), ", bipolar, -1 to +1");
    EXPECT_EQ(synth::polarityRangeWords(osc, 0), "");
}

TEST(PolarityMark, TheRightClickBipolarItemFlipsTheControllerAndTheMarkFadesInThenUndoFadesItOut) {
    AnimateOffScreen animate;
    synth::ui::setReducedMotionForTest(false);
    MacrosCard c;
    auto* knob = c.widget("macro1");
    ASSERT_NE(knob, nullptr);

    auto menu = menuOf(c.card(), *knob);
    const auto* item = menuItem(menu, synth::kBipolarMenuItem);
    ASSERT_NE(item, nullptr) << "a Macros knob's menu offers Bipolar";
    EXPECT_FALSE(item->isTicked) << "a new controller is unipolar";
    item->action();
    EXPECT_TRUE(c.module->isBipolar(0));
    EXPECT_EQ(c.widget("macro1"), knob) << "a flip keeps the card: nothing rebuilds";

    c.marks().refreshNow();
    ASSERT_TRUE(c.marks().isFading()) << "the mark fades in, it does not pop";
    c.marks().stepForTest(synth::PolarityMarks::kMs * 0.5);
    const float half = synth::theme::bipolarMarkOf(*knob);
    EXPECT_GT(half, 0.05f);
    EXPECT_LT(half, 0.98f);
    EXPECT_FLOAT_EQ(c.marks().mark(0), half) << "the jack's sign and the knob's mark fade together";
    c.marks().stepForTest(synth::PolarityMarks::kMs + 1.0);
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*knob), 1.0f);
    EXPECT_FLOAT_EQ(c.marks().mark(1), 0.0f) << "only the flipped controller is marked";

    menu = menuOf(c.card(), *knob);
    ASSERT_NE(menuItem(menu, synth::kBipolarMenuItem), nullptr);
    EXPECT_TRUE(menuItem(menu, synth::kBipolarMenuItem)->isTicked) << "the tick says it is on";

    ASSERT_TRUE(c.canvas.undo.undo());
    EXPECT_FALSE(c.module->isBipolar(0)) << "the flip is one undo step";
    ASSERT_EQ(c.widget("macro1"), knob) << "an undo of a flip keeps the card too, so the mark can fade";
    c.marks().refreshNow();
    ASSERT_TRUE(c.marks().isFading()) << "undo fades the mark out the way the flip faded it in";
    c.marks().stepForTest(synth::PolarityMarks::kMs + 1.0);
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*knob), 0.0f);

    ASSERT_TRUE(c.canvas.undo.redo());
    EXPECT_TRUE(c.module->isBipolar(0));
    synth::ui::setReducedMotionForTest(std::nullopt);
}

TEST(PolarityMark, WithAnimationsOffOrOffScreenTheMarkLandsAtOnce) {
    MacrosCard c; // not showing, and nothing forces it to animate
    c.setBipolar(0, true);
    EXPECT_FALSE(c.marks().isFading());
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*c.widget("macro1")), 1.0f);
}

TEST(PolarityMark, ABipolarKnobSaysBipolarInItsNameAndReadsItsValueSignedBothWays) {
    MacrosCard c;
    auto& knob = c.slider("macro1");
    EXPECT_FALSE(knob.getTitle().contains("bipolar")) << knob.getTitle();
    EXPECT_FALSE(knob.getTextFromValue(0.35).startsWith("-"));

    c.setBipolar(0, true);
    EXPECT_TRUE(knob.getTitle().endsWith(", bipolar")) << knob.getTitle();
    EXPECT_EQ(knob.getTextFromValue(0.35), "-30 %") << "0.35 sends -0.3";
    EXPECT_EQ(knob.getTextFromValue(0.5), "0 %");
    EXPECT_EQ(knob.getTextFromValue(1.0), "100 %");
    EXPECT_NEAR(knob.getValueFromText("-30"), 0.35, 1.0e-6) << "typed text reads the same way back";
    EXPECT_NEAR(knob.getValueFromText("50 %"), 0.75, 1.0e-6);

    c.setBipolar(0, false);
    EXPECT_FALSE(knob.getTitle().contains("bipolar"));
    EXPECT_EQ(knob.getTextFromValue(0.35), "35 %");
}

TEST(PolarityMark, TheJackNameSaysItsRangeAndFollowsAFlip) {
    MacrosCard c;
    const auto name = c.module->getMacroName(0);
    EXPECT_TRUE(c.jackNames().contains(name + " output, 0 to 1")) << c.jackNames().joinIntoString("|");
    c.setBipolar(0, true);
    EXPECT_TRUE(c.jackNames().contains(name + " output, bipolar, -1 to +1")) << c.jackNames().joinIntoString("|");
}

TEST(PolarityMark, TheFadersPresetMarksTheFaderAndReadsItSigned) {
    MacrosCard c(macrosPreset("Faders"));
    auto& fader = c.slider("macro2");
    ASSERT_TRUE(fader.isVertical());
    c.setBipolar(1, true);
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(fader), 1.0f);
    EXPECT_TRUE(fader.getTitle().endsWith(", bipolar"));
    EXPECT_EQ(fader.getTextFromValue(0.25), "-50 %") << "the fader keeps its own value text";
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(c.slider("macro1")), 0.0f);
}

TEST(PolarityMark, AnXYPadAxisSetToBiShowsItsZeroLineAndSaysBipolarOnlyInItsName) {
    MacrosCard c(macrosPreset("XY"));
    ASSERT_NE(c.pad(), nullptr);
    c.setBipolar(1, true); // the Y axis
    EXPECT_FLOAT_EQ(c.pad()->getBipolarMarkX(), 0.0f);
    EXPECT_FLOAT_EQ(c.pad()->getBipolarMarkY(), 1.0f);
    const auto yName = c.module->getMacroName(1);
    EXPECT_TRUE(c.pad()->getTitle().contains(yName + " bipolar ")) << c.pad()->getTitle();
    EXPECT_FALSE(c.pad()->describe().contains("bipolar")) << "the readout has room for the numbers only";
}

TEST(PolarityMark, EachXYPadAxisSubmenuCarriesBipolarAndShiftF10ReachesIt) {
    MacrosCard c(macrosPreset("XY"));
    auto* pad = c.pad();
    ASSERT_NE(pad, nullptr);
    const auto menu = menuOf(c.card(), *pad);
    int axes = 0;
    juce::PopupMenu::MenuItemIterator it(menu);
    while (it.next())
        if (it.getItem().subMenu != nullptr && menuItem(*it.getItem().subMenu, synth::kBipolarMenuItem) != nullptr)
            ++axes;
    EXPECT_EQ(axes, 2) << "both axes";

    // The keyboard: Tab to the pad, then the context-menu key opens the same menu beside it.
    c.card().setRecordFocusForTest(true);
    ASSERT_TRUE(c.card().enterFromKeyboard());
    for (int i = 0; i < 20 && c.card().getRecordedFocusForTest() != pad; ++i)
        c.card().keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
    ASSERT_EQ(c.card().getRecordedFocusForTest(), pad) << "the pad is a Tab stop";
    bool opened = false;
    c.card().setShowContextMenuHookForTest([&](juce::PopupMenu& m) {
        juce::PopupMenu::MenuItemIterator items(m);
        while (items.next())
            opened = opened || (items.getItem().subMenu != nullptr &&
                                menuItem(*items.getItem().subMenu, synth::kBipolarMenuItem) != nullptr);
    });
    EXPECT_TRUE(c.card().showFocusedControlMenu());
    c.card().setShowContextMenuHookForTest(nullptr);
    EXPECT_TRUE(opened);
}

TEST(PolarityMark, AFocusedKnobsContextMenuKeyOpensTheMenuWithBipolar) {
    MacrosCard c;
    c.card().setRecordFocusForTest(true);
    ASSERT_TRUE(c.card().enterFromKeyboard());
    auto* knob = c.widget("macro1");
    for (int i = 0; i < 20 && c.card().getRecordedFocusForTest() != knob; ++i)
        c.card().keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
    ASSERT_EQ(c.card().getRecordedFocusForTest(), knob);
    const juce::PopupMenu::Item* found = nullptr;
    juce::PopupMenu captured;
    c.card().setShowContextMenuHookForTest([&](juce::PopupMenu& m) { captured = m; });
    EXPECT_TRUE(c.card().showFocusedControlMenu());
    c.card().setShowContextMenuHookForTest(nullptr);
    found = menuItem(captured, synth::kBipolarMenuItem);
    ASSERT_NE(found, nullptr);
    found->action();
    EXPECT_TRUE(c.module->isBipolar(0));
}

TEST(PolarityMark, ACardBuiltForAProjectSavedBipolarShowsItsMarksAtOnceWithoutAFade) {
    AnimateOffScreen animate; // even where a flip would fade, a card being built does not
    MacrosCard c(macrosPreset("Row"),
                 [](MacroControlModule& m) { m.getBipolarParameter(2)->setValueNotifyingHost(1.0f); });
    EXPECT_FALSE(c.marks().isFading());
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*c.widget("macro3")), 1.0f);
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*c.widget("macro1")), 0.0f);
    EXPECT_TRUE(c.slider("macro3").getTitle().endsWith(", bipolar"));
    EXPECT_TRUE(c.jackNames().contains(c.module->getMacroName(2) + " output, bipolar, -1 to +1"));
}

TEST(PolarityMark, APresetSwitchKeepsTheMarkOnTheRebuiltControls) {
    MacrosCard c;
    c.setBipolar(0, true);
    c.canvas.editor.updateComponents();
    synth::setCardLayoutOverride(c.canvas.engine.getGraph(), nullptr, c.id, macrosPreset("Faders"));
    c.canvas.editor.updateComponents();
    auto* fader = dynamic_cast<juce::Slider*>(c.widget("macro1"));
    ASSERT_NE(fader, nullptr);
    EXPECT_TRUE(fader->isVertical());
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*fader), 1.0f);
}

TEST(PolarityMark, TheLfoJackNameFollowsItsBipolarSwitch) {
    CardCanvas canvas;
    auto lfo = std::make_unique<LFOModule>();
    auto* module = lfo.get();
    const auto id = canvas.add(std::move(lfo), 0, 0);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    const auto names = [card] {
        juce::StringArray out;
        for (auto* port : card->getPortAccessiblesForTest())
            out.add(port->getTitle());
        return out;
    };
    EXPECT_TRUE(names().contains("CV output, bipolar, -1 to +1")) << names().joinIntoString("|");
    auto* marks = card->getCardBody()->polarityMarksForTest();
    ASSERT_NE(marks, nullptr);
    EXPECT_FLOAT_EQ(marks->mark(0), 1.0f);
    for (auto* p : module->getParameters())
        if (auto* b = dynamic_cast<juce::AudioParameterBool*>(p); b != nullptr && b->paramID == "bipolar")
            b->setValueNotifyingHost(0.0f);
    marks->refreshNow();
    EXPECT_TRUE(names().contains("CV output, 0 to 1")) << names().joinIntoString("|");
    EXPECT_FLOAT_EQ(marks->mark(0), 0.0f);
}

TEST(PolarityMark, TheJackSignTakesTheLabelsRightEndAndTheNameMovesLeftWithTheFade) {
    const juce::Point<int> dot{300, 100};
    const auto plain = synth::ui::outputJackLabelBounds(dot, 0.0f);
    EXPECT_EQ(plain, synth::ui::jackLabelBounds(dot, false));
    EXPECT_EQ(synth::ui::outputJackLabelBounds(dot, 1.0f).getRight(),
              plain.getRight() - synth::ui::kPolarityJackSignWidth);
    EXPECT_EQ(synth::ui::polarityJackSignBounds(dot).getRight(), plain.getRight());
    EXPECT_EQ(synth::ui::polarityJackSign(), juce::String(juce::CharPointer_UTF8("\xc2\xb1")));
}

namespace {

// A button's own click handler: triggerClick() only posts the click for the next message-loop turn.
synth::PolarityChip* chipOn(juce::Component* control, int index) {
    return control != nullptr ? synth::PolarityChip::of(*control, index) : nullptr;
}

// The chip's centre in card pixels: what a pointer aims at.
juce::Point<int> centreOnCard(ModuleComponent& card, juce::Component& chip) {
    return card.getLocalPoint(&chip, chip.getLocalBounds().getCentre());
}

} // namespace

TEST(PolarityChip, EveryViewCarriesAChipOnItsControlThatAPointerReaches) {
    for (const char* name : {"Row", "Grid", "Faders"}) {
        MacrosCard c(macrosPreset(name));
        for (int i = 0; i < 3; ++i) {
            auto* chip = chipOn(c.widget("macro" + juce::String(i + 1)), i);
            ASSERT_NE(chip, nullptr) << name << " macro " << i + 1;
            EXPECT_FALSE(chip->getToggleState());
            EXPECT_FALSE(chip->getWantsKeyboardFocus()) << "the key reaches it from the control; no extra Tab stops";
            EXPECT_EQ(c.card().getComponentAt(centreOnCard(c.card(), *chip)), chip) << name << " macro " << i + 1;
        }
    }
    MacrosCard xy(macrosPreset("XY"));
    ASSERT_NE(xy.pad(), nullptr);
    auto* x = chipOn(xy.pad(), 0);
    auto* y = chipOn(xy.pad(), 1);
    ASSERT_NE(x, nullptr);
    ASSERT_NE(y, nullptr);
    EXPECT_NE(x->getBounds(), y->getBounds());
    EXPECT_EQ(xy.card().getComponentAt(centreOnCard(xy.card(), *x)), x);
    EXPECT_EQ(xy.card().getComponentAt(centreOnCard(xy.card(), *y)), y);
}

TEST(PolarityChip, AClickFlipsTheControllerAsOneUndoStepAndTheChipFollowsUndoAndRedo) {
    MacrosCard c;
    auto* chip = chipOn(c.widget("macro1"), 0);
    ASSERT_NE(chip, nullptr);
    chip->onClick();
    EXPECT_TRUE(c.module->isBipolar(0));
    c.marks().refreshNow();
    EXPECT_TRUE(chip->getToggleState()) << "lit while bipolar";
    EXPECT_TRUE(chip->getTitle().endsWith(" Bi")) << chip->getTitle();
    EXPECT_TRUE(c.slider("macro1").getTitle().endsWith(", bipolar")) << "the screen reader says Pan, bipolar";
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*c.widget("macro1")), 1.0f);

    ASSERT_TRUE(c.canvas.undo.undo());
    EXPECT_FALSE(c.module->isBipolar(0)) << "one undo reverts the one click";
    c.marks().refreshNow();
    EXPECT_FALSE(chip->getToggleState());
    ASSERT_TRUE(c.canvas.undo.redo());
    c.marks().refreshNow();
    EXPECT_TRUE(chip->getToggleState());

    chip->onClick();
    EXPECT_FALSE(c.module->isBipolar(0)) << "a second click goes back to unipolar";
}

TEST(PolarityChip, TheMenuItemAndAnOutsideWriteMoveTheChipToo) {
    MacrosCard c(macrosPreset("Faders"));
    auto* chip = chipOn(c.widget("macro2"), 1);
    ASSERT_NE(chip, nullptr);
    c.setBipolar(1, true); // what Edit Layout's Uni / Bi switch and automation write
    EXPECT_TRUE(chip->getToggleState());
    auto menu = menuOf(c.card(), *c.widget("macro2"));
    menuItem(menu, synth::kBipolarMenuItem)->action();
    c.marks().refreshNow();
    EXPECT_FALSE(chip->getToggleState()) << "the menu's item flipped it back";
}

TEST(PolarityChip, ATwoAxisPadFlipsEachAxisOnItsOwnChip) {
    MacrosCard c(macrosPreset("XY"));
    chipOn(c.pad(), 1)->onClick();
    EXPECT_TRUE(c.module->isBipolar(1));
    EXPECT_FALSE(c.module->isBipolar(0));
    c.marks().refreshNow();
    EXPECT_FLOAT_EQ(c.pad()->getBipolarMarkY(), 1.0f);
    EXPECT_TRUE(chipOn(c.pad(), 1)->getToggleState());
    EXPECT_FALSE(chipOn(c.pad(), 0)->getToggleState());
}

TEST(PolarityChip, TheKeyFlipsTheFocusedControlAndLeavesATextFieldAlone) {
    ShortcutManager shortcuts;
    MacrosCard c;
    auto& keys = c.canvas.editor.getCardKeyboard();
    keys.setShortcutManager(&shortcuts);
    EXPECT_EQ(shortcuts.getBinding("cardTogglePolarity"), juce::KeyPress('u'));
    auto* knob = c.widget("macro3");
    EXPECT_TRUE(keys.canTogglePolarity(knob));
    EXPECT_TRUE(keys.togglePolarity(knob));
    EXPECT_TRUE(c.module->isBipolar(2));
    EXPECT_FALSE(c.module->isBipolar(0));
    EXPECT_TRUE(chipOn(knob, 2)->getTooltip().endsWith("(U)")) << chipOn(knob, 2)->getTooltip();
    shortcuts.setBinding("cardTogglePolarity", juce::KeyPress('q'));
    EXPECT_TRUE(chipOn(knob, 2)->getTooltip().endsWith("(Q)")) << "a rebind follows";

    juce::TextEditor typing;
    c.card().addAndMakeVisible(typing);
    EXPECT_FALSE(keys.canTogglePolarity(&typing));
    EXPECT_FALSE(keys.togglePolarity(nullptr));
    c.card().removeChildComponent(&typing);
    keys.setShortcutManager(nullptr);

    MacrosCard xy(macrosPreset("XY"));
    EXPECT_TRUE(xy.canvas.editor.getCardKeyboard().togglePolarity(xy.pad()));
    EXPECT_TRUE(xy.module->isBipolar(0)) << "the pad itself flips its X axis";
}

namespace {

juce::Image picture(juce::Component& component) {
    juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    component.paintEntireComponent(g, false);
    return image;
}

juce::Label* valueBoxOf(juce::Slider& slider) {
    for (auto* child : slider.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child))
            return box;
    return nullptr;
}

} // namespace

// The value under a fader is plain text: beside its digits and the chip, the box paints the card and nothing else.
TEST(PolarityChip, AFadersValueSitsOnTheCardWithNoBoxBehindItInEveryTheme) {
    for (const char* themeId : {"obsidian", "neon", "warm", "daylight"}) {
        synth::theme::ThemeManager themes;
        themes.setActiveTheme(themeId);
        synth::theme::AppLookAndFeel laf;
        laf.applyTheme(themes.getActiveTheme());
        MacrosCard c(macrosPreset("Faders"));
        c.card().setLookAndFeel(&laf);
        c.setBipolar(1, true);
        for (const char* id : {"macro1", "macro2"}) {
            auto& fader = c.slider(id);
            auto* box = valueBoxOf(fader);
            ASSERT_NE(box, nullptr) << themeId << " " << id;
            const auto area = c.card().getLocalArea(&fader, box->getBounds());
            const auto with = picture(c.card());
            fader.setVisible(false);
            const auto without = picture(c.card());
            fader.setVisible(true);
            int differing = 0;
            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (const int x : {area.getX(), area.getX() + 1, area.getRight() - 2, area.getRight() - 1})
                    differing += with.getPixelAt(x, y) != without.getPixelAt(x, y) ? 1 : 0;
            EXPECT_EQ(differing, 0) << themeId << " " << id << ": a box is painted behind the value";
        }
        // The slider rebuilds its value box on a look change: still no box, and the chip stays above it.
        c.slider("macro2").sendLookAndFeelChange();
        auto* box = valueBoxOf(c.slider("macro2"));
        ASSERT_NE(box, nullptr);
        EXPECT_TRUE(box->findColour(juce::Label::backgroundColourId).isTransparent()) << themeId;
        auto* chip = chipOn(c.widget("macro2"), 1);
        ASSERT_NE(chip, nullptr);
        EXPECT_EQ(c.card().getComponentAt(centreOnCard(c.card(), *chip)), chip) << themeId;
        c.card().setLookAndFeel(nullptr);
    }
}

// ---- The XY pad with its chips: they stay off the plot, say Uni or Bi, and a flip reaches the CV ------------------

namespace {

constexpr int kPadHeight = 156; // strip, plot, strip and readout

juce::Rectangle<float> cursorAt(const synth::ui::CardXYPad& pad, float x, float y) {
    const float r = synth::ui::morphplot::kCursorRadius + 1.0f; // the ring and half its stroke
    return juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(pad.pixelsFor(x, y));
}

// The CV macro `index` sends once its smoothing has settled.
float cvOut(MacroControlModule& module, int index) {
    juce::AudioBuffer<float> buffer(MacroControlModule::kMaxMacros, 512);
    juce::MidiBuffer midi;
    module.prepareToPlay(48000.0, 512);
    for (int block = 0; block < 4; ++block) {
        buffer.clear();
        module.processBlock(buffer, midi);
    }
    return buffer.getSample(index, 511);
}

void dragTo(synth::ui::CardXYPad& pad, float x, float y) {
    pad.onGestureStart();
    pad.setValues(x, y);
    pad.onMoved(x, y);
    pad.onGestureEnd();
}

juce::AudioParameterFloat* knobOf(juce::AudioProcessor& module, const juce::String& id) {
    for (auto* p : module.getParameters())
        if (auto* knob = dynamic_cast<juce::AudioParameterFloat*>(p); knob != nullptr && knob->paramID == id)
            return knob;
    return nullptr;
}

} // namespace

TEST(CardBodyOverlap, TheMacroXYPadCursorNeverPassesUnderAChip) {
    MacrosCard c(macrosPreset("XY"));
    auto* pad = c.pad();
    ASSERT_NE(pad, nullptr);
    EXPECT_EQ(pad->getHeight(), kPadHeight);
    for (const bool bipolar : {false, true}) {
        c.setBipolar(0, bipolar);
        c.setBipolar(1, bipolar);
        for (int i = 0; i < 2; ++i) {
            auto* chip = chipOn(pad, i);
            ASSERT_NE(chip, nullptr);
            EXPECT_TRUE(pad->getLocalBounds().contains(chip->getBounds()));
            EXPECT_FALSE(chip->getBounds().toFloat().intersects(pad->plateArea())) << "chip " << i << " over the plot";
            const juce::Point<float> spots[] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.5f}};
            for (const auto& at : spots) {
                const auto cursor = cursorAt(*pad, at.x, at.y);
                EXPECT_FALSE(cursor.intersects(chip->getBounds().toFloat())) << at.x << "," << at.y << " chip " << i;
                EXPECT_TRUE(pad->plateArea().contains(cursor)) << at.x << "," << at.y;
            }
        }
        EXPECT_FALSE(chipOn(pad, 0)->getBounds().intersects(chipOn(pad, 1)->getBounds()));
    }
}

TEST(CardBodyOverlap, TheMacroXYPadCardMeasuresTheHeightItBuilds) {
    MacrosCard c(macrosPreset("XY"));
    auto* body = c.card().getCardBody();
    auto* pad = c.pad();
    ASSERT_NE(pad, nullptr);
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(c.card().getWidth());
    const int measured = body->layout(100, g, /*apply*/ false);
    EXPECT_EQ(measured, body->layout(100, g, /*apply*/ true));
    EXPECT_EQ(pad->getHeight(), kPadHeight);
    EXPECT_GE(measured, pad->getBottom());
}

TEST(PolarityChip, EveryChipSaysUniWhenOffAndBiWhenOnAndUndoTakesTheWordBack) {
    for (const char* preset : {"Row", "Faders", "XY"}) {
        MacrosCard c(macrosPreset(preset));
        auto* chip = chipOn(c.pad() != nullptr ? static_cast<juce::Component*>(c.pad()) : c.widget("macro1"), 0);
        ASSERT_NE(chip, nullptr) << preset;
        EXPECT_EQ(chip->getButtonText(), "Uni") << preset;
        EXPECT_TRUE(chip->getTitle().endsWith(" Uni")) << chip->getTitle();
        EXPECT_TRUE(chip->getTooltip().contains("Unipolar")) << chip->getTooltip();
        chip->onClick();
        c.marks().refreshNow();
        EXPECT_EQ(chip->getButtonText(), "Bi") << preset;
        EXPECT_TRUE(chip->getTitle().endsWith(" Bi")) << chip->getTitle();
        ASSERT_TRUE(c.canvas.undo.undo());
        c.marks().refreshNow();
        EXPECT_EQ(chip->getButtonText(), "Uni") << preset;
    }
}

TEST(MacroXYPad, TheYAxisHasItsOwnKeyAndEachChipsTooltipNamesItsKey) {
    ShortcutManager shortcuts;
    MacrosCard c(macrosPreset("XY"));
    auto& keys = c.canvas.editor.getCardKeyboard();
    keys.setShortcutManager(&shortcuts);
    const juce::KeyPress shiftU('u', juce::ModifierKeys::shiftModifier, 0);
    EXPECT_EQ(shortcuts.getBinding("cardTogglePolarityY"), shiftU);
    EXPECT_TRUE(chipOn(c.pad(), 0)->getTooltip().endsWith("(U)")) << chipOn(c.pad(), 0)->getTooltip();
    const auto yKey = ShortcutManager::keyPressToDisplayString(shiftU);
    EXPECT_TRUE(chipOn(c.pad(), 1)->getTooltip().endsWith("(" + yKey + ")")) << chipOn(c.pad(), 1)->getTooltip();
    EXPECT_TRUE(keys.togglePolarity(c.pad(), /*padYAxis*/ true));
    EXPECT_TRUE(c.module->isBipolar(1));
    EXPECT_FALSE(c.module->isBipolar(0)) << "the Y key leaves X alone";
    EXPECT_FALSE(keys.canTogglePolarity(nullptr, true));
    keys.setShortcutManager(nullptr);
    MacrosCard knobs;
    EXPECT_FALSE(knobs.canvas.editor.getCardKeyboard().canTogglePolarity(knobs.widget("macro1"), true))
        << "a knob has no Y axis";
}

TEST(MacroXYPad, TheStripsNameTheAxesAndTheReadoutIsSignedPerAxis) {
    MacrosCard c(macrosPreset("XY"));
    auto* pad = c.pad();
    ASSERT_NE(pad, nullptr);
    c.module->setMacroName(0, "A very long axis name here");
    dragTo(*pad, 0.4999f, 0.8f);
    c.setBipolar(0, true);
    EXPECT_EQ(pad->readoutText(), "X 0.00  Y 0.80");
    for (const bool yAxis : {false, true}) {
        const auto strip = pad->axisStripArea(yAxis);
        auto* chip = chipOn(pad, yAxis ? 1 : 0);
        EXPECT_TRUE(strip.contains(chip->getBounds()));
        EXPECT_FALSE(strip.toFloat().intersects(pad->plateArea()));
        EXPECT_LE(strip.getRight() - synth::ui::CardXYPad::kChipRoom, chip->getX()) << "the name stops short";
        EXPECT_GT((float)synth::ui::CardXYPad::kStripsHeight - synth::ui::CardXYPad::kReadoutHeight,
                  (float)strip.getBottom() - 1.0f)
            << "clear of the readout";
    }
}

TEST(MacroXYPad, FlippingAnAxisToBiRemapsTheCvItSendsAndUndoRestoresIt) {
    for (int axis = 0; axis < 2; ++axis) {
        MacrosCard c(macrosPreset("XY"));
        auto* pad = c.pad();
        ASSERT_NE(pad, nullptr);
        MacroControlModule target; // a knob at its middle, cabled from the axis
        *knobOf(target, "macro1") = 0.5f;
        const auto check = [&](bool bipolar) {
            for (const float at : {0.0f, 0.5f, 1.0f}) {
                dragTo(*pad, at, at);
                const float cv = bipolar ? at * 2.0f - 1.0f : at;
                EXPECT_NEAR(cvOut(*c.module, axis), cv, 1.0e-4f) << "axis " << axis << " at " << at;
                EXPECT_TRUE(pad->describe().contains(juce::String(cv, 2))) << pad->describe();
                juce::AudioBuffer<float> in(MacroControlModule::kMaxMacros, 512);
                juce::MidiBuffer midi;
                target.prepareToPlay(48000.0, 512);
                for (int block = 0; block < 4; ++block) {
                    in.clear();
                    juce::FloatVectorOperations::fill(in.getWritePointer(0), cv, 512);
                    target.processBlock(in, midi);
                }
                EXPECT_NEAR(in.getSample(0, 511), juce::jlimit(0.0f, 1.0f, 0.5f + cv), 1.0e-4f) << "the target";
            }
        };
        check(false);
        chipOn(pad, axis)->onClick();
        c.marks().refreshNow();
        ASSERT_TRUE(c.module->isBipolar(axis));
        check(true);
        ASSERT_TRUE(c.canvas.undo.undo()); // the last drag
        dragTo(*pad, 0.0f, 0.0f);
        chipOn(pad, axis)->onClick(); // back to Uni
        c.marks().refreshNow();
        EXPECT_NEAR(cvOut(*c.module, axis), 0.0f, 1.0e-4f);
        ASSERT_TRUE(c.canvas.undo.undo());
        c.marks().refreshNow();
        EXPECT_NEAR(cvOut(*c.module, axis), -1.0f, 1.0e-4f) << "undo puts Bi back";
    }
}

// Regression test for FRO2773: a chip on a folded macro's face did nothing when clicked.
TEST(MacroXYPad, TheChipsOnAFoldedMacrosFaceFlipTheControllerAndSayWhichWayItIsSet) {
    cardbody_test::CardCanvas canvas;
    auto macros = std::make_unique<MacroControlModule>();
    auto* module = macros.get();
    const auto id = canvas.add(std::move(macros), 400, 300);
    const auto other = canvas.add(std::make_unique<OscillatorModule>(), 1100, 300);
    canvas.editor.updateComponents();
    canvas.editor.selectModule(id, /*additive=*/false);
    canvas.editor.selectModule(other, /*additive=*/true); // a macro takes two modules
    auto& controller = canvas.editor.getMacroController();
    const auto macroId = controller.groupSelectionIntoMacro();
    ASSERT_TRUE(macroId.isNotEmpty());

    synth::MacroFace face;
    synth::CardSection section;
    section.id = "main";
    synth::CardParamItem knob; // a face offers no XY pad, so its chips sit on knobs
    knob.paramId = "macro1";
    knob.node = canvas.engine.getGraph().getNodeForId(id)->properties["uuid"].toString();
    section.items.emplace_back(knob);
    face.layout.sections = {section};
    controller.setMacroFace(macroId, face);
    controller.setMacroCollapsed(macroId, true);

    auto* card = controller.getMacroCard(macroId);
    ASSERT_NE(card, nullptr);
    ASSERT_NE(card->getCardBody(), nullptr);
    ASSERT_TRUE(card->isShowingFace());
    synth::PolarityChip* chip = nullptr;
    for (const auto& item : card->getCardBody()->getPlan().items)
        if (item.widget != nullptr && chip == nullptr)
            chip = chipOn(item.widget, 0);
    ASSERT_NE(chip, nullptr);
    EXPECT_EQ(chip->getButtonText(), "Uni");
    chip->onClick();
    EXPECT_TRUE(module->isBipolar(0));
    EXPECT_EQ(chip->getButtonText(), "Bi");
    const auto faceWord = [&canvas, &macroId] {
        auto* shown = canvas.editor.getMacroController().getMacroCard(macroId);
        if (shown != nullptr && shown->getCardBody() != nullptr)
            for (const auto& item : shown->getCardBody()->getPlan().items)
                if (item.widget != nullptr)
                    if (auto* found = chipOn(item.widget, 0))
                        return found->getButtonText();
        return juce::String();
    };
    ASSERT_TRUE(canvas.undo.undo());
    EXPECT_FALSE(module->isBipolar(0));
    EXPECT_EQ(faceWord(), "Uni") << "undo takes the word back";
    ASSERT_TRUE(canvas.undo.redo());
    EXPECT_EQ(faceWord(), "Bi");
}

namespace {

using synth::ui::CardLayoutOnCardEditor;

enum class Host { moduleCard, macroFace };

struct PolarityRig {
    synth::test::IgnoreWindowOrder ignoreWindowOrder; // the hidden test window is never the top one
    synth::theme::AppLookAndFeel lnf;
    std::unique_ptr<juce::Component> popup; // the Add control list the editor launched
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    synth::TimelineDoc timeline;
    synth::MidiRemoteProjectDoc midiRemote;
    juce::String macroId;

    PolarityRig() {
        synth::ui::setReducedMotionForTest(true);
        engine.setAudioDeviceDisabled(true);
        engine.initialise();
        engine.getGraph().clear();
        CardLayoutOnCardEditor::setControlPanelLauncherForTest(
            [this](std::unique_ptr<juce::Component> launched) { popup = std::move(launched); });
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setLookAndFeel(&lnf);
        editor->setSize(1600, 1200);
    }
    ~PolarityRig() {
        if (auto* open = onCard())
            open->cancel();
        popup.reset();
        CardLayoutOnCardEditor::setControlPanelLauncherForTest(nullptr);
        editor->setLookAndFeel(nullptr);
        editor.reset();
        engine.shutdown();
        synth::ui::setReducedMotionForTest(std::nullopt);
    }

    void show() {
        if (nativeWindowsAbortHere())
            return;
        editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        editor->setVisible(true);
    }

    CardLayoutOnCardEditor* onCard() {
        for (auto* child : editor->getChildren())
            if (auto* found = dynamic_cast<CardLayoutOnCardEditor*>(child); found != nullptr && found->isVisible())
                return found;
        return nullptr;
    }

    MacroControlModule* bank() {
        for (auto* node : engine.getGraph().getNodes())
            if (auto* found = dynamic_cast<MacroControlModule*>(node->getProcessor()))
                return found;
        return nullptr;
    }

    MacroCardComponent* face() { return editor->getMacroController().getMacroCard(macroId); }

    // A Macros module card on the canvas.
    void buildModuleCard() {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule("Macros"));
        node->properties.set("x", 40);
        node->properties.set("y", 40);
        synth::AIStateMapper::ensureNodeUuid(node.get());
        editor->updateComponents();
    }

    // The fixture's faced macro, then "+ New knob of your own" through the Edit Layout editor, then Done.
    void buildFaceWithNewKnob() {
        const auto bundle = juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro.agsproj");
        ASSERT_TRUE(synth::ProjectBundle::load(bundle, engine.getGraph(), timeline, editor->getPatchDocument(),
                                               editor->getMacros(), midiRemote, nullptr, nullptr, nullptr, nullptr)
                        .ok);
        editor->updateComponents();
        macroId = editor->getMacros().getAll().front().id;
        const auto menu = editor->buildMacroMenu(macroId);
        const auto* item = cardbody_test::menuItem(menu, "Edit Layout...");
        ASSERT_TRUE(item != nullptr && item->action);
        item->action();
        auto* open = onCard();
        ASSERT_NE(open, nullptr);
        open->getAddButtonForTest().onClick();
        auto* panel = open->getAddPanelForTest();
        ASSERT_NE(panel, nullptr);
        auto* row = panel->getRowForTest("+knob");
        ASSERT_NE(row, nullptr);
        row->onPick();
        open->done();
        synth::test::flushMessageQueue();
    }

    void finishMarkFade(Host host) {
        synth::CardBody* body = nullptr;
        if (host == Host::macroFace)
            body = face()->getCardBody();
        else
            for (auto* m : editor->getModuleComponents())
                if (m != nullptr && dynamic_cast<MacroControlModule*>(m->getModule()) != nullptr)
                    body = m->getCardBody();
        ASSERT_NE(body, nullptr);
        body->stepPolarityMarksForTest(synth::PolarityMarks::kMs + 1.0);
    }

    juce::Slider* knob(Host host) {
        juce::Component* card = nullptr;
        if (host == Host::macroFace)
            card = face();
        else
            for (auto* m : editor->getModuleComponents())
                if (m != nullptr && dynamic_cast<MacroControlModule*>(m->getModule()) != nullptr)
                    card = m;
        if (card == nullptr)
            return nullptr;
        for (auto* child : card->getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*>(child);
                slider != nullptr && synth::PolarityChip::of(*slider, 0) != nullptr)
                return slider;
        return nullptr;
    }
};

juce::String valueText(juce::Slider& slider) {
    for (auto* child : slider.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            return label->getText();
    return {};
}

class CardBodyHostPolarity : public ::testing::TestWithParam<Host> {};

// Everything the user sees of the polarity, after the async follow has run.
void expectPolarity(PolarityRig& rig, Host host, bool bipolar, const char* step) {
    SCOPED_TRACE(step);
    synth::test::flushMessageQueue();
    auto* bank = rig.bank();
    ASSERT_NE(bank, nullptr);
    EXPECT_EQ(bank->isBipolar(0), bipolar) << "the member parameter";
    auto* knob = rig.knob(host);
    ASSERT_NE(knob, nullptr);
    auto* chip = synth::PolarityChip::of(*knob, 0);
    ASSERT_NE(chip, nullptr);
    EXPECT_EQ(chip->getToggleState(), bipolar) << "the chip is lit";
    EXPECT_EQ(chip->getButtonText(), juce::String(bipolar ? "Bi" : "Uni"));
    const float mark = bipolar ? 1.0f : 0.0f;
    rig.finishMarkFade(host); // by hand: no VBlank reaches a CI window
    EXPECT_FLOAT_EQ(synth::theme::bipolarMarkOf(*knob), mark) << "the knob's centre mark";
    EXPECT_EQ(knob->getTitle().contains("bipolar"), bipolar) << knob->getTitle();
    // The knob sits at the bottom of its travel: 0 unipolar, negative bipolar.
    EXPECT_EQ(valueText(*knob).startsWith("-"), bipolar) << valueText(*knob);
}

TEST_P(CardBodyHostPolarity, ChipClickThenKeyThenUndoFlipTheControllerAndTheCardFollows) {
    const auto host = GetParam();
    PolarityRig rig;
    if (host == Host::moduleCard)
        rig.buildModuleCard();
    else
        rig.buildFaceWithNewKnob();
    rig.show();
    if (!rig.editor->isOnDesktop())
        GTEST_SKIP() << "no native window in this environment";
    ASSERT_NE(rig.knob(host), nullptr);
    rig.knob(host)->setValue(0.0, juce::sendNotificationSync);
    expectPolarity(rig, host, false, "start");

    auto* chip = synth::PolarityChip::of(*rig.knob(host), 0);
    juce::String error;
    ASSERT_TRUE(
        synth::testmode::click(*chip, synth::testmode::centreOf(*chip), synth::testmode::Button::left, 1, {}, error))
        << error;
    expectPolarity(rig, host, true, "after the chip click");

    ASSERT_TRUE(rig.editor->getCardKeyboard().togglePolarity(rig.knob(host))) << "U with the knob focused";
    expectPolarity(rig, host, false, "after U");

    ASSERT_TRUE(rig.undo.undo());
    expectPolarity(rig, host, true, "after undo");
    ASSERT_TRUE(rig.undo.undo());
    expectPolarity(rig, host, false, "after the second undo");
}

INSTANTIATE_TEST_SUITE_P(EveryHost, CardBodyHostPolarity, ::testing::Values(Host::moduleCard, Host::macroFace),
                         [](const auto& info) { return info.param == Host::moduleCard ? "ModuleCard" : "MacroFace"; });

juce::File sourceDir() {
    return juce::File(juce::String(UI_VERIFY_FIXTURES_DIR))
        .getParentDirectory()
        .getParentDirectory()
        .getParentDirectory()
        .getChildFile("Source");
}

// A CardBodyHost call that does nothing draws a control that does nothing. Every empty one is listed here with its
// reason beside the definition; a new host joins EveryHost above.
TEST(CardBodyHostOverrides, EveryEmptyCallIsListedAndEveryHostIsDriven) {
    juce::StringArray expected{"MacroFaceBodyHost::beginCableEndGlide", "MacroFaceBodyHost::syncPortAccessibility",
                               "MacroFaceBodyHost::parkedDotChannelAt", "MacroFaceBodyHost::addComboCaption",
                               "MacroFaceBodyHost::polyPillClicked"};
    const std::regex hostClass(R"(class\s+([\w:]+)\s+final\s*:\s*public\s+(?:synth::)?CardBodyHost\b)");
    const std::regex emptyBody(
        R"((\w+BodyHost)::(\w+)\s*\([^()]*\)\s*(?:const)?\s*\{\s*(?:return\s+std::nullopt;\s*)?\})");
    const std::regex inlineEmpty(R"(override\s*\{\s*(?:return\s+std::nullopt;\s*)?\})");
    juce::StringArray hosts, empty;
    for (const auto& file : sourceDir().findChildFiles(juce::File::findFiles, true, "*.h;*.cpp")) {
        const auto text = file.loadFileAsString().toStdString();
        if (text.find("CardBodyHost") != std::string::npos)
            for (std::sregex_iterator it(text.begin(), text.end(), hostClass), end; it != end; ++it)
                hosts.add(juce::String((*it)[1].str()));
        if (text.find("BodyHost::") != std::string::npos)
            for (std::sregex_iterator it(text.begin(), text.end(), emptyBody), end; it != end; ++it)
                empty.add(juce::String((*it)[1].str()) + "::" + juce::String((*it)[2].str()));
        if (file.getFileName().endsWith("BodyHost.h")) {
            EXPECT_FALSE(std::regex_search(text, inlineEmpty)) << file.getFileName() << " defines an empty override";
        }
    }
    EXPECT_EQ(hosts.size(), 2) << "a new CardBodyHost joins CardBodyHostPolarity: " << hosts.joinIntoString(", ");
    empty.sort(false);
    expected.sort(false);
    EXPECT_EQ(empty.joinIntoString(", "), expected.joinIntoString(", "));
}

} // namespace
