// AIChatComponentEditVersionsTests.cpp
// Editing a sent message: the pencil and its reveal, the in-place editor, the Up key, a resend with no work after it,
// the question (Ask below, Go back and redo), the versions switcher, Cmd+Z following a switch, a reopened project,
// the saved record and the layout at the chat's narrow widths.

#include "../../../TestWait.h"
#include "../../Accessibility/TabOrderHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentEditVersions.h"
#include "UI/Layout/PointerState.h"

namespace {

using synth::AIChatComponent;
using EditVersions = AIChatComponent::EditVersions;

double param(juce::AudioProcessor* processor, const juce::String& id) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged->convertFrom0to1(ranged->getValue());
    return -1.0;
}

void setParam(juce::AudioProcessor* processor, const juce::String& id, double value) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            ranged->setValueNotifyingHost(ranged->convertTo0to1((float)value));
}

// Runs what the widgets deferred (their hooks run on the message thread, after the click that fired them): waits for
// a marker queued behind them, twice, since a hook may queue another.
void settle() {
    for (int round = 0; round < 2; ++round) {
        bool reached = false;
        juce::MessageManager::callAsync([&reached] { reached = true; });
        synth::test::waitUntil([&reached] { return reached; });
    }
}

struct ScopedPointer {
    explicit ScopedPointer(juce::Point<int> p) { synth::ui::setSyntheticPointer(p); }
    ~ScopedPointer() { synth::ui::clearSyntheticPointer(); }
};

juce::Component* byId(juce::Component* root, const juce::String& id) {
    if (root == nullptr)
        return nullptr;
    for (auto* child : root->getChildren()) {
        if (child->getComponentID() == id)
            return child;
        if (auto* nested = byId(child, id))
            return nested;
    }
    return nullptr;
}

// A chat over a project with one Filter; the assistant answers every request with a plan that closes its cutoff.
struct EditRig {
    explicit EditRig(bool hosted = true)
        : rig(hosted) {
        rig.service.setUndoManager(&rig.host.undo);
        filter = rig.engine.getGraph().addNode(std::make_unique<FilterModule>());
        setParam(processor(), "cutoff", 2000.0);
        setParam(processor(), "resonance", 0.2);
        plan(800.0);
    }
    juce::AudioProcessor* processor() { return filter->getProcessor(); }
    void plan(double cutoff) {
        rig.provider->answer = juce::String(R"({"mode":"merge","nodes":[{"id":)") +
                               juce::String((int)filter->nodeID.uid) + R"(,"type":"Filter","params":{"cutoff":)" +
                               juce::String(cutoff) + R"(}}],"connections":[]})";
    }
    AIChatComponent& chat() { return *rig.chat; }
    EditVersions& ev() { return chat().editVersionsForTesting(); }
    std::int64_t idAt(size_t i) { return chat().cardReplyForTesting().idAt(i); }
    juce::Component* bubble(size_t i) {
        return dynamic_cast<juce::Component*>(chat().cardReplyForTesting().targetFor(idAt(i)));
    }
    juce::Component* in(size_t i, const char* id) { return byId(bubble(i), id); }
    void sendAndApply(const juce::String& text) {
        rig.send(text);
        ASSERT_NE(rig.applyButton(), nullptr);
        rig.applyButton()->onClick();
        settle();
    }
    int requests() const { return rig.provider->capabilityCalls + rig.provider->sendPromptCalls; }
    void edit(size_t i, const juce::String& text) {
        ASSERT_TRUE(ev().beginEdit(idAt(i)));
        settle();
        auto* field = dynamic_cast<juce::TextEditor*>(in(i, "aiEditField"));
        ASSERT_NE(field, nullptr);
        field->setText(text);
        ev().submit(text);
        settle();
    }
    plan_rig::PlanRig rig;
    juce::AudioProcessorGraph::Node::Ptr filter;
};

} // namespace

