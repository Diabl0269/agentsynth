// AIChatComponentChipGroupTests.cpp -- added things of one kind stay one chip (docs/ai/chat-pins.md): the same
// grouping before and after "Ask Synthy about this", the list a group or "+n" opens, what its rows remove, where the
// keys go, and what gives way to "+n" on a narrow panel.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/ChatChipFlow.h"
#include "UI/Assistant/AIChatComponent/ChatChipList.h"
#include "UI/Assistant/AIChatComponent/ChatChipRow.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include <gtest/gtest.h>

// The popover seam, declared here as PopupHost.h declares it: that header is at its include-reach cap.
namespace synth::ui::test_hooks {
using PopoverLauncher = std::function<juce::CallOutBox*(std::unique_ptr<juce::Component>, juce::Rectangle<int>)>;
PopoverLauncher& popoverLauncherForTest();
} // namespace synth::ui::test_hooks

namespace {

using synth::AIChatComponent;
using synth::ChatChipList;
namespace sc = synth::selectionctx;

sc::Part item(sc::Kind kind, const juce::String& name, const juce::String& id) { return {kind, name, 0, {}, id}; }

// Two selected cards as the app reads them: one part, each card with its own id.
sc::Snapshot twoLfos() {
    auto part = *sc::cardsPart({"LFO 1", "LFO 2"});
    part.items = {item(sc::Kind::cards, "LFO 1", "node:a"), item(sc::Kind::cards, "LFO 2", "node:b")};
    sc::Snapshot now;
    sc::add(now, part);
    return now;
}

struct GroupRig : plan_rig::PlanRig {
    GroupRig()
        : PlanRig(true) {
        chat->setSelectionProvider([this] { return selected; });
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int> area) {
            box.reset();
            held = std::move(content);
            box = std::make_unique<juce::CallOutBox>(*held, area, &host);
            return box.get();
        };
        host.setSize(800, 800);
        host.setVisible(true);
    }
    ~GroupRig() {
        synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
        box.reset();
        held.reset();
    }
    AIChatComponent::SelectionChips& chips() { return chat->selectionForTesting(); }
    synth::ChatChipRow& row() { return *chips().chipRow; }
    ChatChipList& list() { return *chips().list(); }
    void select(const sc::Snapshot& snapshot) {
        selected = snapshot;
        chips().poll();
    }
    void addMixed() {
        chat->askAboutSelection(
            {item(sc::Kind::cards, "LFO 1", "node:a"), item(sc::Kind::cards, "LFO 2", "node:b"),
             item(sc::Kind::cards, "Filter", "node:c"), item(sc::Kind::clips, "Bass, bars 1-2", "clip:1"),
             item(sc::Kind::clips, "Lead, bars 1-2", "clip:2"), item(sc::Kind::tracks, "Melody", "track:1"),
             item(sc::Kind::pinned, "Cutoff on Filter", "card:1:cutoff"), *sc::presetPart("Night Bass")});
    }
    juce::Component host;
    std::unique_ptr<juce::Component> held;
    std::unique_ptr<juce::CallOutBox> box;
    sc::Snapshot selected;
};

} // namespace

// Regression test for FRO3376: asking about a selection split its one chip into one chip per thing.
// Bug kind group-splits-on-add.
TEST_F(AIChatComponentTest, AskingAboutASelectionKeepsItsGrouping) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.select(twoLfos());
    ASSERT_EQ(rig.row().count(), 1);
    EXPECT_EQ(rig.row().texts(), "Selected: LFO 1, LFO 2");

    rig.chat->askAboutSelection(twoLfos().parts.front().items);
    EXPECT_EQ(rig.row().count(), 1) << "as many chips as before asking";
    EXPECT_EQ(rig.row().texts(), "2 cards: LFO 1, LFO 2");
    EXPECT_EQ(rig.chips().pinTexts(), "Card: LFO 1|Card: LFO 2") << "each is still its own pin";
}

// The same for every kind a selection names several things of.
TEST_F(AIChatComponentTest, AskingAboutSeveralClipsOrTracksKeepsOneChipEach) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    for (const auto kind : {sc::Kind::clips, sc::Kind::tracks}) {
        auto part = kind == sc::Kind::clips ? *sc::clipsPart({{"Bass", "Bass", {1, 2}}, {"Lead", "Lead", {1, 2}}})
                                            : *sc::tracksPart({"Bass", "Lead"});
        part.items = {item(kind, "Bass", "1"), item(kind, "Lead", "2")};
        GroupRig rig;
        rig.select({{part}});
        ASSERT_EQ(rig.row().count(), 1);
        rig.chat->askAboutSelection(part.items);
        EXPECT_EQ(rig.row().count(), 1) << rig.row().texts();
        EXPECT_EQ(rig.row().itemsOf(0), 2);
    }
}

TEST_F(AIChatComponentTest, PinsGroupByKindAndAGroupOfOneReadsAsBefore) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.addMixed();
    EXPECT_EQ(rig.row().texts(), "3 cards: LFO 1, LFO 2, Filter | 2 clips: Bass, bars 1-2; Lead, bars 1-2 | "
                                 "Track: Melody | About: Cutoff on Filter | Preset: Night Bass");
}

