// AIChatComponentQuickControlsTests.cpp -- asking for knobs on a sound the project has (docs/ai/quick-controls.md), in
// the chat: the card lists each knob and where it is from, says the sound stays the same, and turns to Undo and Apply
// again; a plug-in and a part the project no longer has read as plain sentences with no Apply; a "which sound?" answer
// brings one chip for each sound; and a sound called "Bass song" never turns the request into a new song.

#include "../../../TestWait.h"
#include "AI/PlanRejectionReasons.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/FollowUpRow.h"

namespace {

using plan_rig::PlanRig;

struct KnobsRig {
    explicit KnobsRig(const juce::String& soundName = "Warm Keys") {
        rig.host.buildsModules = true;
        rig.service.setUndoManager(&rig.host.undo);
        rig.service.setScopeContext(&rig.host.macros, [] { return std::vector<juce::AudioProcessorGraph::NodeID>{}; });
        filter = rig.engine.getGraph().addNode(synth::AIStateMapper::createModule("Filter"));
        synth::Macro macro;
        macro.name = soundName;
        macro.members = {synth::AIStateMapper::ensureNodeUuid(filter.get())};
        macroId = rig.host.macros.add(macro);
        rig.provider->answer =
            plan(soundName, R"({"node": ID, "param": "cutoff"}, {"node": ID, "param": "drive", "label": "Grit"})",
                 R"(, "count": 3, "note": "I found no useful third one.")");
    }
    juce::String plan(const juce::String& sound, const juce::String& controls, const juce::String& extra = {}) const {
        const juce::String text = R"({"mode": "merge", "nodes": [], "connections": [], "quickControls": {"sound": ")" +
                                  sound + R"(", "members": [ID], "controls": [)" + controls + "]" + extra + "}}";
        return text.replace("ID", juce::String((int)filter->nodeID.uid));
    }
    juce::String lastMessage() { return rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1); }
    bool hasFront() { return rig.host.macros.find(macroId)->face.has_value(); }
    void click(const juce::String& title) {
        const auto found = rig.findTitled(title);
        ASSERT_FALSE(found.empty()) << title;
        dynamic_cast<juce::Button*>(found.front())->onClick();
    }
    PlanRig rig;
    juce::AudioProcessorGraph::Node::Ptr filter;
    juce::String macroId;
};

} // namespace

TEST_F(AIChatComponentTest, AskingForKnobsShowsThemOnOneCardAndChangesNothingYet) {
    KnobsRig r;
    r.rig.send("give me 3 macro knobs for Warm Keys");
    EXPECT_EQ(r.rig.provider->lastCapability, "project.generate");
    EXPECT_TRUE(r.rig.provider->lastCapabilityBody.contains("Warm Keys"));
    EXPECT_EQ(r.lastMessage(), "I picked the two controls that shape Warm Keys the most.");
    EXPECT_EQ(r.rig.chat->getLastPlanPreviewForTesting(),
              "Puts 2 knobs on the front of Warm Keys. I found no useful third one. The sound stays the same.");
    ASSERT_NE(r.rig.applyButton(), nullptr);
    EXPECT_TRUE(r.rig.applyButton()->isEnabled());
    EXPECT_FALSE(r.hasFront());
}

TEST_F(AIChatComponentTest, TheKnobsCardGoesApplyUndoApplyAgain) {
    KnobsRig r;
    r.rig.send("give me 3 macro knobs for Warm Keys");
    r.click("Apply edit plan");
    EXPECT_TRUE(r.hasFront());
    EXPECT_FALSE(r.rig.findTitled("Applied").empty());

    // A knob turned since is the user's: the front goes, the turn stays.
    auto* cutoff = findParameterByID(r.filter->getProcessor(), "cutoff");
    cutoff->setValueNotifyingHost(0.9f);
    const int batches = r.rig.host.batches;
    r.click("Undo edit plan");
    EXPECT_EQ(r.rig.host.batches, batches + 1) << "one new undo step";
    EXPECT_FALSE(r.hasFront());
    EXPECT_NEAR(cutoff->getValue(), 0.9f, 0.001f);

    r.click("Apply edit plan again");
    EXPECT_TRUE(r.hasFront());
    EXPECT_EQ(r.rig.provider->capabilityCalls, 1);
}

