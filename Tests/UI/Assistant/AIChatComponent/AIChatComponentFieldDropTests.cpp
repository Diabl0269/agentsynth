// AIChatComponentFieldDropTests.cpp
// What the request field takes dropped on it: audio files from Finder and sounds from the browser (a sample chip each,
// with what the sound index knows), an earlier AI card dragged by its card (the card quote), and the accent outline
// that lights while a drag it takes is over it and only then.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/AiCardDragSource.h"
#include "UI/Assistant/AIChatComponent/ChatFieldDrop.h"
#include "UI/Layout/PointerState.h"
#include "UI/Library/SoundBrowser/SoundDragPayload.h"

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
    EXPECT_EQ(rig.chat->lastDrop(), "files: /music/kick_09.wav|/music/pad.flac");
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
    EXPECT_TRUE(rig.chat->isInterestedInDragSource(rig.detailsOf(sound, rig.overField())));
    EXPECT_FALSE(rig.chat->isInterestedInDragSource(rig.detailsOf(sound, rig.awayFromField())));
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
    EXPECT_FALSE(rig.chat->isInterestedInDragSource(rig.detailsOf(card, rig.awayFromField()))) << "off the field";
    EXPECT_FALSE(
        rig.chat->isInterestedInDragSource(rig.detailsOf(ChatFieldDrop::cardDescription(987654), rig.overField())))
        << "a message that is no card";
    ASSERT_TRUE(rig.chat->isInterestedInDragSource(rig.detailsOf(card, rig.overField())));
    rig.chat->itemDropped(rig.detailsOf(card, rig.overField()));
    EXPECT_EQ(reply.quoted(), id);
    EXPECT_FALSE(reply.quoteText().isEmpty());
    EXPECT_EQ(rig.chat->lastDrop(), "card: " + juce::String(id));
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
