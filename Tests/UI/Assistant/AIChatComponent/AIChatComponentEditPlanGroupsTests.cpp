// The edit-plan card's blocks: a count that matches its rows, the one fold that never hides a removal, the "Not done"
// line, notes and reasons that start capitalised, and the blocks coming back from a saved chat.

#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSavedChat.h"
#include "UI/Assistant/AIChatComponent/PlanDisplayText.h"
#include "UI/Assistant/AIChatComponent/PlanGroupsView.h"

using namespace plan_rig;
using SavedChat = synth::AIChatComponent::SavedChat;
using Effect = synth::planplace::Effect;

namespace {

synth::PlanChangeRow changeRow(const juce::String& part, Effect effect) {
    synth::PlanChangeRow row{part, {}, {}, {}, synth::songsteps::StepKind::module};
    row.effect = effect;
    return row;
}

// Five added, one removed, four updated.
std::vector<synth::PlanChangeRow> tenRows() {
    std::vector<synth::PlanChangeRow> rows;
    for (int i = 0; i < 5; ++i)
        rows.push_back(changeRow("New " + juce::String(i), Effect::added));
    rows.push_back(changeRow("Old", Effect::removed));
    for (int i = 0; i < 4; ++i)
        rows.push_back(changeRow("Set " + juce::String(i), Effect::changed));
    return rows;
}

int visibleRows(const juce::Component& block) {
    int count = 0;
    for (auto* child : block.getChildren())
        count += child->getComponentID().startsWith("planRow:") && child->isVisible() ? 1 : 0;
    return count;
}

juce::StringArray groupTitles(PlanRig& rig) {
    juce::StringArray titles;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        if (c.getComponentID().startsWith("planGroup:"))
            titles.add(c.getTitle());
        for (auto* child : c.getChildren())
            walk(*child);
    };
    walk(*rig.chat);
    return titles;
}

} // namespace

TEST_F(AIChatComponentTest, EachBlockCountsItsRowsAndTheFoldNeverHidesARemoval) {
    synth::PlanGroupsView view;
    view.setSize(360, 400);
    view.setRows(tenRows(), {}, false);
    auto* added = view.findChildWithID("planGroup:added");
    auto* removed = view.findChildWithID("planGroup:removed");
    auto* updated = view.findChildWithID("planGroup:changed");
    ASSERT_TRUE(added != nullptr && removed != nullptr && updated != nullptr);
    EXPECT_EQ(added->getTitle(), "Added, 5");
    EXPECT_EQ(removed->getTitle(), "Removed, 1");
    EXPECT_EQ(updated->getTitle(), "Updated, 4");
    EXPECT_EQ(visibleRows(*added), synth::PlanGroupsView::kShownPerGroup);
    EXPECT_EQ(visibleRows(*removed), 1);
    EXPECT_EQ(visibleRows(*updated), synth::PlanGroupsView::kShownPerGroup);

    auto* fold = dynamic_cast<juce::Button*>(view.findChildWithID("planFold"));
    ASSERT_NE(fold, nullptr);
    EXPECT_EQ(fold->getButtonText(), "Show all 10 changes");
    EXPECT_TRUE(fold->getWantsKeyboardFocus());
    const int folded = view.heightFor(360);
    fold->onClick();
    EXPECT_EQ(fold->getButtonText(), "Show less");
    EXPECT_EQ(visibleRows(*added), 5);
    EXPECT_EQ(visibleRows(*updated), 4);
    EXPECT_GT(view.heightFor(360), folded);
    fold->onClick();
    EXPECT_EQ(view.heightFor(360), folded);
    EXPECT_TRUE(view.spoken().startsWith("Added, 5; New 0")) << view.spoken();
}

TEST_F(AIChatComponentTest, AShortPlanHasNoFoldAndAnEmptyBlockIsLeftOut) {
    synth::PlanGroupsView view;
    view.setSize(360, 200);
    view.setRows({changeRow("Filter", Effect::changed)}, "Not done: a curve. See Details", false);
    EXPECT_EQ(view.findChildWithID("planGroup:added"), nullptr);
    EXPECT_EQ(view.findChildWithID("planGroup:removed"), nullptr);
    ASSERT_NE(view.findChildWithID("planNotDone"), nullptr);
    EXPECT_FALSE(view.findChildWithID("planFold")->isVisible());
}

