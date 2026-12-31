// AIChatComponentCardUndoTests.cpp
// The edit plan card's Undo and Apply again: the button states, the question that appears only when a hand edit
// overlaps a setting the plan changed (Cancel, keep mine, Undo all, Escape), the status line, the card following
// Cmd+Z, and the change rows. Shared mocks live in AIChatComponentTestFixture.h and PlanRig.h.

#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "PlanRig.h"

using namespace plan_rig;

namespace {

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

juce::Component* findById(PlanRig& rig, const juce::String& id) {
    juce::Component* found = nullptr;
    std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
        for (auto* child : c->getChildren()) {
            if (child->getComponentID() == id && found == nullptr)
                found = child;
            walk(child);
        }
    };
    if (auto* list = findMessageList(*rig.chat))
        walk(list);
    return found;
}

bool showing(juce::Component* c) { return c != nullptr && c->isVisible(); }

// A card over a project with one Filter, and the plan that sets its cutoff and resonance.
struct UndoRig {
    UndoRig() {
        rig.service.setUndoManager(&rig.host.undo);
        filter = rig.engine.getGraph().addNode(std::make_unique<FilterModule>());
        setParam(filter->getProcessor(), "cutoff", 2000.0);
        setParam(filter->getProcessor(), "resonance", 0.2);
        rig.provider->answer = juce::String(R"({"mode":"merge","nodes":[{"id":)") +
                               juce::String((int)filter->nodeID.uid) +
                               R"(,"type":"Filter","params":{"cutoff":800,"resonance":0.6}}],"connections":[]})";
        rig.send("close the filter");
    }
    juce::AudioProcessor* processor() { return filter->getProcessor(); }
    juce::Button* button(const juce::String& title) { return findButtonTitled(rig, title); }
    void click(const juce::String& title) {
        auto* b = button(title);
        ASSERT_NE(b, nullptr) << title;
        b->onClick();
    }
    PlanRig rig;
    juce::AudioProcessorGraph::Node::Ptr filter;
};

} // namespace

TEST_F(AIChatComponentTest, TheCardWalksApplyThenUndoThenApplyAgain) {
    UndoRig r;
    EXPECT_NE(r.button("Apply edit plan"), nullptr);
    EXPECT_EQ(r.button("Undo edit plan"), nullptr);

    r.click("Apply edit plan");
    EXPECT_NEAR(param(r.processor(), "cutoff"), 800.0, 1.0);
    EXPECT_NE(r.button("Undo edit plan"), nullptr) << "Applied: Undo takes its place";
    EXPECT_EQ(r.button("Apply edit plan"), nullptr);
    ASSERT_NE(findById(r.rig, "planStatus"), nullptr);
    EXPECT_EQ(r.rig.findTitled("Applied").size(), 1u);

    const int batches = r.rig.host.batches;
    r.click("Undo edit plan");
    EXPECT_EQ(r.rig.host.batches, batches + 1) << "the card's Undo is one step";
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "resonance"), 0.2, 0.01);
    EXPECT_NE(r.button("Apply edit plan again"), nullptr) << "Undone: Apply again";
    EXPECT_EQ(r.button("Undo edit plan"), nullptr);
    EXPECT_EQ(r.rig.findTitled("Undone").size(), 1u);

    r.click("Apply edit plan again");
    EXPECT_NEAR(param(r.processor(), "cutoff"), 800.0, 1.0);
    EXPECT_NE(r.button("Undo edit plan"), nullptr);
    EXPECT_EQ(r.rig.provider->capabilityCalls, 1) << "Undo and Apply again send no request";
}

TEST_F(AIChatComponentTest, TheQuestionAppearsOnlyWhenAHandEditOverlapsAChangedSetting) {
    UndoRig r;
    r.click("Apply edit plan");

    // A hand edit of a setting the plan did not touch: no question, the hand edit stays.
    setParam(r.processor(), "drive", 5.0);
    const auto drive = param(r.processor(), "drive");
    r.click("Undo edit plan");
    EXPECT_FALSE(showing(findById(r.rig, "planConflict")));
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "drive"), drive, 0.01);

    // Put it back, then move a setting the plan changed: now Undo asks, and Cancel leaves everything as it is.
    r.click("Apply edit plan again");
    setParam(r.processor(), "cutoff", 5000.0);
    r.click("Undo edit plan");
    ASSERT_TRUE(showing(findById(r.rig, "planConflict")));
    EXPECT_NEAR(param(r.processor(), "cutoff"), 5000.0, 1.0) << "asking changes nothing";
    EXPECT_TRUE(findById(r.rig, "planConflict")->getDescription().contains("You moved Filter Cutoff"))
        << "named as the card's row names it, not by its parameter id";
    r.click("Cancel undo");
    EXPECT_FALSE(showing(findById(r.rig, "planConflict")));
    EXPECT_NEAR(param(r.processor(), "cutoff"), 5000.0, 1.0);
    EXPECT_NE(r.button("Undo edit plan"), nullptr) << "Cancel leaves the card applied";

    // Undo, keep mine: the rest goes back and the hand value stays.
    r.click("Undo edit plan");
    r.click("Undo, keep my changes");
    EXPECT_NEAR(param(r.processor(), "cutoff"), 5000.0, 1.0);
    EXPECT_NEAR(param(r.processor(), "resonance"), 0.2, 0.01);
    EXPECT_NE(r.button("Apply edit plan again"), nullptr) << "the plan's values are nowhere: the card reads undone";
}