TEST_F(AIChatComponentTest, ThePencilShowsOnHoverAndOnFocusIsATabStopAndSitsOnYourMessagesOnly) {
    EditRig r;
    r.rig.send("close the filter");
    auto* pencil = dynamic_cast<juce::Button*>(r.in(0, "aiEditPencil"));
    ASSERT_NE(pencil, nullptr);
    EXPECT_EQ(pencil->getTitle(), "Edit message");
    EXPECT_EQ(pencil->getTooltip(), "Edit this message (Up in an empty field edits your last one)");
    EXPECT_EQ(r.in(1, "aiEditPencil"), nullptr) << "the assistant's answer has none";
    EXPECT_FLOAT_EQ(pencil->getAlpha(), 0.0f);
    EXPECT_FALSE(interceptsClicks(*pencil)) << "clear at rest, it takes no clicks";

    auto* bubble = r.bubble(0);
    {
        ScopedPointer pointer(bubble->localPointToGlobal(bubble->getLocalBounds().getCentre()));
        bubble->focusOfChildComponentChanged(juce::Component::focusChangedDirectly);
        EXPECT_FLOAT_EQ(pencil->getAlpha(), 1.0f) << "hovering the bubble shows it";
        EXPECT_TRUE(interceptsClicks(*pencil));
    }
    {
        ScopedPointer away({-4000, -4000});
        bubble->focusOfChildComponentChanged(juce::Component::focusChangedDirectly);
        EXPECT_FLOAT_EQ(pencil->getAlpha(), 0.0f);
    }
    const auto stops = synth::test::walkTabOrder(*r.rig.chat).forward;
    EXPECT_NE(std::find(stops.begin(), stops.end(), static_cast<juce::Component*>(pencil)), stops.end());
}

TEST_F(AIChatComponentTest, ThePencilOpensTheEditorWithTheOldWordsAndEscapeClosesIt) {
    EditRig r;
    r.rig.send("close the filter");
    auto* pencil = dynamic_cast<juce::Button*>(r.in(0, "aiEditPencil"));
    ASSERT_NE(pencil, nullptr);
    pencil->onClick();
    settle();
    auto* field = dynamic_cast<juce::TextEditor*>(r.in(0, "aiEditField"));
    ASSERT_NE(field, nullptr);
    EXPECT_TRUE(field->isVisible());
    EXPECT_EQ(field->getText(), "close the filter");
    EXPECT_EQ(field->getHighlightedRegion().getLength(), 0);
    EXPECT_LE(field->getTextHeight(), field->getHeight());
    EXPECT_TRUE(r.ev().isEditing());

    r.chat().simulateEscapeKey();
    EXPECT_FALSE(r.ev().isEditing());
    EXPECT_EQ(r.in(0, "aiEditField") != nullptr && r.in(0, "aiEditField")->isVisible(), false);
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "close the filter");
}

TEST_F(AIChatComponentTest, UpInAnEmptyFieldEditsTheLastMessageAndWithTextItStillSteps) {
    EditRig r;
    r.rig.send("first");
    r.rig.send("second");
    auto& field = r.chat().getInputFieldForTesting();
    field.setText("typing", juce::dontSendNotification);
    r.chat().pressKeyInInputForTesting(juce::KeyPress(juce::KeyPress::upKey));
    EXPECT_FALSE(r.ev().isEditing()) << "with text in the field Up keeps stepping focus";
    field.setText({}, juce::dontSendNotification);
    EXPECT_TRUE(r.chat().pressKeyInInputForTesting(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_TRUE(r.ev().isEditing());
    EXPECT_EQ(r.ev().editingId(), r.idAt(2)) << "the last user message";
}

TEST_F(AIChatComponentTest, AResendWithNoWorkAfterAsksNothingAndKeepsTheOldWordingAsVersionOne) {
    EditRig r;
    r.rig.provider->answer = "plain answer";
    r.rig.send("how are you");
    const int before = r.requests();
    const auto id = r.idAt(0);
    r.edit(0, "how is the weather");
    EXPECT_FALSE(r.ev().isAsking());
    EXPECT_EQ(r.requests(), before + 1) << "one request, no extra bubble";
    EXPECT_EQ(r.ev().versionCount(id), 2);
    EXPECT_EQ(r.ev().shownVersion(id), 1);
    EXPECT_EQ(r.chat().getMessageCountForTesting(), 2u);
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "how is the weather");
    auto* label = dynamic_cast<juce::Label*>(r.in(0, "aiVersionLabel"));
    ASSERT_NE(label, nullptr);
    EXPECT_EQ(label->getText(), "2 / 2");
}

TEST_F(AIChatComponentTest, WorkAfterAsksAndListsWhatSynthyAndYouDid) {
    EditRig r;
    r.sendAndApply("close the filter");
    setParam(r.processor(), "resonance", 0.9);
    const int before = r.requests();
    r.edit(0, "open the filter");
    ASSERT_TRUE(r.ev().isAsking());
    EXPECT_EQ(r.requests(), before) << "asking sends nothing";
    const auto& rows = r.ev().questionRows();
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].who, "Synthy");
    EXPECT_TRUE(rows[0].what.contains("1 change")) << rows[0].what;
    EXPECT_EQ(rows[1].who, "You");
    auto* question = r.in(0, "aiEditQuestion");
    ASSERT_NE(question, nullptr);
    EXPECT_TRUE(question->isVisible());
    EXPECT_EQ(question->getTitle(), "You did more after this message");
    auto* ask = dynamic_cast<juce::Button*>(r.in(0, "aiEditAskBelow"));
    auto* back = dynamic_cast<juce::Button*>(r.in(0, "aiEditGoBack"));
    ASSERT_TRUE(ask != nullptr && back != nullptr);
    EXPECT_TRUE(back->isEnabled());
    r.chat().simulateEscapeKey();
    EXPECT_FALSE(r.ev().isAsking()) << "Esc goes back to editing";
    EXPECT_TRUE(r.ev().isEditing());
}

