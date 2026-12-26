// MainComponentReviewChatTests.cpp
// Opening a project bundle that carries a chat: the AI panel is there at once on that conversation, through the
// command-line path that both a launch and an open sent to a running app take; without the file, with a damaged one or
// with reading switched off the project opens as any other; ordinary saves never add the file.

#include "../../TestWait.h"
#include "AI/ReviewChatFile.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentReviewChat.h"
#include "MainComponentTestFixture.h"

namespace {

constexpr const char* kSongPlan = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro"]}],"lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"t"})";
constexpr const char* kSongEnvelope = R"({"mode":"merge","nodes":[],"connections":[],
    "timelineOps":[{"op":"addInstrumentTrack","name":"Song Lead","instrument":"Oscillator"}]})";
constexpr const char* kEditPlan = R"({"mode":"merge","nodes":[],"connections":[],
    "timelineOps":[{"op":"addInstrumentTrack","name":"Plan Bass","instrument":"Oscillator"}]})";

juce::Button* buttonTitled(juce::Component& root, const juce::String& title) {
    for (auto* child : root.getChildren()) {
        if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->isVisible() && b->getTitle() == title)
            return b;
        if (auto* found = buttonTitled(*child, title))
            return found;
    }
    return nullptr;
}

bool hasTrack(MainComponent& mc, const juce::String& name) {
    for (const auto& track : mc.getTimelineDoc().getTracks())
        if (track.name == name)
            return true;
    return false;
}

// What the app logs while alive, so a card that comes back without its Undo says why.
struct LogLines : juce::Logger {
    LogLines() { juce::Logger::setCurrentLogger(this); }
    ~LogLines() override { juce::Logger::setCurrentLogger(previous); }
    void logMessage(const juce::String& message) override {
        const juce::ScopedLock lock(guard);
        lines << message << "\n";
    }
    juce::Logger* const previous = juce::Logger::getCurrentLogger();
    juce::CriticalSection guard;
    juce::String lines;
};

class ReviewChatOpenTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        synth::reviewchat::allowForProcess(true);
    }
    void TearDown() override {
        synth::reviewchat::allowForProcess(false);
        MainComponentTest::TearDown();
    }

    std::unique_ptr<MainComponent> makeApp() {
        auto mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getAiChatComponent().setLocalHistoryDirectoryForTesting(tempRoot.getChildFile("History"));
        return mc;
    }
    // A project whose chat has a question answered in words, an applied edit card and a built song card.
    juce::File saveReviewProject() {
        auto mc = makeApp();
        auto& chat = mc->getAiChatComponent();
        chat.getInputFieldForTesting().setText("what is in this song");
        chat.triggerSend();
        synth::test::waitUntil([&] { return chat.getMessageCountForTesting() == 2 && !chat.isWaiting(); });
        chat.showAssistantAnswerForTesting(kEditPlan);
        auto* apply = buttonTitled(chat, "Apply edit plan");
        EXPECT_NE(apply, nullptr);
        if (apply != nullptr)
            apply->onClick();
        EXPECT_TRUE(hasTrack(*mc, "Plan Bass"));
        EXPECT_TRUE(chat.showSongCardForTesting(kSongPlan, "built", 3, 3, {}, kSongEnvelope));
        const auto bundle = tempRoot.getChildFile("With Chat.agsproj");
        int messages = 0;
        EXPECT_EQ(MainComponentReviewChat::save(*mc, bundle, messages), juce::String());
        EXPECT_EQ(messages, 4);
        return bundle;
    }
    static void open(MainComponent& mc, const juce::File& bundle) {
        mc.openProjectFromCommandLine(bundle);
        const auto name = bundle.getFileNameWithoutExtension();
        synth::test::waitUntil(
            [&] { return mc.getCurrentPatchName() == name && !mc.getAiChatComponent().isProjectLoading(); });
        EXPECT_EQ(mc.getCurrentPatchName(), name);
    }
    static juce::File chatFile(const juce::File& bundle) { return bundle.getChildFile(synth::reviewchat::kFileName); }
    juce::StringArray history() const {
        juce::StringArray all;
        for (const auto& f : tempRoot.getChildFile("History").findChildFiles(juce::File::findFiles, true))
            all.add(f.getFileName() + "\n" + f.loadFileAsString());
        all.sort(false);
        return all;
    }
    static void expectUntouchedPanel(MainComponent& mc) {
        EXPECT_FALSE(mc.isAiPanelConfiguredVisible());
        EXPECT_EQ(mc.getAiChatComponent().getMessageCountForTesting(), 0u);
        EXPECT_EQ(mc.getAiChatComponent().getInputFocusRequestsForTesting(), 0);
    }
};

} // namespace

