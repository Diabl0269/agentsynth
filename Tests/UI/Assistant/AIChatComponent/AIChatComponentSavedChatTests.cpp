// AIChatComponentSavedChatTests.cpp
// The chat a project bundle carries for a reviewer, at the chat panel: the same bubbles and cards come back, a card's
// Undo still works, the person's History is neither read nor written, and one more message continues the chat.

#include "AIChatComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSavedChat.h"
#include "UI/Assistant/AIChatComponent/FollowUpRow.h"

using namespace plan_rig;
using SavedChat = synth::AIChatComponent::SavedChat;

namespace {

juce::RangedAudioParameter* cutoffOf(juce::AudioProcessor* processor) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
            ranged != nullptr && ranged->paramID == "cutoff")
            return ranged;
    return nullptr;
}

// A chat over a project with one Filter: a question answered in words, then a plan that closes the filter. `reopen`
// takes the chat through the bundle file into a new panel on the same project, as opening the saved project does.
struct ReviewRig {
    ReviewRig() {
        rig.service.setUndoManager(&rig.host.undo);
        filter = rig.engine.getGraph().addNode(std::make_unique<FilterModule>());
        setCutoff(2000.0f);
        bundle = juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("saved-chat-" + juce::Uuid().toString() + ".agsproj");
        bundle.createDirectory();
        synth::reviewchat::allowForProcess(true);
        rig.send("what does this do");
        rig.provider->answer = juce::String(R"({"mode":"merge","nodes":[{"id":)") +
                               juce::String((int)filter->nodeID.uid) +
                               R"(,"type":"Filter","params":{"cutoff":800}}],"connections":[],)" +
                               R"("suggestions":["Add a short reverb"]})";
        rig.send("close the filter");
    }
    ~ReviewRig() {
        synth::reviewchat::allowForProcess(false);
        bundle.deleteRecursively();
        rig.historyDir.deleteRecursively();
    }

    void setCutoff(float hz) {
        auto* p = cutoffOf(filter->getProcessor());
        p->setValueNotifyingHost(p->convertTo0to1(hz));
    }
    float cutoff() {
        auto* p = cutoffOf(filter->getProcessor());
        return p->convertFrom0to1(p->getValue());
    }
    void save() {
        const auto contents = SavedChat::forReview(*rig.chat);
        ASSERT_TRUE(contents.has_value());
        ASSERT_EQ(synth::reviewchat::write(bundle, *contents), juce::String());
    }
    void show() {
        const auto contents = synth::reviewchat::read(bundle);
        ASSERT_TRUE(contents.has_value());
        SavedChat::showForReview(*rig.chat, *contents, bundle, rig.engine.getGraph());
    }
    void reopen() {
        rig.chat = std::make_unique<synth::AIChatComponent>(rig.service, rig.props);
        rig.chat->setLocalHistoryDirectoryForTesting(rig.historyDir);
        rig.chat->setSize(400, 700);
        rig.chat->refreshModels();
        show();
    }
    void click(const juce::String& title) {
        auto* b = findButtonTitled(rig, title);
        ASSERT_NE(b, nullptr) << title;
        b->onClick();
    }
    // Every History file's name and text, to compare before and after.
    juce::StringArray history() const {
        juce::StringArray all;
        for (const auto& f : rig.historyDir.findChildFiles(juce::File::findFiles, true))
            all.add(f.getFileName() + "\n" + f.loadFileAsString());
        all.sort(false);
        return all;
    }

    PlanRig rig;
    juce::AudioProcessorGraph::Node::Ptr filter;
    juce::File bundle;
};

} // namespace

TEST_F(AIChatComponentTest, AReviewChatComesBackWithItsMessagesCardAndFollowUps) {
    ReviewRig r;
    juce::StringArray texts;
    for (size_t i = 0; i < r.rig.chat->getMessageCountForTesting(); ++i)
        texts.add(r.rig.chat->getMessageTextForTesting(i));
    ASSERT_EQ(texts.size(), 4);
    ASSERT_EQ(r.rig.chat->followUpRowForTesting().chipCount(), 1);
    r.save();
    r.reopen();

    ASSERT_EQ(r.rig.chat->getMessageCountForTesting(), 4u);
    for (int i = 0; i < texts.size(); ++i)
        EXPECT_EQ(r.rig.chat->getMessageTextForTesting((size_t)i), texts[i]);
    EXPECT_FALSE(r.rig.chat->hasEditPlanCardForTesting(1)) << "a text answer has no card";
    EXPECT_TRUE(r.rig.chat->hasEditPlanCardForTesting(3));
    EXPECT_NE(findButtonTitled(r.rig, "Apply edit plan"), nullptr) << "not applied when saved: it can be tried";
    ASSERT_EQ(r.rig.chat->followUpRowForTesting().chipCount(), 1);
    EXPECT_EQ(r.rig.chat->followUpRowForTesting().chip(0).getButtonText(), "Add a short reverb");
}

