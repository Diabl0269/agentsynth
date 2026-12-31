// AllEqsToolbarTests.cpp -- the All EQs window's toolbar (docs/layout/visualizers.md#the-all-eqs-window): the spectrum
// toggle and Suggest outlive every body, are disabled with none, and the suggestion row slides out under the toolbar.

#include "../../../TestWait.h"
#include "../EQSuggest/EQSuggestRig.h"
#include "FakeEqListProject.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/ModuleViews/AllEqs/AllEqsShell.h"
#include "UI/ModuleViews/EQSuggest/EQSuggestControls.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;

struct ShellRig {
    synth::test::SuggestRig rig;
    synth::test::FakeEqListProject project;
    AllEqsShell shell{project, nullptr};

    ShellRig() { show(); }
    ~ShellRig() { rig.hosted = nullptr; }

    /** A new body over the same EQ, as a switch makes. */
    void show() {
        auto body = std::make_unique<EQWindow>(*rig.eq);
        body->setShortcutManager(&rig.shortcuts);
        body->compareWith(rig.source, "eq");
        rig.hosted = body.get();
        shell.setBody(std::move(body), rig.node);
    }
    void empty() {
        rig.hosted = nullptr;
        shell.setBody(nullptr, nullptr);
    }
    AllEqsToolbar& toolbar() { return shell.getToolbar(); }
    CardIconToggle& spectrum() { return toolbar().getSpectrumToggle(); }
    EQSuggestControls& suggest() { return toolbar().getSuggestControls(); }
};
} // namespace

TEST(AllEqsToolbar, ItsEqControlsAreDisabledWhileThereIsNoEq) {
    ShellRig rig;
    EXPECT_TRUE(rig.spectrum().isEnabled());
    EXPECT_TRUE(rig.suggest().button.isEnabled());
    rig.empty();
    EXPECT_FALSE(rig.spectrum().isEnabled());
    EXPECT_FALSE(rig.suggest().button.isEnabled());
    rig.show();
    EXPECT_TRUE(rig.spectrum().isEnabled());
}

TEST(AllEqsToolbar, TheSpectrumToggleKeepsItsChoiceForTheNextBody) {
    ShellRig rig;
    rig.spectrum().triggerClick();
    synth::test::flushMessageQueue();
    EXPECT_FALSE(rig.shell.getBody()->getCurve().getShowSpectrum());
    rig.show();
    EXPECT_FALSE(rig.shell.getBody()->getCurve().getShowSpectrum());
    EXPECT_FALSE(rig.spectrum().getToggleState());
}

TEST(AllEqsToolbar, ABodyThatGoesLeavesNothingOnTheSuggestControls) {
    ShellRig rig;
    rig.suggest().button.onClick();
    ASSERT_EQ(rig.suggest().button.getButtonText(), "Listening, 0 s");
    rig.empty();
    EXPECT_FALSE(rig.suggest().button.onClick);
    EXPECT_FALSE(rig.suggest().button.onStateChange);
    EXPECT_FALSE(rig.suggest().bar.onApply);
    EXPECT_EQ(rig.suggest().button.getButtonText(), "Suggest");
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    synth::testmode::addProvidedState(rig.suggest().button, *state);
    EXPECT_FALSE(state->hasProperty("state")) << "nothing reads the body that went";
}

TEST(AllEqsToolbar, TheSuggestionRowStandsUnderTheToolbarAndTheSmallestWindowKeepsItsCurve) {
    ShellRig rig;
    rig.shell.setSize(AllEqsShell::kMinWidth, AllEqsShell::kMinHeight);
    ASSERT_TRUE(rig.rig.suggestNow());
    auto& bar = rig.suggest().bar;
    ASSERT_TRUE(bar.isVisible());
    EXPECT_EQ(bar.getParentComponent(), &rig.shell);
    EXPECT_GE(bar.getY(), rig.toolbar().getBottom());
    EXPECT_LE(bar.getBottom(), rig.shell.getBody()->getY() + EQWindow::kTopPad);
    EXPECT_GE(rig.shell.getBody()->getCurve().getHeight(), 212);
    EXPECT_LE(rig.shell.getBody()->getBottom(), rig.shell.getHeight());
}