TEST_F(AIChatComponentTest, AskBelowUndoesNothingAndSendsTheNewWordsAsANewMessageWithAQuote) {
    EditRig r;
    r.sendAndApply("close the filter");
    setParam(r.processor(), "resonance", 0.9);
    r.plan(500.0);
    r.edit(0, "open the filter");
    ASSERT_TRUE(r.ev().isAsking());
    const int batches = r.rig.host.batches;
    dynamic_cast<juce::Button*>(r.in(0, "aiEditAskBelow"))->onClick();
    settle();
    settle();
    EXPECT_EQ(r.rig.host.batches, batches) << "nothing was undone";
    EXPECT_NEAR(param(r.processor(), "cutoff"), 800.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "resonance"), 0.9, 0.01);
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "close the filter") << "the original keeps its wording";
    ASSERT_GE(r.chat().getMessageCountForTesting(), 4u);
    const size_t last = 2;
    EXPECT_EQ(r.chat().getMessageTextForTesting(last), "open the filter");
    EXPECT_TRUE(r.chat().cardReplyForTesting().replyTitleAt(last).contains("close the filter"));
    EXPECT_EQ(r.ev().versionCount(r.idAt(0)), 1);
}

TEST_F(AIChatComponentTest, GoBackRestoresTheProjectInOneStepResetsTheHistoryAndSwitchingFollowsTheVersions) {
    EditRig r(false);
    r.sendAndApply("close the filter");
    setParam(r.processor(), "resonance", 0.9);
    const auto id = r.idAt(0);
    r.plan(500.0);
    r.edit(0, "open the filter");
    ASSERT_TRUE(r.ev().isAsking());
    const int batches = r.rig.host.batches;
    const int requests = r.requests();
    dynamic_cast<juce::Button*>(r.in(0, "aiEditGoBack"))->onClick();
    settle();
    settle();
    EXPECT_EQ(r.rig.host.batches, batches + 1) << "the restore is one undo step";
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "resonance"), 0.2, 0.01);
    EXPECT_EQ(r.requests(), requests + 1);
    EXPECT_EQ(r.ev().versionCount(id), 2);
    EXPECT_EQ(r.ev().shownVersion(id), 1);
    int users = 0;
    juce::String all;
    for (const auto& turn : r.rig.provider->lastConversation) {
        users += turn.role == "user" ? 1 : 0;
        all += turn.content;
    }
    EXPECT_EQ(users, 1) << "the model hears only the turns before the message, and the new wording";
    EXPECT_FALSE(all.contains("close the filter"));
    EXPECT_TRUE(all.contains("open the filter"));

    // Version one whole: the project as it ended there, with the hand-moved value, no request.
    const int sent = r.requests();
    r.ev().step(id, -1);
    settle();
    EXPECT_EQ(r.requests(), sent);
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "close the filter");
    EXPECT_GE(r.chat().getMessageCountForTesting(), 2u);
    EXPECT_NEAR(param(r.processor(), "cutoff"), 800.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "resonance"), 0.9, 0.01);
    EXPECT_EQ(r.ev().shownVersion(id), 0);
    EXPECT_TRUE(r.rig.findTitled("Undo edit plan").size() == 1u) << "the card of version one shows applied again";

    r.ev().step(id, +1);
    settle();
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "open the filter");
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
    EXPECT_EQ(r.requests(), sent);
}