TEST_F(AIChatComponentTest, AnAppliedCardInAReviewChatCanBeUndoneAndReadsAsItDid) {
    ReviewRig r;
    const auto rows = r.rig.chat->getLastPlanPreviewForTesting();
    r.click("Apply edit plan");
    ASSERT_NEAR(r.cutoff(), 800.0f, 1.0f);
    r.save();
    r.reopen();

    EXPECT_EQ(r.rig.chat->getLastPlanPreviewForTesting(), rows)
        << "not previewed again on top of the change it already made";
    r.click("Undo edit plan");
    EXPECT_NEAR(r.cutoff(), 2000.0f, 1.0f);
    r.click("Apply edit plan again");
    EXPECT_NEAR(r.cutoff(), 800.0f, 1.0f);
}

TEST_F(AIChatComponentTest, ACardTakenBackBeforeTheSaveComesBackTakenBack) {
    ReviewRig r;
    r.click("Apply edit plan");
    r.click("Undo edit plan");
    r.save();
    r.reopen();
    EXPECT_EQ(findButtonTitled(r.rig, "Undo edit plan"), nullptr);
    r.click("Apply edit plan again");
    EXPECT_NEAR(r.cutoff(), 800.0f, 1.0f);
}

TEST_F(AIChatComponentTest, ADamagedUndoStateIsLeftOutAndTheCardStillWorks) {
    ReviewRig r;
    r.click("Apply edit plan");
    r.save();
    const auto file = r.bundle.getChildFile(synth::reviewchat::kFileName);
    auto root = juce::JSON::parse(file);
    auto* before = root["review"]["cards"][0]["before"].getDynamicObject();
    ASSERT_NE(before, nullptr);
    before->setProperty("graph", juce::JSON::parse(R"({"nodes":[{"id":1,"type":"No Such Module"}],"connections":[]})"));
    ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(root)));
    r.reopen();
    EXPECT_EQ(findButtonTitled(r.rig, "Undo edit plan"), nullptr);
    EXPECT_NE(findButtonTitled(r.rig, "Apply edit plan again"), nullptr);
}

TEST_F(AIChatComponentTest, ShowingAReviewChatTouchesNoHistoryAndTheNextMessageContinuesIt) {
    ReviewRig r;
    r.save();
    const auto before = r.history();
    ASSERT_EQ(before.size(), 1) << "the person's own chat";
    r.reopen();
    r.show(); // the same project opened twice
    EXPECT_EQ(r.history(), before) << "opening writes nothing, so nothing piles up";
    EXPECT_EQ(r.rig.chat->getMessageCountForTesting(), 4u) << "replaced, not added to";

    r.rig.provider->answer = "Sure.";
    r.rig.provider->hosted = false; // a local model is sent the turns themselves, so they can be read here
    r.rig.send("and now?");
    EXPECT_EQ(r.rig.chat->getMessageCountForTesting(), 6u);
    EXPECT_GE(r.rig.provider->lastConversation.size(), 5u) << "the model has the earlier turns";
    const auto after = r.history();
    ASSERT_EQ(after.size(), 2) << "saved as a conversation of its own";
    EXPECT_TRUE(after.contains(before[0])) << "the person's chat is as it was";
    EXPECT_EQ(synth::LocalHistoryStore::list(r.rig.historyDir).front().title, "what does this do");
}

TEST_F(AIChatComponentTest, FocusFieldAsksForTheKeysAndLeavesADraftWithTheCaretAfterIt) {
    PlanRig rig;
    auto& field = rig.chat->getInputFieldForTesting();
    field.setText("half a thought");
    const int before = rig.chat->getInputFocusRequestsForTesting();
    SavedChat::focusField(*rig.chat);
    EXPECT_EQ(rig.chat->getInputFocusRequestsForTesting(), before + 1);
    EXPECT_EQ(field.getText(), "half a thought");
    EXPECT_EQ(field.getCaretPosition(), field.getTotalNumChars());
}
