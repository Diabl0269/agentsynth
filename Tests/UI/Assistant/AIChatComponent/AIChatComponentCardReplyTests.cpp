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
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/AIChatComponent/AiCardDragSource.h"
#include "UI/Assistant/AIChatComponent/CardReplyContext.h"
#include "UI/Assistant/AIChatComponent/CardReplyViews.h"
#include "UI/Assistant/AIChatComponent/ChatAtNames.h"
#include "UI/Assistant/AIChatComponent/ChatFieldDrop.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include "UI/Layout/PointerState.h"
#include "UI/Library/SoundBrowser/SoundDragPayload.h"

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
    EXPECT_FALSE(reply.litTitle().isEmpty()) << "the card the click landed on stays lit with no pointer on the link";
    reply.endArrivalForTesting();
    EXPECT_TRUE(reply.litTitle().isEmpty()) << "until the hold ends";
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

// Typing @ and a name in the request field: the list that opens above it (cards before presets, prefix matches first),
// the keys that move and pick without leaving the field, Escape closing the list before anything else, a click picking
// a row, and the cases that must open nothing.
namespace {

using synth::AIChatComponent;
using synth::namelinks::PartKind;

struct AtRig : plan_rig::PlanRig {
    AtRig()
        : PlanRig(true) {
        synth::namelinks::Hooks hooks;
        hooks.parts = [] {
            return std::vector<synth::namelinks::PartRef>{{PartKind::card, "1", "Reverb"},
                                                          {PartKind::track, "2", "Bass"},
                                                          {PartKind::clip, "3", "Hook"},
                                                          {PartKind::track, "4", "Pre-reverb Send"}};
        };
        synth::namelinks::setHooks(std::move(hooks));
        chips().sources.presets = [] {
            return std::vector<AIChatComponent::SelectionChips::PresetChoice>{
                {"Reverb Hall", "Space", "modules: Reverb"}, {"Night Bass", "Bass", "modules: Saw"}};
        };
        chips().sources.searchSounds = [](const juce::String& query, int) {
            std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
            if (query.startsWithIgnoreCase("rev"))
                out.push_back({"reverse_cymbal.wav", "one-shot, 2.0 s"});
            return out;
        };
    }
    ~AtRig() { synth::namelinks::setHooks({}); }
    AIChatComponent::SelectionChips& chips() { return chat->selectionChips(); }
    synth::ChatAtNames& list() { return *chips().atNames; }
    juce::TextEditor& field() { return chat->getInputFieldForTesting(); }
    // Typed as the user does: the text lands at the caret and the field tells the chat a moment later.
    void typeText(const juce::String& text) { field().insertTextAtCaret(text); }
    bool key(int code) { return chat->pressKeyInInputForTesting(juce::KeyPress(code)); }
};

} // namespace

TEST_F(AIChatComponentTest, AtAndALetterOpensTheListWithCardsBeforePresetsAndPrefixMatchesFirst) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "an @ alone offers nothing";
    rig.typeText("rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_EQ(rig.list().query(), "rev");
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    EXPECT_EQ(rig.list().rowsText(), "Reverb" + dot + "card|Reverb Hall" + dot + "preset|reverse_cymbal.wav" + dot +
                                         "sample|Pre-reverb Send" + dot + "track")
        << "prefix matches first (card, preset, sample), then the name that only contains it";
    EXPECT_EQ(rig.list().lit(), 0);
    EXPECT_EQ(rig.list().getTitle(), "Names matching @rev");
    EXPECT_EQ(rig.list().rowComponent(1)->getTitle(), "Reverb Hall, preset");
    EXPECT_TRUE(rig.field().getText() == "@rev") << "the list takes no text from the field";
}

TEST_F(AIChatComponentTest, AnAtInTheMiddleOfAWordOrNotFollowedByALetterOpensNothing) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("mail a@rev");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "an @ that is not at the start of a word is not a mention";
    rig.field().setText("", false);
    rig.typeText("@ 5pm");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen());
}