TEST(PlanDisplayTextTest, OnlyALeadingLetterIsCapitalised) {
    EXPECT_EQ(synth::plantext::capitalised(juce::String("the Filter was off")), "The Filter was off");
    EXPECT_EQ(synth::plantext::capitalised(juce::String("\"lead\" is kept")), "\"lead\" is kept");
    EXPECT_EQ(synth::plantext::capitalised(juce::String()), "");
    for (const auto& note : synth::plantext::capitalised(juce::StringArray{"a lane was dropped", "an id was left out"}))
        EXPECT_EQ(note.substring(0, 1), note.substring(0, 1).toUpperCase()) << note;
}

TEST_F(AIChatComponentTest, ASavedChatBringsItsBlocksBack) {
    PlanRig rig;
    const auto bundle = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("plan-groups-" + juce::Uuid().toString() + ".agsproj");
    bundle.createDirectory();
    synth::reviewchat::allowForProcess(true);
    rig.provider->answer = kPlan;
    rig.send("a bass track with a wobbling filter");
    const auto before = groupTitles(rig);
    const auto contents = SavedChat::forReview(*rig.chat);
    ASSERT_TRUE(contents.has_value());
    ASSERT_EQ(synth::reviewchat::write(bundle, *contents), juce::String());

    const auto saved = synth::reviewchat::read(bundle);
    ASSERT_TRUE(saved.has_value());
    rig.chat = std::make_unique<synth::AIChatComponent>(rig.service, rig.props);
    rig.chat->setLocalHistoryDirectoryForTesting(rig.historyDir);
    rig.chat->setSize(400, 700);
    SavedChat::showForReview(*rig.chat, *saved, bundle, rig.engine.getGraph());

    EXPECT_FALSE(before.isEmpty());
    EXPECT_EQ(groupTitles(rig), before);
    synth::reviewchat::allowForProcess(false);
    bundle.deleteRecursively();
    rig.historyDir.deleteRecursively();
}

// A chat saved before rows carried an effect, a reason or a "Not done" line: the words say which block each row is in.
TEST_F(AIChatComponentTest, AChatSavedWithoutTheNewFieldsStillLoads) {
    PlanRig rig;
    const auto bundle = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("plan-groups-old-" + juce::Uuid().toString() + ".agsproj");
    bundle.createDirectory();
    synth::reviewchat::allowForProcess(true);
    rig.provider->answer = kPlan;
    rig.send("a bass track with a wobbling filter");
    auto contents = SavedChat::forReview(*rig.chat);
    ASSERT_TRUE(contents.has_value());
    const auto oldRows = juce::JSON::parse(R"([
        {"part":"Filter","setting":"New module","before":"","after":"added","kind":"module"},
        {"part":"Chorus","setting":"Module","before":"","after":"removed","kind":"module"},
        {"part":"Filter 1","setting":"Cutoff","before":"2.0 kHz","after":"800 Hz","kind":"settings"}])");
    const auto cards = contents->review.getProperty("cards", {});
    ASSERT_GT(cards.size(), 0);
    for (int i = 0; i < cards.size(); ++i)
        if (auto* card = cards[i].getDynamicObject(); card != nullptr && card->hasProperty("rows")) {
            card->setProperty("rows", oldRows);
            card->removeProperty("notDone");
        }
    ASSERT_EQ(synth::reviewchat::write(bundle, *contents), juce::String());

    const auto saved = synth::reviewchat::read(bundle);
    ASSERT_TRUE(saved.has_value());
    rig.chat = std::make_unique<synth::AIChatComponent>(rig.service, rig.props);
    rig.chat->setLocalHistoryDirectoryForTesting(rig.historyDir);
    rig.chat->setSize(400, 700);
    SavedChat::showForReview(*rig.chat, *saved, bundle, rig.engine.getGraph());

    EXPECT_EQ(groupTitles(rig), juce::StringArray({"Added, 1", "Removed, 1", "Updated, 1"}));
    synth::reviewchat::allowForProcess(false);
    bundle.deleteRecursively();
    rig.historyDir.deleteRecursively();
}