TEST_F(AIChatComponentTest, KnobsThatAreAllOnTheFrontAlreadyGetAnAnswerAndNoApply) {
    KnobsRig r;
    r.rig.send("give me 3 macro knobs for Warm Keys");
    r.click("Apply edit plan");
    const auto messages = r.rig.chat->getMessageCountForTesting();
    const auto applies = r.rig.findTitled("Apply edit plan").size(); // the applied card keeps its own, faded out
    r.rig.send("give me 3 macro knobs for Warm Keys");
    ASSERT_GT(r.rig.chat->getMessageCountForTesting(), messages);
    EXPECT_TRUE(r.lastMessage().contains("already on the front of Warm Keys")) << r.lastMessage();
    EXPECT_EQ(r.rig.findTitled("Apply edit plan").size(), applies);
}

TEST_F(AIChatComponentTest, ARefusedKnobPlanAppliesNothing) {
    KnobsRig r;
    r.rig.provider->answer = r.plan("Warm Keys", R"({"node": ID, "param": "cutoff"}, {"node": ID, "param": "nope"})");
    r.rig.send("give me 2 macro knobs for Warm Keys");
    EXPECT_GE(r.rig.provider->capabilityCalls, 1);
    EXPECT_TRUE(
        r.rig.chat->getLastPlanPreviewForTesting().contains("the knobs it chose don't fit that sound as it is now"))
        << r.rig.chat->getLastPlanPreviewForTesting();
    EXPECT_FALSE(r.hasFront());
    if (auto* apply = r.rig.applyButton())
        EXPECT_FALSE(apply->isEnabled());
}

TEST(QuickControlsRejection, ReadsInPlainWords) {
    const auto plugIn = synth::planrejection::plainReason(
        "\"quickControls\": node 4 is a plug-in, and the controls of a plug-in cannot be put on the front of a card.");
    EXPECT_TRUE(plugIn.contains("the controls of a plug-in cannot be put on the front of a card"));
    const auto stale = synth::planrejection::plainReason("\"quickControls\": node 4 is not in this project.");
    EXPECT_TRUE(stale.contains("the knobs it chose don't fit that sound as it is now")) << stale;
    EXPECT_FALSE(stale.contains("quickControls"));
}

TEST_F(AIChatComponentTest, WhichSoundBringsAChipForEachSoundAndAPressAsksForTheKnobs) {
    KnobsRig r("Bass song");
    const auto knobs = r.rig.provider->answer;
    r.rig.provider->answer =
        R"({"mode": "merge", "nodes": [], "connections": [], "answer": "Which sound should get the knobs?",
        "suggestions": ["4 knobs for Bass song", "4 knobs for Pluck", "4 knobs for Drums"]})";
    r.rig.send("give me 4 macro knobs");
    EXPECT_EQ(r.lastMessage(), "Which sound should get the knobs?");
    EXPECT_EQ(r.rig.applyButton(), nullptr);
    auto& row = r.rig.chat->followUpRowForTesting();
    ASSERT_TRUE(row.isShownRow());
    ASSERT_EQ(row.chipCount(), 3) << "a sound's name does not trip the song filter";

    r.rig.provider->answer = knobs;
    row.chip(0).onClick();
    synth::test::waitUntil([&] { return r.rig.provider->capabilityCalls == 2 && !r.rig.chat->isWaiting(); });
    EXPECT_EQ(r.rig.provider->lastCapability, "project.generate") << "an edit, not a new song";
    EXPECT_NE(r.rig.applyButton(), nullptr);
}

TEST_F(AIChatComponentTest, ASoundsNameDoesNotMakeARequestANewSong) {
    KnobsRig r("Bass song");
    for (const auto* edit : {"give me 4 macro knobs for Bass song", "give me 4 macro knobs for this track",
                             "make Bass song brighter", "Which sound should get the knobs?"})
        EXPECT_FALSE(r.rig.chat->wantsNewSong(edit)) << edit;
    for (const auto* song : {"make me a dark drum and bass song", "write a song about rain"})
        EXPECT_TRUE(r.rig.chat->wantsNewSong(song)) << song;

    KnobsRig style("Drum and Bass Loop");
    EXPECT_FALSE(style.rig.chat->wantsNewSong("make Drum and Bass Loop louder"));
    EXPECT_TRUE(style.rig.chat->wantsNewSong("make me a drum and bass song"));
}

TEST(QuickControlsFollowUps, OnlyTheProjectsOwnNamesAreLeftOutOfTheFilter) {
    const auto list = [] {
        return juce::JSON::parse(
            R"({"suggestions": ["Brighten Night song", "Write me a new song", "4 knobs for Bass song"]})");
    };
    auto known = list(), unknown = list();
    const auto kept = synth::AIChatComponent::takeFollowUps(known, {"Night song"});
    EXPECT_EQ(kept, (std::vector<juce::String>{"Brighten Night song", "4 knobs for Bass song"}));
    EXPECT_EQ(synth::AIChatComponent::takeFollowUps(unknown).back(), "4 knobs for Bass song");
}