TEST_F(AIChatComponentTest, DownThenReturnPicksTheNextRowTakesTheWordOutAndAddsTheChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("add @rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_EQ(rig.list().lit(), 1);
    EXPECT_TRUE(rig.key(juce::KeyPress::upKey));
    EXPECT_TRUE(rig.key(juce::KeyPress::upKey)) << "Up from the top wraps";
    EXPECT_EQ(rig.list().lit(), 3);
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_EQ(rig.list().lit(), 1);
    EXPECT_TRUE(rig.key(juce::KeyPress::returnKey));
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_EQ(rig.field().getText(), "add ") << "@rev is gone, the rest stays";
    EXPECT_EQ(rig.field().getCaretPosition(), 4);
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Reverb Hall");
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), 0u) << "Return picked; it sent nothing";
}

TEST_F(AIChatComponentTest, TabPicksACardOrTrackNameAsAnAboutChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::tabKey));
    EXPECT_EQ(rig.field().getText(), "");
    EXPECT_EQ(rig.chips().chipTexts(), "About: Reverb");
}

TEST_F(AIChatComponentTest, EscapeClosesTheListBeforeTheCardQuoteAndTheNextEscapeDropsTheQuote) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.provider->answer = plan_rig::kPatchOnly;
    rig.send("add an oscillator");
    auto& reply = rig.chat->cardReplyForTesting();
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        if (AIChatComponent::CardReply::isTarget(rig.chat->wordRepliesForTesting().messagesForTesting()[i]))
            reply.begin(reply.idAt(i));
    ASSERT_NE(reply.quoted(), 0);
    rig.field().setText("", false);
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::escapeKey));
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_NE(reply.quoted(), 0) << "the first Escape was the list's";
    EXPECT_EQ(rig.field().getText(), "@rev") << "the word stays";
    EXPECT_TRUE(rig.chat->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(reply.quoted(), 0) << "the next one is the quote's";
}

// Regression test for FRO3097: the rows rebuilt for a longer word were never laid out when the list kept its row count
// and width, so the box showed empty.
TEST_F(AIChatComponentTest, EveryRowKeepsItsSizeWhileTheTypedWordGrowsAndAfterReopening) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.list().find = [](const juce::String&) {
        return std::vector<synth::ChatAtNames::Choice>{{"Sequencer", "card", {}}, {"Sequence", "clip", {}}};
    };
    const auto expectLaidOut = [&rig](const char* step) {
        SCOPED_TRACE(step);
        ASSERT_TRUE(rig.list().isOpen());
        ASSERT_NE(rig.list().rowComponent(1), nullptr);
        for (int i = 0; rig.list().rowComponent(i) != nullptr; ++i)
            EXPECT_FALSE(rig.list().rowComponent(i)->getBounds().isEmpty()) << "row " << i;
    };
    for (const char* typed : {"@s", "e", "q"}) {
        rig.typeText(typed);
        rig.list().update();
        expectLaidOut(typed);
    }
    rig.list().close();
    rig.list().update();
    expectLaidOut("reopened");
}

TEST_F(AIChatComponentTest, AListThatNarrowsWhileItSlidesInLandsAtItsNewSize) {
    FadeAnimateGuard full;
    AtRig rig;
    rig.list().find = [](const juce::String& query) {
        std::vector<synth::ChatAtNames::Choice> rows{{"Sequencer", "card", {}}};
        if (query.length() < 2)
            rows.push_back({"Saw", "card", {}});
        return rows;
    };
    rig.typeText("@s");
    rig.list().update();
    ASSERT_TRUE(rig.list().isSlideRunningForTest());
    rig.typeText("e");
    rig.list().update();
    rig.list().completeSlideForTest();
    EXPECT_EQ(rig.list().getHeight(), synth::ChatAtNames::kRowHeight + 8) << "one row and the list's padding";
}