TEST(AllEqsToolbar, ASwitchSlidesTheRowOutRatherThanDroppingIt) {
    ShellRig rig;
    ASSERT_TRUE(rig.rig.suggestNow());
    rig.show();
    EXPECT_FALSE(rig.suggest().barFade.isShown());
    EXPECT_EQ(rig.suggest().button.getButtonText(), "Suggest");
}

TEST(AllEqsToolbar, UnderFiveHundredPixelsTheLabelsAreIconsWithTooltips) {
    ShellRig rig;
    rig.shell.setSize(AllEqsShell::kMinWidth, AllEqsShell::kMinHeight);
    auto& button = rig.suggest().button;
    EXPECT_EQ(button.getWidth(), EQSuggestButton::compactWidth());
    EXPECT_TRUE(button.getTooltip().isNotEmpty());
    button.onClick();
    EXPECT_EQ(button.getTooltip(), button.getButtonText()) << "the words are nowhere else";
    EXPECT_TRUE(rig.toolbar().getListButton().getTooltip().isNotEmpty());
    rig.shell.setSize(900, AllEqsShell::kMinHeight);
    EXPECT_EQ(button.getWidth(), EQSuggestButton::idealWidth());
}

TEST(AllEqsToolbar, TabGoesListButtonThenSpectrumThenScanThenSuggest) {
    ShellRig rig;
    rig.toolbar().showScan({true, EqClashScan::State::Idle, 0, {}});
    juce::StringArray order;
    for (auto* component : juce::KeyboardFocusTraverser().getAllComponents(&rig.shell))
        if (component->getParentComponent() == &rig.toolbar())
            order.add(component->getComponentID());
    EXPECT_EQ(order.joinIntoString(" "), "allEqsListButton eqSpectrum eqScan eqSuggest");
}

TEST(AllEqsToolbar, TabGoesToolbarSuggestionRowListLineThenCurve) {
    ShellRig rig;
    rig.project.add("Vocal", synth::ui::EqDirectoryRow::Kind::Track, {"eq"});
    rig.project.edited = "eq";
    rig.shell.getList().refresh();
    rig.shell.getEditLine().refresh();
    ASSERT_TRUE(rig.rig.suggestNow());

    juce::StringArray order;
    const auto walk = [&order, &rig] {
        order.clear();
        for (auto* component : juce::KeyboardFocusTraverser().getAllComponents(&rig.shell))
            order.add(component->getComponentID());
    };
    const auto at = [&order](const char* id) { return order.indexOf(id); };
    walk();
    ASSERT_GE(at("eqSuggestAmount"), 0) << order.joinIntoString(" ");
    EXPECT_LT(at("eqSuggestApply"), at("allEqsRows")) << order.joinIntoString(" ");
    EXPECT_LT(at("allEqsRows"), at("eqWindowCurve")) << order.joinIntoString(" ");
    // The name is a stop only with the list hidden, when it opens the Edit menu.
    rig.shell.getListPane().setOpen(false);
    walk();
    ASSERT_GE(at("eqLineName"), 0) << order.joinIntoString(" ");
    EXPECT_LT(at("eqSuggest"), at("eqSuggestAmount")) << order.joinIntoString(" ");
    EXPECT_LT(at("eqSuggestApply"), at("eqLineName")) << order.joinIntoString(" ");
    EXPECT_LT(at("eqLineName"), at("eqWindowCurve")) << order.joinIntoString(" ");
}

TEST(AllEqsToolbar, EscapeInTheCompareListEndsASoloBeforeTheListCloses) {
    ShellRig rig;
    auto& curve = rig.shell.getBody()->getCurve();
    rig.rig.eq->setBandEnabled(0, true);
    curve.selectBand(0);
    ASSERT_TRUE(curve.toggleSoloSelectedBand());
    const juce::KeyPress escape(juce::KeyPress::escapeKey);
    ASSERT_TRUE(rig.shell.getEditLine().onMenuKey);
    EXPECT_TRUE(rig.shell.getEditLine().onMenuKey(escape)) << "the list stays open";
    EXPECT_EQ(curve.getSoloBand(), -1);
    EXPECT_FALSE(rig.shell.getEditLine().onMenuKey(escape)) << "now the list closes itself";
}
