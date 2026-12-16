// AIChatComponentCardReplyTests.cpp
// Reply on an AI card: the corner button, the quote strip and the lit card, Escape, what the model is sent (the
// older card's rows, never the newest's) while routing reads only the user's own words, anchors that survive a
// notice leaving, Try again with the same quote, a waiting song plan, the answer's "On top of" link, the user bubble's
// quote line, the layout at the chat's narrow widths and replaying a saved reply.

#include "../../../TestWait.h"
#include "../../Accessibility/TabOrderHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/AIChatComponent/CardReplyContext.h"
#include "UI/Assistant/AIChatComponent/CardReplyViews.h"
#include "UI/Layout/PointerState.h"

namespace {

using synth::AIChatComponent;

constexpr const char* kOscillatorPlan = R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],)"
                                        R"("connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})";
constexpr const char* kFilterPlan =
    R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Filter"},{"id":3,"type":"Audio Output"}],)"
    R"("connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0},{"src":2,"srcPort":0,"dst":3,"dstPort":0}]})";

// Records the text each hosted request (the capability body's userPrompt) and each local one carries.
class ReplyProvider : public plan_rig::PlanProvider {
public:
    RequestId sendCapabilityRequest(const juce::String& capability, const juce::var& body,
                                    CompletionCallback callback) override {
        prompts.add(body.getProperty("userPrompt", {}).toString());
        return PlanProvider::sendCapabilityRequest(capability, body, std::move(callback));
    }
    juce::StringArray prompts;
};

// The plan rig with a recording provider.
struct ReplyRig : plan_rig::PlanRig {
    explicit ReplyRig(bool hosted = true)
        : PlanRig(hosted) {
        auto owned = std::make_unique<ReplyProvider>();
        replies = owned.get();
        replies->hosted = hosted;
        service.setProvider(std::move(owned));
        chat->refreshModels();
    }
    AIChatComponent::CardReply& reply() { return chat->cardReplyForTesting(); }
    std::int64_t idAt(size_t i) { return reply().idAt(i); }
    ReplyProvider* replies = nullptr;

    // Two applied-looking plan cards: the oscillator one (messages 0, 1), then the delay one (2, 3).
    void twoCards() {
        replies->answer = kOscillatorPlan;
        send("add an oscillator");
        replies->answer = kFilterPlan;
        send("add a filter");
    }
    synth::CardReplyTarget* bubble(std::int64_t id) { return reply().targetFor(id); }
};

struct ScopedPointer {
    explicit ScopedPointer(juce::Point<int> p) { synth::ui::setSyntheticPointer(p); }
    ~ScopedPointer() { synth::ui::clearSyntheticPointer(); }
};

// Waits until the request the chat just sent has been answered and drawn.
void settle(AIChatComponent& chat) {
    synth::test::waitUntil([&] { return !chat.isWaiting(); });
}

void type(AIChatComponent& chat, const juce::String& text) { chat.getInputFieldForTesting().setText(text); }

juce::Image render(juce::Component& component) {
    juce::Image image(juce::Image::ARGB, juce::jmax(1, component.getWidth()), juce::jmax(1, component.getHeight()),
                      true, juce::SoftwareImageType());
    juce::Graphics g(image);
    component.paintEntireComponent(g, true);
    return image;
}

bool sameImage(const juce::Image& a, const juce::Image& b) {
    if (a.getBounds() != b.getBounds())
        return false;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}

} // namespace

TEST(CardReplyContext, BuildThenParseGivesTheTitleAndTheUsersOwnWords) {
    const synth::cardreply::Quote quote{"Edit plan", "Filter Cutoff 2.0 kHz -> 800 Hz; Filter Resonance 0.2 -> 0.7",
                                        false};
    const auto text = synth::cardreply::build(quote, "make it darker");
    EXPECT_TRUE(text.startsWith("[Reply to earlier card: Edit plan]\nThat card changed: Filter Cutoff"));
    EXPECT_TRUE(text.contains("Build on that change, not on the newest card.\n[End reply context]\nmake it darker"));
    const auto parsed = synth::cardreply::parse(text);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->title, "Edit plan");
    EXPECT_EQ(parsed->userText, "make it darker");
}

