// PolarityMarkTests.cpp -- a Macros controller set to Bi carries a mark on its control and a sign on its jack
// (docs/layout/polarity-mark.md), end to end on real cards: the right-click "Bipolar" item through the real mouse
// path, the fade on a flip and on its undo, the names a screen reader hears, the signed value, every built-in layout
// (Row, Grid, Faders, XY), the keyboard path to the item, and a card built for a project that was saved bipolar.

#include "CardBodyTestHelpers.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/OscillatorModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardLayoutOverride.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/PolarityChip.h"
#include "UI/Graph/CardBody/PolarityMarks.h"
#include "UI/Graph/CardBody/PolarityMenuItem.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/PolarityJackMark.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BipolarMark.h"
#include "UI/Theme/ThemeManager.h"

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
    EXPECT_TRUE(chip->getTitle().endsWith(" bipolar")) << chip->getTitle();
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
