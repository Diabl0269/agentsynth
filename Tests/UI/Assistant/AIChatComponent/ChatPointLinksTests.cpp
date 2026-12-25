// ChatPointLinksTests.cpp
// The numbers of points in Synthy's replies are links while the points' outlines are up: which digits and "Point 2"
// words link, which look like something else ("Filter 1", "bars 1-48", "1/4", "1.5", "50%"), and that a number with no
// point behind it links nothing. The names in the same text keep linking.

#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include <gtest/gtest.h>

namespace {

namespace nl = synth::namelinks;
using nl::PartKind;
using nl::PartRef;

struct PointHooks {
    explicit PointHooks(std::vector<int> live, std::vector<PartRef> parts = {})
        : points(std::move(live))
        , named(std::move(parts)) {
        nl::Hooks h;
        h.parts = [this] { return named; };
        h.points = [this] { return points; };
        nl::setHooks(std::move(h));
    }
    ~PointHooks() { nl::setHooks({}); }
    std::vector<int> points;
    std::vector<PartRef> named;
};

juce::StringArray texts(const juce::String& text) {
    juce::StringArray out;
    for (const auto& link : nl::linksIn(text))
        out.add(text.substring(link.range.getStart(), link.range.getEnd()));
    return out;
}

} // namespace

TEST(ChatPointLinks, ADigitOfALivePointIsALinkWhereverItStandsAlone) {
    PointHooks hooks({1, 2, 3});
    EXPECT_EQ(texts("In 1 the Reverb is muddy and in 2 the bass is thin."), juce::StringArray({"1", "2"}));
    EXPECT_EQ(texts("It is 1."), juce::StringArray({"1"})) << "a number at a sentence end links";
    EXPECT_EQ(texts("Both (2) and (3) matter"), juce::StringArray({"2", "3"}));
    EXPECT_EQ(texts("1, 2 and 3"), juce::StringArray({"1", "2", "3"}));
    const auto links = nl::linksIn("see 3");
    ASSERT_EQ(links.size(), 1u);
    EXPECT_EQ(links[0].part.kind, PartKind::point);
    EXPECT_EQ(links[0].part.id, "3");
    EXPECT_EQ(links[0].part.name, "Point 3");
}

TEST(ChatPointLinks, ADigitThatIsPartOfSomethingElseIsNoLink) {
    PointHooks hooks({1, 2, 3});
    EXPECT_TRUE(texts("bars 1-48").isEmpty()) << "a range";
    EXPECT_TRUE(texts("a 1/4 note").isEmpty()) << "a fraction";
    EXPECT_TRUE(texts("1.5 seconds").isEmpty()) << "a decimal";
    EXPECT_TRUE(texts("at 2.5 dB").isEmpty());
    EXPECT_TRUE(texts("mix 1% wet").isEmpty()) << "a percent";
    EXPECT_TRUE(texts("at 3:30").isEmpty()) << "a time";
    EXPECT_TRUE(texts("LFO1 and v2 and a3").isEmpty()) << "a letter touching the digit";
    EXPECT_TRUE(texts("12 and 21 and 100").isEmpty()) << "a digit touching a digit";
    EXPECT_TRUE(texts("track-1").isEmpty());
}

TEST(ChatPointLinks, ADigitAfterAPartsNameIsThePartsOwnNumber) {
    {
        PointHooks hooks({1, 2}, {{PartKind::card, "7", "Filter 1"}});
        const auto links = nl::linksIn("Filter 1 is too bright");
        ASSERT_EQ(links.size(), 1u);
        EXPECT_EQ(links[0].part.kind, PartKind::card) << "the card's name, not point 1";
    }
    {
        PointHooks hooks({1, 2}, {{PartKind::card, "7", "Filter"}});
        const auto links = nl::linksIn("Filter 1 is too bright");
        ASSERT_EQ(links.size(), 1u) << "the digit right after a name reads as its number";
        EXPECT_EQ(links[0].part.kind, PartKind::card);
    }
}

TEST(ChatPointLinks, PointOrBoxBeforeTheNumberMakesOneLinkOfBoth) {
    PointHooks hooks({1, 2, 3});
    EXPECT_EQ(texts("Look at Point 3 first"), juce::StringArray({"Point 3"}));
    EXPECT_EQ(texts("see point 2."), juce::StringArray({"point 2"}));
    EXPECT_EQ(texts("the box 1 area"), juce::StringArray({"box 1"}));
    EXPECT_TRUE(texts("Pointless 1").size() == 1 && texts("Pointless 1")[0] == "1")
        << "only the whole word before it joins";
}

TEST(ChatPointLinks, ANumberWithNoPointBehindItLinksNothing) {
    {
        PointHooks hooks({1});
        EXPECT_EQ(texts("1 and 2 and 3 and 4"), juce::StringArray({"1"})) << "2 does not exist, 4 never does";
        EXPECT_TRUE(texts("Point 2 is fine").isEmpty());
    }
    {
        PointHooks hooks({});
        EXPECT_TRUE(texts("1 and 2").isEmpty()) << "no outlines up: nothing links";
    }
    EXPECT_TRUE(nl::linksIn("1 and 2").empty()) << "no hooks at all: nothing links";
}

TEST(ChatPointLinks, NamesInTheSameTextKeepLinkingNextToNumbers) {
    PointHooks hooks({1}, {{PartKind::card, "7", "Reverb"}});
    const auto links = nl::linksIn("In 1 the Reverb is wet");
    ASSERT_EQ(links.size(), 2u);
    EXPECT_EQ(links[0].part.kind, PartKind::point) << "kept in text order";
    EXPECT_EQ(links[1].part.kind, PartKind::card);
}