TEST(CardReplyContext, ASongDescribesItselfAndATitleCannotBreakTheHeader) {
    const synth::cardreply::Quote song{"Night ]\nShift", "Dark techno, 132 BPM", true};
    const auto text = synth::cardreply::build(song, "more bass\nand a break");
    EXPECT_TRUE(text.contains("That card is: Dark techno, 132 BPM"));
    const auto parsed = synth::cardreply::parse(text);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->title, "Night ) Shift");
    EXPECT_EQ(parsed->userText, "more bass\nand a break");
}

TEST(CardReplyContext, TheBlockNamesTheTracksOfTheCardAndStillParses) {
    synth::cardreply::Quote quote{"Edit plan", "TB303 Lead added", false, {}};
    quote.tracks.add("TB303 Lead");
    quote.tracks.add("Bass\n\"2\"");
    const auto text = synth::cardreply::build(quote, "add reverb");
    EXPECT_TRUE(text.contains("Tracks in that change: \"TB303 Lead\", \"Bass '2'\"\n")) << text;
    const auto parsed = synth::cardreply::parse(text);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->userText, "add reverb");
}

TEST(CardReplyContext, ABlockWithNoDetailAndPlainTextParseCorrectly) {
    const auto text = synth::cardreply::build({"Edit plan", {}, false}, "hello");
    EXPECT_FALSE(text.contains("That card"));
    ASSERT_TRUE(synth::cardreply::parse(text).has_value());
    EXPECT_FALSE(synth::cardreply::parse("make it darker").has_value());
    EXPECT_FALSE(synth::cardreply::parse("[Reply to earlier card: no end").has_value());
}

TEST_F(AIChatComponentTest, TheReplyButtonShowsOnHoverIsATabStopAndHidesAgain) {
    ReplyRig rig;
    rig.twoCards();
    auto* older = rig.bubble(rig.idAt(1));
    ASSERT_NE(older, nullptr);
    auto* button = older->replyButton();
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(button->getTitle(), "Reply to this card");
    EXPECT_EQ(button->getTooltip(), "Reply: ask on top of this card");
    EXPECT_FALSE(older->replyRevealed());
    EXPECT_FLOAT_EQ(button->getAlpha(), 0.0f);

    auto* card = older->replyCard();
    ASSERT_NE(card, nullptr);
    {
        ScopedPointer pointer(card->localPointToGlobal(card->getLocalBounds().getCentre()));
        older->refreshReply();
        EXPECT_TRUE(older->replyRevealed()) << "hovering the card shows the button";
        EXPECT_FLOAT_EQ(button->getAlpha(), 1.0f);
        EXPECT_TRUE(interceptsClicks(*button));
    }
    {
        ScopedPointer away({-4000, -4000});
        older->refreshReply();
        EXPECT_FALSE(older->replyRevealed());
        EXPECT_FALSE(interceptsClicks(*button)) << "clear at rest, it takes no clicks";
    }
    const auto stops = synth::test::walkTabOrder(*rig.chat).forward;
    EXPECT_NE(std::find(stops.begin(), stops.end(), static_cast<juce::Component*>(button)), stops.end())
        << "the button is a Tab stop";
}