TEST_F(ReviewChatOpenTest, OpeningTheProjectShowsItsChatInAnOpenPanelWithTheCaretInTheField) {
    const auto bundle = saveReviewProject();
    const auto historyBefore = history();
    auto mc = makeApp();
    auto& chat = mc->getAiChatComponent();
    ASSERT_FALSE(mc->isAiPanelConfiguredVisible());
    LogLines log;
    open(*mc, bundle);

    EXPECT_TRUE(mc->isAiPanelConfiguredVisible());
    EXPECT_TRUE(chat.isVisible());
    EXPECT_FLOAT_EQ(mc->getPanelOpenProgressForTest(MainComponent::SlidingPanel::AiChat), 1.0f);
    EXPECT_FALSE(mc->isPanelSlideAnimatingForTest()) << "open at once, no slide";
    EXPECT_GT(chat.getWidth(), 0);
    EXPECT_GE(chat.getInputFocusRequestsForTesting(), 1);

    ASSERT_EQ(chat.getMessageCountForTesting(), 4u);
    EXPECT_EQ(chat.getMessageTextForTesting(0), "what is in this song");
    EXPECT_EQ(chat.getMessageTextForTesting(1), "Mock response.");
    EXPECT_TRUE(chat.hasEditPlanCardForTesting(2));
    EXPECT_NE(chat.getSongCardForTesting(3), nullptr);
    EXPECT_EQ(history(), historyBefore);

    // The card's own Undo takes its track out of the reopened project and leaves the song's.
    auto* undo = buttonTitled(chat, "Undo edit plan");
    ASSERT_NE(undo, nullptr) << "log: " << log.lines
                             << "\ncard on Apply again: " << (buttonTitled(chat, "Apply edit plan again") != nullptr)
                             << ", saved with a state: " << chatFile(bundle).loadFileAsString().contains("\"before\"");
    undo->onClick();
    EXPECT_FALSE(hasTrack(*mc, "Plan Bass"));
    EXPECT_TRUE(hasTrack(*mc, "Song Lead"));
}

TEST_F(ReviewChatOpenTest, TheOpenPanelIsNotRememberedAsThePersonsChoice) {
    const auto bundle = saveReviewProject();
    {
        auto mc = makeApp();
        open(*mc, bundle);
    }
    EXPECT_FALSE(makeApp()->isAiPanelConfiguredVisible());
}

TEST_F(ReviewChatOpenTest, OpenedTwiceItShowsOneCopyAndHistoryIsAsItWas) {
    const auto bundle = saveReviewProject();
    const auto historyBefore = history();
    auto mc = makeApp();
    open(*mc, bundle);
    ASSERT_TRUE(mc->openProjectForTest(bundle));
    EXPECT_EQ(mc->getAiChatComponent().getMessageCountForTesting(), 4u);
    EXPECT_EQ(history(), historyBefore);
}

TEST_F(ReviewChatOpenTest, WithReadingSwitchedOffTheFileIsIgnored) {
    const auto bundle = saveReviewProject();
    synth::reviewchat::allowForProcess(false); // what every release build is
    auto mc = makeApp();
    open(*mc, bundle);
    EXPECT_TRUE(hasTrack(*mc, "Plan Bass")) << "the project itself opens";
    expectUntouchedPanel(*mc);
}

TEST_F(ReviewChatOpenTest, ADamagedChatLeavesTheProjectOpeningNormally) {
    const auto bundle = saveReviewProject();
    for (const char* text : {"", "{", R"({"id":"x","messages":[]})", R"({"id":"x","messages":[{"role":"root"}]})"}) {
        ASSERT_TRUE(chatFile(bundle).replaceWithText(text));
        auto mc = makeApp();
        open(*mc, bundle);
        EXPECT_TRUE(hasTrack(*mc, "Plan Bass")) << text;
        expectUntouchedPanel(*mc);
    }
}

TEST_F(ReviewChatOpenTest, AProjectWithoutTheFileOpensAsBeforeAndKeepsTheOpenChat) {
    const auto plain = tempRoot.getChildFile("Plain.agsproj");
    ASSERT_TRUE(makeApp()->saveProjectForTest(plain));
    EXPECT_FALSE(chatFile(plain).existsAsFile()) << "an ordinary save adds no chat";
    auto fresh = makeApp();
    open(*fresh, plain);
    expectUntouchedPanel(*fresh);

    auto mc = makeApp();
    mc->getAiChatComponent().showAssistantAnswerForTesting("still here");
    open(*mc, plain);
    EXPECT_EQ(mc->getAiChatComponent().getMessageCountForTesting(), 1u);
}

TEST_F(ReviewChatOpenTest, SaveKeepsTheFileItFoundAndSaveAsLeavesItBehind) {
    const auto bundle = saveReviewProject();
    const auto text = chatFile(bundle).loadFileAsString();
    auto mc = makeApp();
    open(*mc, bundle);
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    EXPECT_EQ(chatFile(bundle).loadFileAsString(), text);
    const auto elsewhere = tempRoot.getChildFile("Elsewhere.agsproj");
    ASSERT_TRUE(mc->saveProjectForTest(elsewhere));
    EXPECT_FALSE(chatFile(elsewhere).existsAsFile());
}

TEST_F(ReviewChatOpenTest, AnEmptyChatSavesNothing) {
    auto mc = makeApp();
    const auto bundle = tempRoot.getChildFile("Empty.agsproj");
    int messages = 0;
    EXPECT_NE(MainComponentReviewChat::save(*mc, bundle, messages), juce::String());
    EXPECT_FALSE(bundle.exists());
}