TEST_F(AIChatComponentTest, UndoAfterGoBackFlipsTheSwitcherBackToVersionOne) {
    EditRig r;
    r.sendAndApply("close the filter");
    setParam(r.processor(), "resonance", 0.9);
    const auto id = r.idAt(0);
    r.edit(0, "open the filter");
    dynamic_cast<juce::Button*>(r.in(0, "aiEditGoBack"))->onClick();
    settle();
    settle();
    ASSERT_EQ(r.ev().shownVersion(id), 1);
    ASSERT_TRUE(r.rig.host.undo.undo()) << "Cmd+Z of the restore";
    settle();
    EXPECT_EQ(r.ev().shownVersion(id), 0) << "the project is version one's again, so its words show";
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "close the filter");
    ASSERT_TRUE(r.rig.host.undo.redo());
    settle();
    EXPECT_EQ(r.ev().shownVersion(id), 1);
}

TEST_F(AIChatComponentTest, AfterTheProjectReopensGoBackIsOffAndTheArrowsSwitchWordsOnly) {
    EditRig r;
    r.sendAndApply("close the filter");
    r.rig.chat->setProjectLoading(true);
    r.rig.chat->setProjectLoading(false);
    r.edit(0, "open the filter");
    ASSERT_TRUE(r.ev().isAsking()) << "the applied card is still work to lose";
    auto* back = dynamic_cast<juce::Button*>(r.in(0, "aiEditGoBack"));
    ASSERT_NE(back, nullptr);
    EXPECT_FALSE(back->isEnabled());
    EXPECT_EQ(back->getTooltip(), "The project copy from before this message is gone after reopening");
    r.ev().cancel();
    r.ev().cancel();

    // Words only: a message with versions made before the reopen switches without touching the project.
    EditRig q;
    q.rig.provider->answer = "plain";
    q.rig.send("one");
    const auto id = q.idAt(0);
    q.edit(0, "two");
    q.rig.chat->setProjectLoading(true);
    q.rig.chat->setProjectLoading(false);
    const double cutoff = param(q.processor(), "cutoff");
    q.ev().step(id, -1);
    settle();
    EXPECT_EQ(q.chat().getMessageTextForTesting(0), "one");
    EXPECT_NEAR(param(q.processor(), "cutoff"), cutoff, 0.01);
    auto* note = q.in(0, "aiVersionNote");
    ASSERT_NE(note, nullptr);
    EXPECT_TRUE(note->isVisible());
}

TEST_F(AIChatComponentTest, VersionsSurviveSavingAndReopeningTheChat) {
    EditRig r;
    r.rig.provider->answer = "plain";
    r.rig.send("one");
    r.edit(0, "two");
    const auto saved = synth::LocalHistoryStore::list(r.rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);
    EXPECT_TRUE(saved[0].hasVersions);
    synth::LocalConversation conversation;
    ASSERT_TRUE(synth::LocalHistoryStore::get(r.rig.historyDir, saved[0].id, conversation));
    EXPECT_TRUE(conversation.hasVersions);
    ASSERT_EQ(conversation.messages[0].versions.size(), 2u);
    EXPECT_EQ(conversation.messages[0].versions[0].text, "one");
    EXPECT_EQ(conversation.messages[0].versions[1].text, "two");
    EXPECT_EQ(conversation.messages[0].versionShown, 1);

    r.chat().simulateNewChatForTesting();
    EXPECT_EQ(r.chat().getMessageCountForTesting(), 0u);
    r.chat().simulateRestoreConversationForTesting(saved[0].id, false);
    settle();
    ASSERT_EQ(r.chat().getMessageCountForTesting(), 2u);
    const auto id = r.idAt(0);
    EXPECT_EQ(r.ev().versionCount(id), 2);
    EXPECT_EQ(r.ev().shownVersion(id), 1);
    r.ev().step(id, -1);
    settle();
    EXPECT_EQ(r.chat().getMessageTextForTesting(0), "one");
    EXPECT_EQ(r.chat().getMessageCountForTesting(), 2u) << "version one's answer came back with it";
}