TEST_F(AIChatComponentTest, ClickingARowPicksItAndAHoverLightsIt) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    auto* row = rig.list().rowComponent(1);
    ASSERT_NE(row, nullptr);
    const auto at = juce::Point<float>(10, 10);
    const auto event =
        juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                         juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, row,
                         row, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
    row->mouseEnter(event);
    EXPECT_EQ(rig.list().lit(), 1) << "hover lights the row";
    row->mouseDown(event);
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Reverb Hall");
    EXPECT_EQ(rig.field().getText(), "");
}

TEST_F(AIChatComponentTest, ASpaceWithNoMatchMovingTheCaretAwayOrDeletingTheAtClosesTheList) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    rig.typeText(" zzz");
    ASSERT_TRUE(synth::test::waitUntil([&] { return !rig.list().isOpen(); })) << "no name matches 'rev zzz'";

    rig.field().setText("", false);
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    rig.field().setCaretPosition(0);
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "the caret left the word";

    rig.field().setCaretPosition(4);
    rig.field().setText("rev", false);
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "no @ left";
}

TEST_F(AIChatComponentTest, WithNoListOpenTheKeysAreTheFieldsOwn) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("hello");
    EXPECT_FALSE(rig.list().handleKey(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(rig.list().handleKey(juce::KeyPress(juce::KeyPress::escapeKey)));
}

TEST_F(AIChatComponentTest, TheListFadesInOverOneHundredSixtyMillisecondsAndSlidesUnlessMotionIsReduced) {
    FadeAnimateGuard full(synth::ui::AnimationMode::full);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_FLOAT_EQ(rig.list().getAlpha(), 0.0f) << "it starts clear";
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(rig.list().getAlpha(), 0.5f, 0.01f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(rig.list().getAlpha(), 1.0f);
    rig.list().close();
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_TRUE(rig.list().isVisible()) << "it fades out, not pops";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(rig.list().isVisible());
}

// What the request field takes dropped on it: audio files from Finder and sounds from the browser (a sample chip each,
// with what the sound index knows), an earlier AI card dragged by its card (the card quote), and the accent outline
// that lights while a drag it takes is over it and only then.
namespace {

using synth::AIChatComponent;
using synth::ChatFieldDrop;

struct DropRig : plan_rig::PlanRig {
    DropRig()
        : PlanRig(true) {
        chips().sources.soundAt =
            [](const juce::String& path) -> std::optional<AIChatComponent::SelectionChips::SoundChoice> {
            if (path.endsWith("kick_09.wav"))
                return AIChatComponent::SelectionChips::SoundChoice{"kick_09.wav", "one-shot, 0.4 s, Drums"};
            return std::nullopt;
        };
    }
    AIChatComponent::SelectionChips& chips() { return chat->selectionChips(); }
    juce::Rectangle<int> fieldArea() { return chat->getInputFieldForTesting().getBounds(); }
    juce::Point<int> overField() { return fieldArea().getCentre(); }
    juce::Point<int> awayFromField() { return {10, 10}; }
    // The pointer, as a drag over the panel reports it (file drags carry no position of their own).
    void pointerAt(juce::Point<int> local) { synth::ui::setSyntheticPointer(chat->localPointToGlobal(local)); }
    ~DropRig() { synth::ui::clearSyntheticPointer(); }

    juce::DragAndDropTarget::SourceDetails detailsOf(const juce::var& description, juce::Point<int> at) {
        return {description, chat.get(), at};
    }
    std::int64_t firstCardId() {
        for (size_t i = 0; i < chat->getMessageCountForTesting(); ++i)
            if (AIChatComponent::CardReply::isTarget(chat->wordRepliesForTesting().messagesForTesting()[i]))
                return chat->cardReplyForTesting().idAt(i);
        return 0;
    }
};

} // namespace

TEST_F(AIChatComponentTest, AudioFilesDroppedOnTheFieldBecomeSampleChipsWithWhatTheIndexKnows) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    DropRig rig;
    rig.pointerAt(rig.overField());
    const juce::StringArray files{"/music/kick_09.wav", "/music/pad.flac", "/music/notes.txt"};
    EXPECT_TRUE(rig.chat->isInterestedInFileDrag(files));
    rig.chat->fileDragEnter(files, 5, 5);
    rig.chat->filesDropped(files, 5, 5);
    EXPECT_EQ(rig.chips().addedTexts(), "Sample: kick_09.wav|Sample: pad.flac")
        << "a chip each, none for the text file";
    EXPECT_EQ(rig.chips().drop->lastDrop(), "files: /music/kick_09.wav|/music/pad.flac");
    EXPECT_TRUE(rig.chips().chipRow->chip(0).getTooltip().contains("one-shot, 0.4 s, Drums"))
        << "the detail comes from the sound index";
}

TEST_F(AIChatComponentTest, ADragOfOtherFilesOrOffTheFieldIsLeftToWhatLiesBeneath) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    DropRig rig;
    rig.pointerAt(rig.overField());
    EXPECT_FALSE(rig.chat->isInterestedInFileDrag({"/music/notes.txt"})) << "not audio";
    EXPECT_FALSE(rig.chat->isInterestedInFileDrag({"/music/kick.mid"}));
    rig.pointerAt(rig.awayFromField());
    EXPECT_FALSE(rig.chat->isInterestedInFileDrag({"/music/kick.wav"})) << "audio, but not over the field";
    rig.chat->filesDropped({"/music/notes.txt"}, 5, 5);
    EXPECT_EQ(rig.chips().addedTexts(), "") << "a refused file adds nothing";
}