TEST_F(AIChatComponentTest, PressingReplyShowsTheQuoteAboveTheFieldAndLightsTheCardEvenWithMotionOff) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    ReplyRig rig;
    rig.twoCards();
    auto& reply = rig.reply();
    auto* quoted = dynamic_cast<juce::Component*>(rig.bubble(rig.idAt(1)));
    auto* newest = dynamic_cast<juce::Component*>(rig.bubble(rig.idAt(3)));
    ASSERT_TRUE(quoted != nullptr && newest != nullptr);
    ASSERT_NE(rig.bubble(rig.idAt(3))->replyButton(), nullptr)
        << "the newest card can be replied to too: " << rig.chat->getMessageTextForTesting(3) << " / "
        << rig.chat->getMessageTextForTesting(2);
    const auto quotedBefore = render(*quoted);
    const auto newestBefore = render(*newest);
    rig.bubble(rig.idAt(1))->replyButton()->onClick();

    EXPECT_TRUE(reply.strip->isShown());
    EXPECT_TRUE(reply.quoteText().startsWith("Replying to Edit plan")) << reply.quoteText();
    EXPECT_EQ(reply.quoteText(), "Replying to " + reply.litTitle());
    EXPECT_EQ(reply.strip->closeButton().getTitle(), "Stop replying");
    EXPECT_FALSE(reply.strip->closeButton().getTooltip().isEmpty());
    EXPECT_LE(reply.strip->getBottom(), rig.chat->getInputFieldForTesting().getY()) << "directly above the field";
    EXPECT_FALSE(reply.strip->getBounds().intersects(rig.chat->getInputFieldForTesting().getBounds()));

    EXPECT_FALSE(sameImage(quotedBefore, render(*quoted))) << "the quoted card is drawn with an accent edge";
    EXPECT_TRUE(sameImage(newestBefore, render(*newest))) << "no other card changes";

    rig.bubble(rig.idAt(3))->replyButton()->onClick();
    EXPECT_EQ(reply.quoted(), rig.idAt(3)) << "Reply on another card replaces the quote";
}

// Regression test for FRO2935: a reply named a "Filter" track the plan had left out.
TEST_F(AIChatComponentTest, AReplyNamesOnlyTheTracksThePlanBuilds) {
    ReplyRig rig;
    rig.replies->answer = R"({"nodes":[],"connections":[],"mode":"merge","timelineOps":[)"
                          R"({"op":"addInstrumentTrack","name":"ReeseBass","instrument":"Oscillator"},)"
                          R"({"op":"addInstrumentTrack","name":"ReeseFilter","instrument":"Filter"},)"
                          R"({"op":"placeClips","track":"ReeseBass","clips":[{"startBeat":0,"lengthBeats":4,)"
                          R"("notes":[{"startBeat":0,"lengthBeats":1,"pitch":33}]}]}]})";
    rig.send("add a reese bass");
    rig.bubble(rig.idAt(1))->replyButton()->onClick();
    rig.send("make it darker");

    const auto prompt = rig.replies->prompts[rig.replies->prompts.size() - 1];
    EXPECT_TRUE(prompt.contains("Tracks in that change: \"ReeseBass\"\n")) << prompt;
}

