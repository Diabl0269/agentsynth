// RequestTracksTests.cpp
// Which tracks a request means by the kind of part they play: one match is meant, two or none are not.

#include "AI/RequestTracks.h"
#include "UI/Assistant/AIChatComponent/CardReplyContext.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include "UI/Assistant/AIChatComponent/WordReplyContext.h"
#include <gtest/gtest.h>

namespace {
using synth::requesttracks::Track;
using synth::requesttracks::tracksMeantByRole;
using synth::requesttracks::typedWords;
using Ids = std::set<juce::String>;

// Each track's id is its name.
std::vector<Track> tracksOf(std::initializer_list<const char*> names) {
    std::vector<Track> tracks;
    for (const auto* name : names)
        tracks.push_back({name, name, {}});
    return tracks;
}

const auto kRoller = tracksOf({"Drums", "Reese Bass", "Dark Stabs", "Dark Pad", "Riser FX"});
} // namespace

TEST(RequestTracksTests, EachRoleWordMeansTheOnlyTrackOfThatRole) {
    EXPECT_EQ(tracksMeantByRole("Make the bass darker, but keep my wobble", kRoller), Ids{"Reese Bass"});
    EXPECT_EQ(tracksMeantByRole("less reverb on the PAD.", kRoller), Ids{"Dark Pad"});
    EXPECT_EQ(tracksMeantByRole("shorter stabs", kRoller), Ids{"Dark Stabs"});
    EXPECT_EQ(tracksMeantByRole("louder drums", tracksOf({"Drum Kit", "Bass"})), Ids{"Drum Kit"});
    EXPECT_EQ(tracksMeantByRole("detune the lead", tracksOf({"Main Melody", "Bass"})), Ids{"Main Melody"});
    EXPECT_EQ(tracksMeantByRole("the bass and the pad", kRoller), (Ids{"Reese Bass", "Dark Pad"}));
}

TEST(RequestTracksTests, TwoTracksThatFitMeanNeither) {
    EXPECT_EQ(tracksMeantByRole("darker bass", tracksOf({"Reese Bass", "Sub", "Drums"})), Ids{});
    EXPECT_EQ(tracksMeantByRole("louder drums", tracksOf({"Kick", "Snare", "Bass"})), Ids{});
    EXPECT_EQ(tracksMeantByRole("wider pad", tracksOf({"Lead Pad", "Dark Pad"})), Ids{});
}

TEST(RequestTracksTests, NoTrackOfThatRoleMeansNothing) {
    EXPECT_EQ(tracksMeantByRole("brighter lead", kRoller), Ids{});
    EXPECT_EQ(tracksMeantByRole("make it darker", kRoller), Ids{});
    EXPECT_EQ(tracksMeantByRole("darker bass", {}), Ids{});
}

TEST(RequestTracksTests, StabsMeanATrackCalledStabsNotEveryChordPart) {
    EXPECT_EQ(tracksMeantByRole("shorter stabs", tracksOf({"Piano Chords", "Dark Stabs"})), Ids{"Dark Stabs"});
    EXPECT_EQ(tracksMeantByRole("shorter stabs", tracksOf({"Piano Chords", "Bass"})), Ids{});
}

TEST(RequestTracksTests, AnExactNameIsNotReadAsARoleToo) {
    EXPECT_EQ(tracksMeantByRole("darker bass", tracksOf({"Bass", "Reese Bass"})), Ids{});
    EXPECT_EQ(tracksMeantByRole("darker Bass Stabs", tracksOf({"Bass Stabs", "Reese"})), Ids{});
}

TEST(RequestTracksTests, ABassDrumIsADrum) {
    EXPECT_EQ(tracksMeantByRole("punchier bass drum", kRoller), Ids{"Drums"});
    EXPECT_EQ(tracksMeantByRole("darker bass", tracksOf({"Bass Drum", "Reese"})), Ids{"Reese"});
}

TEST(RequestTracksTests, WordsThatOnlyStartLikeARoleDoNotCount) {
    EXPECT_EQ(tracksMeantByRole("add a bassoon at 50 percent, change the key, padded", kRoller), Ids{});
}

TEST(RequestTracksTests, AGroupAndTheTracksInsideItAreOneAnswer) {
    const std::vector<Track> tracks{{"bus", "Drum Bus", {}}, {"kick", "Kick", {"bus"}}, {"snare", "Snare", {"bus"}}};
    EXPECT_EQ(tracksMeantByRole("louder drums", tracks), Ids{"bus"});
}

// The blocks are built by the chat's own code, so a changed header or end marker fails here.
TEST(RequestTracksTests, OnlyTheUsersOwnWordsAreReadForRoles) {
    synth::cardreply::Quote card;
    card.title = "Darker pad";
    card.detail = "the bass filter";
    const auto selected = synth::selectionctx::header() + "\nCards: Drums\n" + synth::selectionctx::endMarker() + "\n";
    const auto quoted = synth::wordreply::build({{0, {}, "the pad is wide", "louder stabs"}}, selected + "darker bass");
    const auto request = synth::cardreply::build(card, quoted) +
                         "\n\n[Your previous plan could not be applied: no pad. Send a corrected plan that applies to "
                         "this project.]";
    EXPECT_EQ(typedWords(request), "louder stabs\ndarker bass");
    EXPECT_EQ(tracksMeantByRole(request, kRoller), (Ids{"Reese Bass", "Dark Stabs"}));
    EXPECT_EQ(typedWords("darker bass"), "darker bass");
}