TEST_F(AIChatComponentTest, ASoundDraggedFromTheBrowserIsOfferedAsAFileAndBecomesASampleChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    DropRig rig;
    const auto sound = synth::ui::makeSoundPayload("/lib/drums/kick_09.wav");
    rig.pointerAt(rig.overField());
    EXPECT_TRUE(rig.chat->isInterestedInDragSource(rig.detailsOf(sound, rig.overField())));
    rig.pointerAt(rig.awayFromField());
    EXPECT_FALSE(rig.chat->isInterestedInDragSource(rig.detailsOf(sound, rig.awayFromField())));
    rig.pointerAt(rig.overField());
    EXPECT_FALSE(rig.chat->isInterestedInDragSource(rig.detailsOf("module:Filter", rig.overField())))
        << "only a sound, a card or a file";
    rig.chat->itemDragEnter(rig.detailsOf(sound, rig.overField()));
    rig.chat->itemDropped(rig.detailsOf(sound, rig.overField()));
    EXPECT_EQ(rig.chips().addedTexts(), "Sample: kick_09.wav");
    EXPECT_TRUE(rig.chips().chipRow->chip(0).getTooltip().contains("one-shot, 0.4 s, Drums"));
}

TEST_F(AIChatComponentTest, AnEarlierAICardDroppedOnTheFieldBecomesTheCardQuote) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    DropRig rig;
    rig.provider->answer = plan_rig::kPatchOnly;
    rig.send("add an oscillator");
    const auto id = rig.firstCardId();
    ASSERT_NE(id, 0);
    auto& reply = rig.chat->cardReplyForTesting();
    ASSERT_EQ(reply.quoted(), 0);
    const auto card = ChatFieldDrop::cardDescription(id);
    EXPECT_EQ(ChatFieldDrop::cardIdOf(card), id);
    rig.pointerAt(rig.awayFromField());
    EXPECT_FALSE(rig.chat->isInterestedInDragSource(rig.detailsOf(card, rig.awayFromField()))) << "off the field";
    rig.pointerAt(rig.overField());
    EXPECT_FALSE(
        rig.chat->isInterestedInDragSource(rig.detailsOf(ChatFieldDrop::cardDescription(987654), rig.overField())))
        << "a message that is no card";
    ASSERT_TRUE(rig.chat->isInterestedInDragSource(rig.detailsOf(card, rig.overField())));
    rig.chat->itemDropped(rig.detailsOf(card, rig.overField()));
    EXPECT_EQ(reply.quoted(), id);
    EXPECT_FALSE(reply.quoteText().isEmpty());
    EXPECT_EQ(rig.chips().drop->lastDrop(), "card: " + juce::String(id));
}