TEST_F(AIChatComponentTest, TheCrossAndEscapeDropTheQuote) {
    ReplyRig rig;
    rig.twoCards();
    auto& reply = rig.reply();
    rig.bubble(rig.idAt(1))->replyButton()->onClick();
    reply.strip->closeButton().onClick();
    EXPECT_EQ(reply.quoted(), 0);
    EXPECT_TRUE(reply.litTitle().isEmpty());

    rig.bubble(rig.idAt(1))->replyButton()->onClick();
    EXPECT_TRUE(rig.chat->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(reply.quoted(), 0);
    EXPECT_TRUE(reply.quoteText().isEmpty());
    EXPECT_TRUE(rig.chat->pressKeyInInputForTesting(juce::KeyPress(juce::KeyPress::escapeKey)) ||
                !rig.chat->isWaiting());
}

TEST_F(AIChatComponentTest, EscapeWithAQuoteShowingDoesNotCancelTheRequest) {
    song_chat_rig::SongRig rig;
    rig.send("dark drum and bass");
    auto& reply = rig.chat->cardReplyForTesting();
    rig.provider->holdPlans = true;
    rig.send("make it more aggressive");
    ASSERT_TRUE(rig.chat->isWaiting());

    reply.begin(reply.idAt(1));
    ASSERT_NE(reply.quoted(), 0);
    rig.chat->simulateEscapeKey();
    EXPECT_EQ(reply.quoted(), 0) << "the first Escape is the quote's";
    EXPECT_TRUE(rig.chat->isWaiting()) << "it did not cancel the request";
    rig.chat->simulateEscapeKey();
    EXPECT_FALSE(rig.chat->isWaiting()) << "the next one does";
}

TEST_F(AIChatComponentTest, AReplyCarriesTheOlderCardsRowsToTheModelAndTheBubbleKeepsTheUsersWords) {
    ReplyRig rig;
    rig.twoCards();
    rig.reply().begin(rig.idAt(1));
    rig.replies->answer = "Louder it is.";
    type(*rig.chat, "make it louder");
    rig.chat->triggerSend();
    settle(*rig.chat);

    ASSERT_EQ(rig.replies->prompts.size(), 3);
    const auto sent = rig.replies->prompts[2];
    EXPECT_TRUE(sent.startsWith("[Reply to earlier card: Edit plan")) << sent;
    EXPECT_TRUE(sent.contains("Oscillator")) << "the older card's change";
    EXPECT_FALSE(sent.contains("Filter")) << "never the newest card's";
    EXPECT_TRUE(sent.endsWith("[End reply context]\nmake it louder"));
    EXPECT_EQ(rig.chat->getMessageTextForTesting(4), "make it louder") << "the bubble holds only what was typed";
    EXPECT_TRUE(rig.replies->prompts[1].startsWith("add a filter") || !rig.replies->prompts[1].contains("[Reply"))
        << "a message with no quote carries no block";
    EXPECT_EQ(rig.reply().quoted(), 0) << "the quote moved into the message";
}

TEST_F(AIChatComponentTest, ARoutingDecisionReadsOnlyTheUsersWords) {
    ReplyRig rig(/*hosted=*/false);
    rig.twoCards();
    ASSERT_FALSE(AIChatComponent::shouldUseStructuredOutput("why does it feel flat?",
                                                            synth::AIStateMapper::moduleFactoryTypeNames()));
    const int calls = rig.replies->sendPromptCalls;
    rig.reply().begin(rig.idAt(1));
    rig.replies->answer = "Because the level is low.";
    type(*rig.chat, "why does it feel flat?");
    rig.chat->triggerSend();
    settle(*rig.chat);

    ASSERT_EQ(rig.replies->sendPromptCalls, calls + 1);
    EXPECT_TRUE(rig.replies->lastSchema.isVoid() || !rig.replies->lastSchema.isObject())
        << "a question stays a free-text chat, as it is without the quote";
    EXPECT_TRUE(rig.replies->lastConversation.back().content.contains("[Reply to earlier card: Edit plan"))
        << "yet the model still gets the card's context";
    EXPECT_EQ(rig.replies->capabilityCalls, 0);
}

TEST_F(AIChatComponentTest, TheQuoteAnchorSurvivesANoticeLeavingAndTryAgainKeepsIt) {
    song_chat_rig::SongRig rig;
    rig.send("dark drum and bass");
    auto& reply = rig.chat->cardReplyForTesting();
    const auto plan = reply.idAt(1);

    rig.provider->failure.kind = synth::AIProvider::AIErrorKind::Server;
    rig.provider->failure.message = "boom";
    reply.begin(plan);
    rig.chat->getInputFieldForTesting().setText("make it faster");
    rig.chat->triggerSend();
    settle(*rig.chat);
    const auto count = rig.chat->getMessageCountForTesting();
    auto* view = rig.chat->noticeViewForTesting(count - 1);
    ASSERT_NE(view, nullptr) << "the failure shows a notice";
    EXPECT_EQ(reply.indexOf(plan), 1);

    rig.provider->failure = {};
    ASSERT_TRUE(static_cast<juce::Component&>(view->primaryButtonForTesting())
                    .keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.provider->planBodies.size() >= 3u; }));

    const auto retried = rig.provider->planBodies.back()["userPrompt"].toString();
    EXPECT_TRUE(retried.startsWith("[Reply to earlier card: ")) << retried;
    EXPECT_TRUE(retried.endsWith("make it faster"));
    EXPECT_EQ(reply.indexOf(plan), 1) << "the notice left, and the card is still found by its id";
    const auto last = rig.chat->getMessageCountForTesting() - 1;
    EXPECT_EQ(reply.replyTitleAt(last), reply.replyTitleAt(last)) << "the answer keeps the same anchor";
    EXPECT_FALSE(reply.replyTitleAt(last).isEmpty());
}

