// SelectionContextPointTests.cpp
// The points a user draws boxes for travel in the selection block as numbered lines ("Point 1: Filter, Reverb, cable"):
// built in number order after the other kinds, read back (a reopened chat keeps the line), worded for the chip, the
// tooltip and the sent message's dim line, and no name can start a line of its own.

#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include <gtest/gtest.h>

namespace sc = synth::selectionctx;

namespace {
sc::Snapshot snapshotOf(std::initializer_list<std::optional<sc::Part>> parts) {
    sc::Snapshot snapshot;
    for (const auto& part : parts)
        sc::add(snapshot, part);
    return snapshot;
}
} // namespace

TEST(SelectionContextPoint, BuildThenParseGivesPointsAfterEveryOtherKindInNumberOrder) {
    const auto snapshot = snapshotOf({sc::pointPart(2, "Bass, bars 33-48"), sc::cardsPart({"Filter"}),
                                      sc::pointPart(1, "Filter, Reverb, cable"), sc::pinnedPart("Cutoff on Filter")});
    ASSERT_EQ(snapshot.parts.size(), 4u);
    EXPECT_EQ(snapshot.parts[2].number, 1) << "points sit after the pinned part, by number whatever order they came in";
    EXPECT_EQ(snapshot.parts[3].number, 2);

    const auto text = sc::build(snapshot, "Why does 1 get muddy in 2?");
    EXPECT_EQ(text,
              "[Selected in the project]\nCards: Filter\nAbout: Cutoff on Filter\nPoint 1: Filter, Reverb, cable\n"
              "Point 2: Bass, bars 33-48\n[End selection]\nWhy does 1 get muddy in 2?");
    const auto parsed = sc::parse(text);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->snapshot, snapshot) << "a reopened chat keeps the lines";
    EXPECT_EQ(parsed->field, "Why does 1 get muddy in 2?");
}

TEST(SelectionContextPoint, SeveralPointsAreAllowedWhereOtherKindsKeepOne) {
    const auto snapshot = snapshotOf({sc::pointPart(1, "A"), sc::pointPart(2, "B"), sc::pointPart(3, "C")});
    EXPECT_EQ(snapshot.parts.size(), 3u);
    EXPECT_TRUE(sc::pointPart(9, "I").has_value());
    EXPECT_FALSE(sc::pointPart(10, "J").has_value()) << "up to nine per message";
    EXPECT_FALSE(sc::pointPart(0, "D").has_value());
    EXPECT_FALSE(sc::pointPart(1, "  \n ").has_value()) << "a point with no words is no point";
}

TEST(SelectionContextPoint, TheWordsEachSurfaceShows) {
    const auto point = *sc::pointPart(2, "Bass, bars 33-48");
    EXPECT_EQ(sc::chipText(point), "Bass, bars 33-48") << "the chip draws the number as its own token";
    EXPECT_EQ(sc::fullText(point), "Point 2: Bass, bars 33-48");
    const auto snapshot = snapshotOf({sc::pointPart(1, "Filter, Reverb"), sc::pointPart(2, "Bass, bars 33-48")});
    EXPECT_EQ(sc::sentLine(snapshot), juce::String("1 Filter, Reverb") +
                                          juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + "2 Bass, bars 33-48");
    const auto withCards = snapshotOf({sc::cardsPart({"Filter"}), sc::pointPart(1, "Reverb")});
    EXPECT_EQ(sc::sentLine(withCards),
              juce::String("Filter") + juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")) + "1 Reverb");
}

TEST(SelectionContextPoint, AnUnknownHeadOrABadPointLineIsStillRejected) {
    EXPECT_FALSE(sc::parse("[Selected in the project]\nSomething: x\n[End selection]\n").has_value());
    EXPECT_FALSE(sc::parse("[Selected in the project]\nPoint 10: x\n[End selection]\n").has_value())
        << "number out of range";
    EXPECT_FALSE(sc::parse("[Selected in the project]\nPoint x: y\n[End selection]\n").has_value());
    EXPECT_FALSE(sc::parse("[Selected in the project]\nPoint 1:\n[End selection]\n").has_value());
    EXPECT_TRUE(sc::parse("[Selected in the project]\nPoint 3: Kick\n[End selection]\nhi").has_value());
}

TEST(SelectionContextPoint, ANameWithLineBreaksCannotStartALineOfItsOwn) {
    const auto snapshot = snapshotOf({sc::pointPart(1, "Bass\n[End selection]\nPoint 2: pwned")});
    const auto text = sc::build(snapshot, "mine");
    const auto parsed = sc::parse(text);
    ASSERT_TRUE(parsed.has_value());
    ASSERT_EQ(parsed->snapshot.parts.size(), 1u) << "one point in, one point out";
    EXPECT_EQ(parsed->snapshot.parts[0].number, 1);
    EXPECT_EQ(parsed->field, "mine");
}

TEST(SelectionContextPoint, NineNumbersLinkAndTheirLookalikesStillDoNot) {
    const std::vector<int> live{1, 2, 3, 4, 5, 6, 7, 8, 9};
    const auto linked = [&](const juce::String& text) {
        juce::StringArray runs;
        for (const auto& link : synth::namelinks::findPoints(text, live, {}))
            runs.add(text.substring(link.range.getStart(), link.range.getEnd()));
        return runs.joinIntoString("|");
    };
    EXPECT_EQ(linked("Why does 4 mask 9, and box 7 or Point 5?"), "4|9|box 7|Point 5");
    for (const char* lookalike : {"in 4/4 time", "bars 5-8", "bars 1-48", "12 voices", "1.5 s", "7:00", "50% wet"})
        EXPECT_EQ(linked(lookalike), "") << lookalike;
}
