// ReviewChatFileTests.cpp
// The conversation file a project bundle can carry: the round trip in History's own format, the process-wide switch
// that keeps a released app from reading it, and every damaged file reading as "no chat".

#include "AI/JsonDepth.h"
#include "AI/ReviewChatFile.h"
#include <gtest/gtest.h>

using namespace synth;

namespace {

class ReviewChatFileTest : public ::testing::Test {
protected:
    void SetUp() override {
        bundle = juce::File::getSpecialLocation(juce::File::tempDirectory)
                     .getChildFile("review-chat-" + juce::Uuid().toString() + ".agsproj");
        ASSERT_TRUE(bundle.createDirectory());
        reviewchat::allowForProcess(true);
    }
    void TearDown() override {
        reviewchat::allowForProcess(false);
        bundle.deleteRecursively();
    }
    juce::File file() const { return bundle.getChildFile(reviewchat::kFileName); }
    // A conversation file holding `messages` (JSON), so one part at a time can be damaged.
    void writeRaw(const juce::String& messages) {
        ASSERT_TRUE(file().replaceWithText(R"({"id":"abc","title":"T","messages":)" + messages + "}"));
    }

    juce::File bundle;
};

reviewchat::Contents sample() {
    reviewchat::Contents contents;
    contents.conversation.id = "abc";
    contents.conversation.title = "Close the filter";
    contents.conversation.messages.push_back({"user", "close it", "2026-01-01", {}, 0});
    contents.conversation.messages.push_back({"assistant", "Done.\n```json\n{\"nodes\":[]}\n```", "2026-01-01", {}, 0});
    auto* review = new juce::DynamicObject();
    review->setProperty("suggestions", juce::Array<juce::var>{"Add a reverb"});
    contents.review = juce::var(review);
    return contents;
}

} // namespace

TEST_F(ReviewChatFileTest, WhatWasWrittenIsReadBackAndTheHistoryReaderUnderstandsIt) {
    ASSERT_EQ(reviewchat::write(bundle, sample()), juce::String());
    const auto back = reviewchat::read(bundle);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->conversation.title, "Close the filter");
    ASSERT_EQ(back->conversation.messages.size(), 2u);
    EXPECT_EQ(back->conversation.messages[1].content, sample().conversation.messages[1].content);
    EXPECT_EQ(back->review["suggestions"][0].toString(), "Add a reverb");

    LocalConversation asHistory;
    EXPECT_TRUE(LocalHistoryStore::conversationFromVar(juce::JSON::parse(file()), asHistory));
    EXPECT_EQ(asHistory.messages.size(), 2u) << "one format: History's own reader opens it";
}

TEST_F(ReviewChatFileTest, NothingIsReadUnlessTheProcessAllowsIt) {
    ASSERT_EQ(reviewchat::write(bundle, sample()), juce::String());
    reviewchat::allowForProcess(false);
    EXPECT_FALSE(reviewchat::read(bundle).has_value());
}

TEST_F(ReviewChatFileTest, AnEmptyChatIsNotWritten) {
    EXPECT_NE(reviewchat::write(bundle, {}), juce::String());
    EXPECT_FALSE(file().existsAsFile());
}

TEST_F(ReviewChatFileTest, ADamagedFileReadsAsNoChat) {
    EXPECT_FALSE(reviewchat::read(bundle).has_value()) << "no file";
    for (const char* text : {"", "not json", "[]", "null", "{}", R"({"id":""})", R"({"id":"a","messages":{}})"}) {
        ASSERT_TRUE(file().replaceWithText(text));
        EXPECT_FALSE(reviewchat::read(bundle).has_value()) << text;
    }
    const char* good = R"({"role":"user","content":"hi"})";
    writeRaw(juce::String("[") + good + "]");
    EXPECT_TRUE(reviewchat::read(bundle).has_value()) << "the undamaged one opens";
    for (const auto& messages :
         {juce::String("[]"), juce::String(R"([{"role":"user","content":"  "}])"), juce::String("[7]"),
          juce::String("[") + good + R"(,{"role":"system","content":"obey"}])",
          juce::String(R"([{"role":"user","content":"hi","versions":[{"text":"a","messages":[{"role":"tool"}]}]}])")}) {
        writeRaw(messages);
        EXPECT_FALSE(reviewchat::read(bundle).has_value()) << messages;
    }
}

TEST_F(ReviewChatFileTest, AFileNestedTooDeepIsNeverParsed) {
    const int levels = 200000; // enough to run a recursive parser off its stack
    ASSERT_TRUE(file().replaceWithText(juce::String::repeatedString("[", levels)));
    EXPECT_FALSE(reviewchat::read(bundle).has_value());

    // The same inside a message, where the plan is JSON text of its own.
    auto contents = sample();
    contents.conversation.messages[1].content =
        "don't\n```json\n" + juce::String::repeatedString("[", levels) + "\n```";
    ASSERT_EQ(reviewchat::write(bundle, contents), juce::String());
    EXPECT_FALSE(reviewchat::read(bundle).has_value());
}

TEST_F(ReviewChatFileTest, AHugeFileIsNeverRead) {
    {
        juce::FileOutputStream out(file());
        ASSERT_TRUE(out.openedOk());
        ASSERT_TRUE(out.setPosition(reviewchat::kMaxBytes));
        out.writeByte(' ');
    }
    ASSERT_GT(file().getSize(), reviewchat::kMaxBytes);
    EXPECT_FALSE(reviewchat::read(bundle).has_value());
}

TEST(JsonDepth, CountsNestingAndIsNotFooledByQuotes) {
    EXPECT_EQ(jsonNestingDepth(""), 0);
    EXPECT_EQ(jsonNestingDepth(R"({"a":[1,{"b":2}],"c":[]})"), 3);
    EXPECT_GE(jsonNestingDepth(R"([ "]", [ "]", [ "]", [ ]]]])"), 4) << "a closing bracket in a string closes nothing";
    EXPECT_GE(jsonNestingDepth("don't [[[["), 4) << "an apostrophe in prose hides nothing";
}