TEST(EditVersionsHistory, AChatWithVersionsOpensFromTheLocalRecordForAProAccount) {
    synth::LocalConversationSummary here;
    here.id = "local-1";
    here.cloudId = "cloud-1";
    here.updatedAt = "2026-12-01T10:00:00Z";
    here.hasVersions = true;
    synth::LocalConversationSummary plain = here;
    plain.id = "local-2";
    plain.cloudId = "cloud-2";
    plain.hasVersions = false;
    synth::LocalConversationSummary row1, row2;
    row1.id = "cloud-1";
    row1.updatedAt = "2026-12-01T10:00:00Z";
    row2.id = "cloud-2";
    row2.updatedAt = "2026-12-01T10:00:00Z";
    const auto merged = synth::LocalHistoryStore::mergeSongChats({row1, row2}, {here, plain});
    ASSERT_EQ(merged.size(), 2u);
    for (const auto& row : merged)
        EXPECT_EQ(row.localId.isNotEmpty(), row.id == "cloud-1") << row.id;
}

TEST(EditVersionsHistory, TheHeaderFlagIsReadFromTheHeadOfTheFile) {
    synth::LocalConversation conversation;
    conversation.id = "a";
    conversation.hasVersions = true;
    synth::LocalConversationMessage message{"user", "hi", "t", {}, 0};
    message.versions.push_back({"hi", {{"assistant", "yes", "t", {}, 0}}});
    message.versions.push_back({"hello", {}});
    message.versionShown = 1;
    conversation.messages.push_back(message);
    const auto text = juce::JSON::toString(synth::LocalHistoryStore::conversationToVar(conversation));
    synth::LocalConversationSummary summary;
    ASSERT_TRUE(
        synth::LocalHistoryStore::summaryFromHead(text.substring(0, text.indexOf("\"messages\"") + 14), summary));
    EXPECT_TRUE(summary.hasVersions);
    synth::LocalConversation back;
    ASSERT_TRUE(synth::LocalHistoryStore::conversationFromVar(juce::JSON::parse(text), back));
    ASSERT_EQ(back.messages[0].versions.size(), 2u);
    EXPECT_EQ(back.messages[0].versions[0].messages[0].content, "yes");
    EXPECT_EQ(back.messages[0].versionShown, 1);
}

TEST_F(AIChatComponentTest, ThePencilAndSwitcherSitInsideTheBubbleAtTheNarrowWidths) {
    for (const int width : {280, 340, 520}) {
        EditRig r;
        r.rig.provider->answer = "plain";
        r.chat().setSize(width, 700);
        r.rig.send("a fairly long message to wrap over a couple of lines at the narrow widths of the chat panel");
        r.edit(0, "a different and just as long message to wrap over a few lines at the narrow chat widths");
        auto* bubble = r.bubble(0);
        auto* pencil = r.in(0, "aiEditPencil");
        auto* switcher = r.in(0, "aiVersionSwitcher");
        auto* text = r.in(0, "chatMessageText");
        ASSERT_TRUE(bubble != nullptr && pencil != nullptr && switcher != nullptr && text != nullptr) << width;
        const auto inside = bubble->getLocalBounds();
        EXPECT_TRUE(inside.contains(pencil->getBounds())) << width;
        EXPECT_TRUE(inside.contains(switcher->getBounds())) << width;
        EXPECT_FALSE(pencil->getBounds().intersects(switcher->getBounds())) << width;
        EXPECT_GE(bubble->getLocalPoint(text, juce::Point<int>()).getY(), pencil->getBottom())
            << "the pencil never covers the text, at " << width;
        EXPECT_GE(switcher->getX(), 40) << "clear of the YOU label, at " << width;

        ASSERT_TRUE(r.ev().beginEdit(r.idAt(0)));
        settle();
        // Editing grows (and may rebuild) the bubble, so read the bubble that holds the field now.
        auto* editing = r.bubble(0);
        auto* field = dynamic_cast<juce::TextEditor*>(r.in(0, "aiEditField"));
        ASSERT_TRUE(editing != nullptr && field != nullptr) << width;
        EXPECT_TRUE(editing->getLocalBounds().contains(editing->getLocalArea(field, field->getLocalBounds())))
            << "the editor sits inside its bubble, at " << width;
        EXPECT_LE(field->getTextHeight(), field->getHeight()) << "the text fits at the drawn font, at " << width;
        r.ev().cancel();
    }
}