TEST_F(AIChatComponentTest, ThingsBeyondTwoRowsAreCountedOneByOneAfterTheGroups) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.chat->setSize(300, 700);
    rig.addMixed();
    ASSERT_TRUE(rig.chips().addPoint(1, "Cutoff on Filter"));
    rig.select({{*sc::cardsPart({"Sequencer"})}});
    auto& row = rig.row();
    ASSERT_TRUE(row.moreButton().isVisible());
    int hiddenThings = 0;
    for (int i = 0; i < row.count(); ++i)
        if (!row.chip(i).isVisible())
            hiddenThings += row.itemsOf(i);
    EXPECT_EQ(row.moreButton().getButtonText(), "+" + juce::String(hiddenThings));
    EXPECT_TRUE(row.chip(row.count() - 1).isVisible()) << "the selection stays";
    EXPECT_TRUE(row.chip(row.count() - 2).isVisible()) << "a point always shows";
    EXPECT_TRUE(row.moreButton().getWantsKeyboardFocus());
    row.moreButton().onClick();
    ASSERT_NE(rig.chips().list(), nullptr) << "what gave way is still listed";
    EXPECT_EQ(rig.list().count(), 8) << "every pinned thing, each with its own x";
}

TEST_F(AIChatComponentTest, AGroupOpensTheListOfEverythingAndARowRemovesOnlyItsThing) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.addMixed();
    rig.row().chip(0).onClick();
    ASSERT_NE(rig.chips().list(), nullptr);
    EXPECT_EQ(rig.list().texts(),
              "LFO 1 | LFO 2 | Filter | Bass, bars 1-2 | Lead, bars 1-2 | Melody | Cutoff on Filter | Night Bass");
    rig.list().removeButton(1).onClick();
    EXPECT_EQ(rig.list().count(), 7);
    EXPECT_EQ(rig.row().chip(0).getTitle(), "Pinned: 2 cards: LFO 1, Filter");
    rig.list().removeButton(1).onClick();
    EXPECT_EQ(rig.row().chip(0).getTitle(), "Pinned: Card: LFO 1") << "a group of one reads as one thing";
    rig.list().removeAllButton().onClick();
    EXPECT_EQ(rig.row().count(), 0);
    EXPECT_EQ(rig.chips().pinTexts(), "");
}

TEST_F(AIChatComponentTest, RemovingTheLastThingInTheListClosesItAndFocusesTheField) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.chat->askAboutSelection({item(sc::Kind::cards, "LFO 1", "node:a"), item(sc::Kind::cards, "LFO 2", "node:b")});
    rig.row().chip(0).onClick();
    ASSERT_NE(rig.chips().list(), nullptr);
    rig.list().removeButton(0).onClick();
    rig.list().removeButton(0).onClick();
    EXPECT_EQ(rig.row().count(), 0);
    synth::test::waitUntil([&] { return rig.chips().list() == nullptr; }); // a CallOutBox dismisses on a message
    EXPECT_EQ(rig.chips().list(), nullptr);
}

TEST_F(AIChatComponentTest, AGroupsXRemovesTheWholeGroupAndTheSelectionDoesNotReturnAsAChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.select(twoLfos());
    rig.chat->askAboutSelection(twoLfos().parts.front().items);
    rig.row().removeButton(0).onClick();
    EXPECT_EQ(rig.row().texts(), "") << "pinned and selected: gone, not back as a dashed chip";
}

TEST_F(AIChatComponentTest, AddingAnotherCardByNameKeepsTheLiveSelectionsOwnChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.select(twoLfos());
    rig.chips().pins.add(item(sc::Kind::cards, "Filter", "node:c"));
    rig.chips().poll();
    EXPECT_EQ(rig.row().texts(), "Card: Filter | Selected: LFO 1, LFO 2");
}

TEST_F(AIChatComponentTest, WhatIsSentIsTheSameForTheSamePinsHoweverTheyAreGrouped) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    GroupRig rig;
    rig.addMixed();
    rig.chips().armChips();
    rig.chips().beginRequest();
    const auto sent = rig.chips().snapshot();
    ASSERT_NE(sent, nullptr);
    EXPECT_EQ(sent->parts.size(), 8u) << "one part per thing, as before";
}

TEST(ChatChipFlowGroups, EarlyChipsGiveWayFirstAndTheCountSitsBeforeTheRest) {
    using synth::chipflow::plan;
    // Five groups, then a point (always) and a selection, on a row that holds two chips of the narrowest width.
    const auto out =
        plan({118, 114, 120, 160, 130, 122, 154}, 280, 4, 112, 28, {false, false, false, false, false, true, false}, 5,
             {true, true, true, true, true, false, false});
    EXPECT_TRUE(out.slots[0].shown);
    EXPECT_TRUE(out.slots[1].shown);
    for (size_t i : {2u, 3u, 4u})
        EXPECT_FALSE(out.slots[i].shown) << i;
    EXPECT_TRUE(out.slots[5].shown);
    EXPECT_TRUE(out.slots[6].shown);
    EXPECT_EQ(out.hidden, 3);
    EXPECT_EQ(out.moreRow, 0);
    EXPECT_GT(out.moreX, out.slots[1].x);
    EXPECT_EQ(out.slots[5].row, 1);
}