TEST_F(AIChatComponentTest, EscapeOnTheUndoQuestionIsCancel) {
    UndoRig r;
    r.click("Apply edit plan");
    setParam(r.processor(), "cutoff", 5000.0);
    r.click("Undo edit plan");
    auto* question = findById(r.rig, "planConflict");
    ASSERT_TRUE(showing(question));
    EXPECT_FALSE(question->keyPressed(juce::KeyPress('a'))) << "other keys go on to the chat";
    EXPECT_TRUE(question->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(showing(findById(r.rig, "planConflict")));
    EXPECT_NEAR(param(r.processor(), "cutoff"), 5000.0, 1.0) << "Escape undoes nothing";
    EXPECT_NE(r.button("Undo edit plan"), nullptr);
}

TEST_F(AIChatComponentTest, UndoAllPutsEverythingBackOverAHandEdit) {
    UndoRig r;
    r.click("Apply edit plan");
    setParam(r.processor(), "cutoff", 5000.0);
    r.click("Undo edit plan");
    r.click("Undo all changes");
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
}

// The status beside the buttons is never cut ("Appli..."): in a narrow chat it reads whole in the rating row instead.
TEST_F(AIChatComponentTest, TheAppliedStatusReadsWholeAtNarrowAndWideChats) {
    for (const int chatWidth : {280, 340, 520}) {
        UndoRig r;
        r.rig.chat->setSize(chatWidth, 700);
        r.click("Apply edit plan");
        r.rig.chat->setSize(chatWidth, 700);
        auto* status = dynamic_cast<juce::Label*>(findById(r.rig, "planStatus"));
        ASSERT_NE(status, nullptr);
        const int needs = juce::GlyphArrangement::getStringWidthInt(status->getFont(), status->getText());
        EXPECT_GE(status->getWidth(), needs) << "chat " << chatWidth;
        auto* undo = r.button("Undo edit plan");
        ASSERT_NE(undo, nullptr);
        EXPECT_FALSE(status->getBounds().intersects(undo->getBounds())) << "chat " << chatWidth;
    }
}

TEST_F(AIChatComponentTest, CmdZAndShiftCmdZFlipTheCardBetweenAppliedAndUndone) {
    UndoRig r;
    r.click("Apply edit plan");
    r.click("Undo edit plan");
    ASSERT_NE(r.button("Apply edit plan again"), nullptr);

    ASSERT_TRUE(r.rig.host.undo.undo()) << "Cmd+Z brings the plan back";
    EXPECT_NEAR(param(r.processor(), "cutoff"), 800.0, 1.0);
    EXPECT_NE(r.button("Undo edit plan"), nullptr) << "the card reads Applied again";

    ASSERT_TRUE(r.rig.host.undo.redo()) << "Shift+Cmd+Z undoes it again";
    EXPECT_NEAR(param(r.processor(), "cutoff"), 2000.0, 1.0);
    EXPECT_NE(r.button("Apply edit plan again"), nullptr);
}

TEST_F(AIChatComponentTest, ARowNamesThePartTheSettingAndBothValues) {
    UndoRig r;
    auto* row = findById(r.rig, "planRow:0");
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(row->getTitle().startsWith("Filter, ")) << row->getTitle();
    EXPECT_TRUE(row->getTitle().contains(" to ")) << row->getTitle();
    EXPECT_NE(findById(r.rig, "planRow:1"), nullptr) << "one row per changed setting";
}

// Regression test for FRO3603: every later answer redraws the chat and builds new cards; an undone card stays undone.
TEST_F(AIChatComponentTest, AnUndoneCardStaysUndoneAfterALaterAnswer) {
    for (const bool byKeys : {false, true}) {
        SCOPED_TRACE(byKeys ? "Cmd+Z" : "card Undo");
        UndoRig r;
        r.click("Apply edit plan");
        if (byKeys)
            ASSERT_TRUE(r.rig.host.undo.undo());
        else
            r.click("Undo edit plan");
        r.rig.provider->answer = "A filter removes frequencies.";
        r.rig.send("what does a filter do?");
        EXPECT_NE(r.button("Apply edit plan again"), nullptr);
        EXPECT_EQ(r.button("Undo edit plan"), nullptr);
        EXPECT_EQ(r.rig.findTitled("Undone").size(), 1u);
        EXPECT_EQ(r.rig.findTitled("Applied").size(), 0u);

        r.click("Apply edit plan again");
        r.rig.send("and a resonance?");
        EXPECT_NE(r.button("Undo edit plan"), nullptr) << "put back, it redraws Applied";
        EXPECT_EQ(r.rig.findTitled("Undone").size(), 0u);
    }
}
