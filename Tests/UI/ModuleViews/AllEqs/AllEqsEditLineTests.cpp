// AllEqsEditLineTests.cpp -- the line above the All EQs curve (docs/layout/visualizers.md#the-line-above-the-curve):
// what it says, its chips, its pickers, Swap and how things come and go.

#include "../EQCompare/FakeEqCompareSource.h"
#include "FakeEqListProject.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/AllEqs/AllEqsEditLine.h"
#include "UI/ModuleViews/AllEqs/EqEditLineParts.h"
#include "UI/ModuleViews/AllEqs/EqEditPopover.h"
#include "UI/ModuleViews/EQCompare/EQComparePopover.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;
using Kind = EqDirectoryRow::Kind;

/** Guitar has two EQs, the first of them edited; Strings has none; the others one each. */
struct LineRig {
    juce::ScopedJuceInitialiser_GUI gui;
    synth::test::FakeEqCompareSource source;
    synth::test::FakeEqListProject project;
    std::unique_ptr<juce::Component> menu;
    std::shared_ptr<EQCompareModel> model;
    AllEqsEditLine line{project};

    LineRig() {
        test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                      juce::Rectangle<int>) -> juce::CallOutBox* {
            menu = std::move(content);
            return nullptr;
        };
        auto& guitar = project.add("Guitar", Kind::Track, {"g1", "g2"});
        juce::ignoreUnused(guitar);
        for (const auto* eq : {"g1", "g2"}) {
            auto& child = project.add(eq, Kind::EqChild, {eq});
            child.channel = child.strip = "Guitar";
            child.name = juce::String("EQ ") + juce::String(eq).getLastCharacters(1);
        }
        for (const auto* name : {"Vocal", "Bass", "Kick", "Snare", "Keys"}) {
            source.add(name);
            project.add(name, Kind::Track, {juce::String(name) + "-eq"});
        }
        source.add("Strings");
        project.add("Strings", Kind::Track, {});
        project.edited = "g1";
        model = std::make_shared<EQCompareModel>(source, "g1");
        line.setSize(800, AllEqsEditLine::kHeight);
        line.followCompare(model);
        line.refresh();
    }
    ~LineRig() {
        line.followCompare(nullptr);
        menu.reset();
        test_hooks::popoverLauncherForTest() = {};
    }

    bool shows(const juce::String& id) const { return line.item(id) != nullptr && line.item(id)->isVisible(); }
    EqLineButton& button(const juce::String& id) { return *static_cast<EqLineButton*>(line.item(id)); }
    void tick(const juce::String& name) { model->toggle({name}); }
    void press(const juce::String& id) { button(id).onClick(); }
};

const char* const kFive[] = {"Snare", "Vocal", "Keys", "Bass", "Kick"};
} // namespace

TEST(AllEqsEditLine, ItNamesTheEditedEqAndSaysWhenNothingIsCompared) {
    LineRig rig;
    EXPECT_EQ(rig.button("eqLineName").getButtonText(), rig.project.rows.rowOfEq("g1")->fullName());
    EXPECT_TRUE(rig.shows("eqLineAlone"));
    EXPECT_FALSE(rig.shows("eqLineVersus"));
    EXPECT_FALSE(rig.shows("eqLinePick"));
    EXPECT_FALSE(rig.button("eqLineName").isPressable()) << "the list is there to pick from";
    EXPECT_FALSE(rig.button("eqLineName").getWantsKeyboardFocus());

    rig.line.setListShown(false);
    EXPECT_FALSE(rig.shows("eqLineAlone"));
    EXPECT_TRUE(rig.shows("eqLineVersus"));
    ASSERT_TRUE(rig.shows("eqLinePick"));
    EXPECT_EQ(rig.button("eqLinePick").getButtonText(), "Pick tracks");
    EXPECT_TRUE(rig.button("eqLineName").isPressable());
    EXPECT_EQ(rig.button("eqLineName").getTooltip(), "Pick the EQ to edit");
    rig.tick("Vocal");
    EXPECT_EQ(rig.button("eqLinePick").getButtonText(), "+ Track");
}

TEST(AllEqsEditLine, ChipsFollowTheTickOrderAndTheRestIsCounted) {
    LineRig rig;
    for (const auto* name : kFive)
        rig.tick(name);
    EXPECT_EQ(rig.line.chipNames().joinIntoString(" "), "Snare Vocal Keys Bass");
    ASSERT_TRUE(rig.shows("eqLineMore"));
    EXPECT_EQ(rig.button("eqLineMore").getButtonText(), "+1");
    EXPECT_EQ(rig.button("eqLineMore").getTooltip(), "Kick");

    rig.line.setListShown(false);
    EXPECT_EQ(rig.line.chipNames().size(), 3);
    EXPECT_EQ(rig.button("eqLineMore").getTooltip(), "Bass, Kick");

    rig.line.setSize(AllEqsEditLine::kNarrowBelow - 20, AllEqsEditLine::kHeight);
    EXPECT_EQ(rig.line.chipNames().size(), 1);
    EXPECT_EQ(rig.button("eqLineMore").getButtonText(), "+4");
}

TEST(AllEqsEditLine, TheCrossOfAChipUnticksItsTrack) {
    LineRig rig;
    rig.tick("Vocal");
    rig.tick("Bass");
    auto* chip = dynamic_cast<EqLineChip*>(rig.line.item("eqLineChip:Vocal"));
    ASSERT_NE(chip, nullptr);
    EXPECT_EQ(chip->removeButton().getTitle(), "Stop comparing with Vocal");
    EXPECT_EQ(chip->removeButton().getTooltip(), "Stop comparing with Vocal");
    EXPECT_TRUE(chip->removeButton().getWantsKeyboardFocus());
    chip->removeButton().onClick();
    EXPECT_FALSE(rig.model->isTicked("Vocal"));
    EXPECT_EQ(rig.line.chipNames().joinIntoString(" "), "Bass");
    EXPECT_FALSE(chip->isVisible());
}