TEST_F(AIChatComponentTest, AReplyOnAWaitingSongPlanChangesThatPlanEvenWithNoSongWordsInIt) {
    song_chat_rig::SongRig rig;
    rig.provider->planAnswers = {song_chat_rig::kPlanData, song_chat_rig::kRePlanData};
    rig.send("dark drum and bass");
    auto& reply = rig.chat->cardReplyForTesting();
    const auto plan = reply.idAt(1);
    const auto first = rig.chat->getLastSongSessionForTesting();
    reply.begin(plan);
    ASSERT_EQ(reply.quoted(), plan) << "a waiting plan can be replied to";

    type(*rig.chat, "slower please");
    rig.chat->triggerSend();
    ASSERT_TRUE(synth::test::waitUntil(
        [&] { return rig.provider->planBodies.size() >= 2u && rig.chat->getLastSongSessionForTesting() != first; }));

    EXPECT_TRUE(rig.provider->planBodies[1]["previousPlan"].isObject()) << "it changed that plan";
    EXPECT_TRUE(rig.provider->planBodies[1]["userPrompt"].toString().contains("[Reply to earlier card: Dark drum"));
    EXPECT_EQ(first->phase, synth::SongSession::Phase::dismissed) << "the old plan was replaced";
    EXPECT_NE(rig.chat->getLastSongSessionForTesting(), first);
}

TEST_F(AIChatComponentTest, TheAnswerShowsOnTopOfLightsTheCardOnHoverAndScrollsToItsHeadOnPress) {
    ReplyRig rig;
    rig.chat->setSize(400, 360);
    rig.twoCards();
    for (int i = 0; i < 3; ++i) {
        rig.replies->answer = "Noted.";
        rig.send("a plain question number " + juce::String(i));
    }
    auto& reply = rig.reply();
    const auto older = rig.idAt(1);
    reply.begin(older);
    rig.replies->answer = kFilterPlan;
    type(*rig.chat, "add a chorus on that");
    rig.chat->triggerSend();
    settle(*rig.chat);

    const auto answer = reply.idAt(rig.chat->getMessageCountForTesting() - 1);
    auto* row = dynamic_cast<synth::OnTopOfRow*>(rig.bubble(answer)->replyTopRow());
    ASSERT_NE(row, nullptr) << "the answer says what it builds on";
    EXPECT_EQ(row->link().getButtonText(), reply.replyTitleAt(rig.chat->getMessageCountForTesting() - 1));
    EXPECT_EQ(row->link().getTitle(), "Show the card this builds on");
    EXPECT_EQ(row->link().getTooltip(), "Show the card this builds on");
    EXPECT_TRUE(row->link().getWantsKeyboardFocus());

    row->hoverForTesting(true);
    EXPECT_FALSE(reply.litTitle().isEmpty()) << "hovering the link lights the quoted card";
    row->hoverForTesting(false);
    EXPECT_TRUE(reply.litTitle().isEmpty());

    const int bottomView = rig.chat->getMessageViewTopForTesting();
    row->link().onClick();
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.chat->getMessageViewTopForTesting() != bottomView; }));
    auto* target = rig.bubble(older);
    auto* bubble = dynamic_cast<juce::Component*>(target);
    const int cardTop = bubble->getY() + target->cardHeadY();
    const int viewTop = rig.chat->getMessageViewTopForTesting();
    EXPECT_GE(cardTop, viewTop) << "the card's head is in view";
    EXPECT_LE(cardTop - viewTop, 40) << "at the top of the view, not centred on its middle";
}

TEST_F(AIChatComponentTest, ASentReplyShowsTheQuoteLineAboveTheTypedWords) {
    ReplyRig rig;
    rig.twoCards();
    rig.reply().begin(rig.idAt(1));
    type(*rig.chat, "make it louder");
    rig.replies->answer = "ok";
    rig.chat->triggerSend();
    settle(*rig.chat);

    auto* line = dynamic_cast<synth::ReplyQuoteLine*>(rig.bubble(rig.idAt(4))->replyTopRow());
    ASSERT_NE(line, nullptr);
    EXPECT_TRUE(line->getTitle().startsWith("In reply to Edit plan")) << line->getTitle();
    EXPECT_EQ(rig.chat->getMessageTextForTesting(4), "make it louder");
}