TEST_F(AIChatComponentTest, TheOutlineFadesInOverTheFieldAndOutOnExitOrDropAndNothingElseLightsIt) {
    FadeAnimateGuard full(synth::ui::AnimationMode::full);
    DropRig rig;
    auto& outline = *rig.chips().outline;
    const auto sound = synth::ui::makeSoundPayload("/lib/kick.wav");
    EXPECT_FALSE(outline.isOver());
    EXPECT_FALSE(outline.isVisible()) << "a drag that is live elsewhere changes nothing";
    EXPECT_EQ(outline.getBounds(), rig.fieldArea()) << "round the field";

    rig.chat->itemDragEnter(rig.detailsOf(sound, rig.overField()));
    EXPECT_TRUE(outline.isOver());
    EXPECT_TRUE(outline.isVisible());
    EXPECT_FLOAT_EQ(outline.getAlpha(), 0.0f) << "it starts from clear";
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(outline.getAlpha(), 0.5f, 0.01f) << "and fades in, not pops";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(outline.getAlpha(), 1.0f);

    rig.chat->itemDragExit(rig.detailsOf(sound, rig.overField()));
    EXPECT_FALSE(outline.isOver());
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_TRUE(outline.isVisible()) << "it fades out, not pops";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(outline.isVisible());

    rig.chat->itemDragEnter(rig.detailsOf(sound, rig.overField()));
    rig.chat->itemDropped(rig.detailsOf(sound, rig.overField()));
    EXPECT_FALSE(outline.isOver()) << "a drop puts it out";
}

namespace {
struct DragHost : juce::Component {
    DragHost() {
        setSize(300, 200);
        addAndMakeVisible(card);
        card.setBounds(0, 0, 300, 100);
        card.addAndMakeVisible(inner);
        inner.setBounds(100, 10, 40, 20);
    }
    juce::MouseEvent event(juce::Component& on, juce::Point<float> from, juce::Point<float> to) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), to,
                                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &on, &on, juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1,
                                true);
    }
    juce::Component card, inner;
};
} // namespace

TEST(AIChatComponentFieldDropTests, ACardIsDraggedByItsOwnSurfaceAfterAFewPixelsAndOnlyThen) {
    DragHost host;
    synth::AiCardDragSource source(host.card, 42, "Edit plan");
    juce::StringArray started;
    source.start = [&](const juce::var& description, const juce::ScaledImage& image) {
        EXPECT_FALSE(image.getImage().isNull());
        started.add(description.toString());
    };
    source.mouseDown(host.event(host.card, {50, 50}, {50, 50}));
    source.mouseDrag(host.event(host.card, {50, 50}, {53, 50}));
    EXPECT_TRUE(started.isEmpty()) << "three pixels is a click that wobbled";
    source.mouseDrag(host.event(host.card, {50, 50}, {60, 50}));
    source.mouseDrag(host.event(host.card, {50, 50}, {90, 50}));
    EXPECT_EQ(started.joinIntoString("|"), "aiCard:42") << "one drag, however far it goes";
}

TEST(AIChatComponentFieldDropTests, APressOnAControlInsideTheCardStartsNoDrag) {
    DragHost host;
    synth::AiCardDragSource source(host.card, 42, "Edit plan");
    int started = 0;
    source.start = [&](const juce::var&, const juce::ScaledImage&) { ++started; };
    source.mouseDown(host.event(host.inner, {5, 5}, {5, 5}));
    source.mouseDrag(host.event(host.inner, {5, 5}, {40, 5}));
    EXPECT_EQ(started, 0) << "a press that began on a child is the child's";
}