TEST(AllEqsEditLine, SwapIsThereForExactlyOneComparedTrackWithAnEq) {
    LineRig rig;
    EXPECT_FALSE(rig.shows("eqLineSwap"));
    rig.tick("Vocal");
    ASSERT_TRUE(rig.shows("eqLineSwap"));
    EXPECT_EQ(rig.button("eqLineSwap").getRight(), rig.line.getWidth()) << "at the right edge";
    EXPECT_EQ(rig.button("eqLineSwap").getTooltip(),
              "Edit Vocal and compare with " + rig.project.rows.rowOfEq("g1")->fullName());
    rig.press("eqLineSwap");
    EXPECT_EQ(rig.project.calls, (std::vector<juce::String>{"edit Vocal-eq"}));
    rig.tick("Bass");
    EXPECT_FALSE(rig.shows("eqLineSwap"));
    rig.tick("Bass");
    rig.tick("Vocal");
    rig.tick("Strings");
    EXPECT_FALSE(rig.shows("eqLineSwap")) << "it has no EQ to edit";
}

TEST(AllEqsEditLine, MoreAndPickOpenTheCompareListAndPressAgainClosesIt) {
    LineRig rig;
    rig.line.setListShown(false);
    rig.press("eqLinePick");
    EXPECT_NE(dynamic_cast<EQComparePopover*>(rig.menu.get()), nullptr);
    rig.menu.reset();
    rig.line.setListShown(true);
    for (const auto* name : kFive)
        rig.tick(name);
    rig.press("eqLineMore");
    EXPECT_NE(dynamic_cast<EQComparePopover*>(rig.menu.get()), nullptr);
}

TEST(AllEqsEditLine, TheEditMenuHasARowForEveryEqAndARowEditsIt) {
    LineRig rig;
    rig.line.setListShown(false);
    rig.press("eqLineName");
    auto* list = dynamic_cast<EqEditPopover*>(rig.menu.get());
    ASSERT_NE(list, nullptr);
    const auto rows = list->getRows();
    ASSERT_EQ(rows.size(), 7u) << "two of Guitar's and one of every other track with an EQ";
    EXPECT_EQ(rows.front()->getTitle(), "Editing " + rig.project.rows.rowOfEq("g1")->fullName());
    EXPECT_EQ(rows.back()->getTitle(), "Edit Keys");
    rows.back()->onClick();
    EXPECT_EQ(rig.project.calls, (std::vector<juce::String>{"edit Keys-eq"}));
}

TEST(AllEqsEditLine, TheEditMenuHandsOnTheKeysItDoesNotUse) {
    LineRig rig;
    std::vector<juce::KeyPress> handed;
    rig.line.onMenuKey = [&handed](const juce::KeyPress& key) {
        handed.push_back(key);
        return true;
    };
    rig.line.setListShown(false);
    rig.press("eqLineName");
    auto* list = dynamic_cast<EqEditPopover*>(rig.menu.get());
    ASSERT_NE(list, nullptr);
    EXPECT_TRUE(list->keyForTest(juce::KeyPress(juce::KeyPress::escapeKey))) << "a solo ends before the menu closes";
    EXPECT_TRUE(list->keyForTest(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_EQ(handed.size(), 2u);
    list->keyForTest(juce::KeyPress(juce::KeyPress::endKey));
    EXPECT_EQ(handed.size(), 2u) << "End walks the rows";
}

TEST(AllEqsEditLine, TheEditMenuLetsGoOfEveryModuleBeforeNodesLeave) {
    LineRig rig;
    rig.line.setListShown(false);
    auto node = rig.project.eqNode("Vocal-eq");
    const int before = node->getReferenceCount();
    rig.press("eqLineName");
    ASSERT_GT(node->getReferenceCount(), before);
    rig.line.letGo();
    EXPECT_EQ(node->getReferenceCount(), before);
}

TEST(AllEqsEditLine, AChipFadesInAndOutAndLandsAtOnceUnderReduceMotion) {
    LineRig rig;
    FadeVisibility::setAnimateOffScreenForTest(true);
    rig.tick("Vocal");
    auto* chip = rig.line.item("eqLineChip:Vocal");
    EXPECT_LT(chip->getAlpha(), 1.0f);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(chip->getAlpha(), 1.0f);
    rig.tick("Vocal");
    EXPECT_TRUE(chip->isVisible()) << "it is still on its way out";
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(chip->isVisible());

    setReducedMotionForTest(true);
    rig.tick("Bass");
    EXPECT_FLOAT_EQ(rig.line.item("eqLineChip:Bass")->getAlpha(), 1.0f);
    rig.tick("Bass");
    EXPECT_FALSE(rig.line.item("eqLineChip:Bass")->isVisible());
    setReducedMotionForTest(false);
    FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(AllEqsEditLine, ItShowsNothingWithNoEq) {
    LineRig rig;
    rig.tick("Vocal");
    rig.line.followCompare(nullptr);
    rig.project.edited.clear();
    rig.line.refresh();
    for (const auto* id : {"eqLineEditing", "eqLineName", "eqLineVersus", "eqLineSwap"})
        EXPECT_FALSE(rig.shows(id)) << id;
    EXPECT_TRUE(rig.line.chipNames().isEmpty());
}