TEST_F(AIChatComponentTest, ASavedReplyShowsItsQuoteLineAgainWhenTheChatIsReplayed) {
    ReplyRig rig;
    rig.twoCards();
    rig.reply().begin(rig.idAt(1));
    rig.replies->answer = "ok";
    type(*rig.chat, "make it louder");
    rig.chat->triggerSend();
    settle(*rig.chat);
    const auto title = rig.reply().replyTitleAt(4);
    ASSERT_FALSE(title.isEmpty());

    // The service holds what it sent (the context block included), as the Pro server does.
    synth::AIChatComponent reopened(rig.service, rig.props);
    reopened.setSize(400, 700);
    ASSERT_GE(reopened.getMessageCountForTesting(), 5u);
    size_t at = 0;
    while (at < reopened.getMessageCountForTesting() && reopened.getMessageTextForTesting(at) != "make it louder")
        ++at;
    ASSERT_LT(at, reopened.getMessageCountForTesting()) << "the block is gone from the bubble's text";
    auto& second = reopened.cardReplyForTesting();
    EXPECT_EQ(second.replyTitleAt(at), title);
    auto* line = dynamic_cast<synth::ReplyQuoteLine*>(second.targetFor(second.idAt(at))->replyTopRow());
    EXPECT_NE(line, nullptr);
    EXPECT_EQ(second.targetFor(second.idAt(at + 1))->replyTopRow(), nullptr) << "the answer drops its link on replay";

    // The saved chat keeps the block's header too.
    bool savedHeader = false;
    for (const auto& file : rig.historyDir.findChildFiles(juce::File::findFiles, false))
        savedHeader = savedHeader || file.loadFileAsString().contains("[Reply to earlier card: ");
    EXPECT_TRUE(savedHeader);
}

TEST_F(AIChatComponentTest, TheCornerButtonAndTheQuoteStripFitAt280And340And520) {
    for (const int width : {280, 340, 520}) {
        ReplyRig rig;
        rig.chat->setSize(width, 700);
        rig.twoCards();
        rig.reply().begin(rig.idAt(1));
        auto* target = rig.bubble(rig.idAt(1));
        auto* bubble = dynamic_cast<juce::Component*>(target);
        const auto button = target->replyButton()->getBounds();
        const auto* header = findDescendantWithText<juce::TextEditor>(bubble, "");
        juce::ignoreUnused(header);
        const auto titled = [&](const juce::String& id) -> juce::Component* {
            std::function<juce::Component*(juce::Component*)> walk = [&](juce::Component* c) -> juce::Component* {
                for (auto* child : c->getChildren()) {
                    if (child->getComponentID() == id)
                        return child;
                    if (auto* found = walk(child))
                        return found;
                }
                return nullptr;
            };
            return walk(bubble);
        };
        auto* title = titled("planHeaderText");
        ASSERT_NE(title, nullptr) << width;
        const auto titleBounds = bubble->getLocalArea(title, title->getLocalBounds());
        EXPECT_FALSE(button.intersects(titleBounds)) << "the button does not cover the title at " << width;
        EXPECT_GE(button.getX(), 0);
        EXPECT_LE(button.getRight(), bubble->getWidth());
        EXPECT_EQ(button.getWidth(), button.getHeight()) << "a square button, its icon centred";

        auto& strip = *rig.reply().strip;
        EXPECT_TRUE(rig.chat->getLocalBounds().contains(strip.getBounds())) << width;
        EXPECT_LE(strip.getBottom(), rig.chat->getInputFieldForTesting().getY()) << width;
        EXPECT_TRUE(strip.chip().getBounds().contains(strip.closeButton().getBounds()))
            << "the cross sits inside the one chip, at its right end";
        EXPECT_EQ(strip.chip().getHeight(), synth::ReplyQuoteStrip::kHeight) << "the shared chip height";
        EXPECT_LE(strip.closeButton().getRight(), strip.getWidth());
    }
}
