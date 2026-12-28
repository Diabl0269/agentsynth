// PlanPlacement: when a plan's new part meets music that is there, and the plan each choice runs.
#include "AI/PlanRevert/PlanPlacement.h"
#include <gtest/gtest.h>

using namespace synth::planplace;

namespace {

TrackInfo track(const juce::String& name, std::vector<Span> notes, std::set<juce::uint32> modules = {}) {
    TrackInfo info;
    info.name = name;
    info.role = roleOfName(name);
    info.notes = std::move(notes);
    info.modules = std::move(modules);
    return info;
}

Project project(std::vector<TrackInfo> tracks) {
    Project p;
    for (const auto& t : tracks)
        p.liveModules.insert(t.modules.begin(), t.modules.end());
    p.tracks = std::move(tracks);
    return p;
}

juce::String clips(double start, double length) {
    return R"([{"startBeat": )" + juce::String(start) + R"(, "lengthBeats": )" + juce::String(length) +
           R"(, "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}])";
}

juce::String place(const juce::String& selector, double start, double length) {
    return R"({"op": "placeClips", "track": )" + selector + R"(, "clips": )" + clips(start, length) + "}";
}

juce::var planOf(const juce::String& ops, const juce::String& patch = {}) {
    const auto plan = juce::JSON::parse("{" + patch + R"("timelineOps": [)" + ops + "]}");
    EXPECT_TRUE(plan.isObject());
    return plan;
}

const juce::String kNewDrums = R"({"op": "addInstrumentTrack", "name": "Drums", "instrument": "Drum Kit"}, )";

juce::var newDrums(double start = 0, double length = 64) {
    return planOf(kNewDrums + place(R"("Drums")", start, length));
}

std::vector<juce::String> opNames(const juce::var& plan) {
    std::vector<juce::String> names;
    for (const auto& op : *plan["timelineOps"].getArray())
        names.push_back(op["op"].toString());
    return names;
}

const juce::var& op(const juce::var& plan, int index) { return plan["timelineOps"].getArray()->getReference(index); }

Request pick(Choice choice) {
    Request request;
    request.chosen = choice;
    return request;
}

juce::String json(const juce::var& v) { return juce::JSON::toString(v, true); }

} // namespace

TEST(PlanPlacementTests, ANewPartOverBarsThatPlayAsksAndStartsOnANewTrack) {
    const auto plan = newDrums();
    const auto placed = placePlan(plan, project({track("Drums", {{0, 64}})}), {});
    ASSERT_TRUE(placed.asks);
    EXPECT_EQ(placed.choice, Choice::newTrack);
    EXPECT_EQ(placed.option(Choice::newTrack).label, "New track");
    EXPECT_EQ(joinedText(placed.option(Choice::newTrack).lines), "A second track Drums 2 will be added");
    EXPECT_EQ(joinedText(placed.option(Choice::newTrack).resting), "Added as a second track, Drums 2");
    EXPECT_EQ(op(placed.plan, 0)["name"].toString(), "Drums 2");
    EXPECT_EQ(op(placed.plan, 1)["track"].toString(), "Drums 2");
    EXPECT_EQ(op(plan, 0)["name"].toString(), "Drums") << "the plan that came in is never changed";
}

TEST(PlanPlacementTests, ReplaceClearsOnlyTheCoveredBarsAndPutsThePartOnTheTrackThatIsThere) {
    const auto placed = placePlan(newDrums(16, 32), project({track("Drums", {{0, 64}})}), pick(Choice::replace));
    ASSERT_TRUE(placed.current().available()) << placed.current().whyOff;
    EXPECT_EQ(joinedText(placed.current().lines), "Clears bars 5-12 on Drums. Puts the new part there");
    EXPECT_EQ(joinedText(placed.current().resting), "Cleared bars 5-12 on Drums. Put the new part there");
    EXPECT_EQ(opNames(placed.plan), (std::vector<juce::String>{"clearRange", "placeClips"}));
    EXPECT_EQ((double)op(placed.plan, 0)["startBeat"], 16.0);
    EXPECT_EQ((double)op(placed.plan, 0)["endBeat"], 48.0);
    EXPECT_EQ(json(op(placed.plan, 0)["tracks"]), R"(["Drums"])");
    EXPECT_EQ(op(placed.plan, 1)["track"].toString(), "Drums");
    EXPECT_EQ(placed.plan["mode"].toString(), "merge") << "with no track op left, a missing mode would mean replace";
}

TEST(PlanPlacementTests, BarsBetweenTwoRunsAreNotCleared) {
    const auto plan = planOf(kNewDrums + place(R"("Drums")", 0, 14) + ", " + place(R"("Drums")", 32, 16));
    const auto placed = placePlan(plan, project({track("Drums", {{0, 64}})}), pick(Choice::replace));
    EXPECT_EQ(opNames(placed.plan),
              (std::vector<juce::String>{"clearRange", "clearRange", "placeClips", "placeClips"}));
    EXPECT_EQ((double)op(placed.plan, 0)["endBeat"], 16.0) << "whole bars";
    EXPECT_EQ((double)op(placed.plan, 1)["startBeat"], 32.0);
    EXPECT_EQ(joinedText(placed.current().lines), "Clears bars 1-4 and 9-12 on Drums. Puts the new part there");
}

TEST(PlanPlacementTests, MergeAddsNoClearAndNamesTheTrack) {
    const auto placed = placePlan(newDrums(), project({track("Drums", {{0, 64}})}), pick(Choice::merge));
    EXPECT_EQ(placed.current().label, "Merge into Drums");
    EXPECT_EQ(joinedText(placed.current().lines), "New notes play together with yours on Drums, with your sound");
    EXPECT_EQ(joinedText(placed.current().resting), "Merged into Drums");
    EXPECT_EQ(opNames(placed.plan), (std::vector<juce::String>{"placeClips"}));
    EXPECT_EQ(op(placed.plan, 0)["track"].toString(), "Drums");
}

TEST(PlanPlacementTests, TheSameKindOfPartOnAnotherNameIsInTheWayToo) {
    const auto placed = placePlan(newDrums(), project({track("Pad", {{0, 64}}), track("Kick pattern", {{0, 64}})}),
                                  pick(Choice::merge));
    ASSERT_TRUE(placed.asks);
    EXPECT_EQ(placed.current().label, "Merge into Kick pattern");
    const auto fresh = placePlan(newDrums(), project({track("Kick pattern", {{0, 64}})}), {});
    EXPECT_EQ(joinedText(fresh.current().lines), "A second track Drums will be added") << "a free name is kept";
}

TEST(PlanPlacementTests, NothingInTheWayAsksNothing) {
    EXPECT_FALSE(placePlan(newDrums(), project({track("Bass", {{0, 64}})}), {}).asks);
    EXPECT_FALSE(placePlan(newDrums(), project({}), {}).asks);
    auto audio = track("Drums", {{0, 64}});
    audio.midi = false;
    EXPECT_FALSE(placePlan(newDrums(), project({audio}), {}).asks) << "an audio track is never replaced or merged into";
    const auto odd = planOf(R"({"op": "addInstrumentTrack", "name": "Texture", "instrument": "Noise"}, )" +
                            place(R"("Texture")", 0, 16));
    EXPECT_FALSE(placePlan(odd, project({track("Wash", {{0, 64}})}), {}).asks) << "two unknown kinds are not a match";
}

TEST(PlanPlacementTests, ATakenNameWithFreeBarsIsNumberedWithoutAsking) {
    const auto placed = placePlan(newDrums(64, 16), project({track("Drums", {{0, 64}})}), {});
    EXPECT_FALSE(placed.asks);
    EXPECT_EQ(op(placed.plan, 0)["name"].toString(), "Drums 2");
    EXPECT_EQ(op(placed.plan, 1)["track"].toString(), "Drums 2");
}

TEST(PlanPlacementTests, SeveralPartsAreNamedTogetherAndTheRestBecomeNewTracks) {
    const auto plan =
        planOf(kNewDrums + R"({"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator"}, )" +
               R"({"op": "addInstrumentTrack", "name": "Lead", "instrument": "Oscillator"}, )" +
               place(R"("Drums")", 0, 16) + ", " + place(R"("Bass")", 0, 16) + ", " + place(R"("Lead")", 0, 16));
    const auto there = project({track("Drums", {{0, 64}}), track("Bass", {{0, 64}})});
    const auto merged = placePlan(plan, there, pick(Choice::merge));
    EXPECT_EQ(merged.current().label, "Merge into yours");
    EXPECT_EQ(joinedText(merged.current().lines),
              "New notes play together with yours on Drums and Bass, with your sounds. Lead becomes a new track");
    EXPECT_EQ(opNames(merged.plan),
              (std::vector<juce::String>{"addInstrumentTrack", "placeClips", "placeClips", "placeClips"}));
    const auto replaced = placePlan(plan, there, pick(Choice::replace));
    EXPECT_EQ(opNames(replaced.plan)[1], "clearRange") << "one clear for the bars both share";
    EXPECT_EQ(json(op(replaced.plan, 1)["tracks"]), R"(["Drums", "Bass"])");
    EXPECT_EQ(joinedText(placePlan(plan, there, {}).current().lines), "New tracks Drums 2 and Bass 2 will be added");
}

TEST(PlanPlacementTests, WhatHungOnATrackThatIsNotBuiltGoesWithIt) {
    const juce::String patch =
        R"("nodes": [{"id": 10, "type": "LFO"}, {"id": 11, "type": "Delay"}, {"id": 12, "type": "LFO"},
                     {"id": 5, "type": "Filter", "params": {"cutoff": 400}}],
           "connections": [{"src": 101, "srcPort": 0, "dst": 11, "dstPort": 0}, {"src": 11, "srcPort": 0, "dst": 5, "dstPort": 0}],
           "modulations": [{"source": 10, "dest": 103, "destParam": "cutoff"}, {"source": 102, "dest": 103, "destParam": "cutoff"},
                           {"source": 12, "dest": 5, "destParam": "cutoff"}],
           "module": {"name": "Wobble", "members": [10, 11]},)";
    const auto plan = planOf(R"({"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator",
                                 "instrumentId": 101, "envelope": {"id": 102},
                                 "inserts": [{"id": 103, "type": "Filter"}]},)" +
                                 place(R"("Bass")", 0, 16) +
                                 R"(, {"op": "writeLane", "nodeId": 103, "paramId": "cutoff", "points": []},
                                     {"op": "writeLane", "nodeId": 10, "paramId": "rate", "points": []},
                                     {"op": "writeLane", "nodeId": 12, "paramId": "rate", "points": []},
                                     {"op": "clearRange", "tracks": ["Bass", "Pad"], "startBeat": 64, "endBeat": 80})",
                             patch);
    const auto there = project({track("Bass", {{0, 64}}, {5}), track("Pad", {})});
    for (const auto choice : {Choice::replace, Choice::merge}) {
        const auto placed = placePlan(plan, there, pick(choice));
        ASSERT_TRUE(placed.current().available()) << placed.current().whyOff;
        const auto text = json(placed.plan);
        for (const auto* gone : {"\"id\": 10,", "\"nodeId\": 10,", "101", "102", "103"})
            EXPECT_FALSE(text.contains(gone)) << gone << " in " << text;
        EXPECT_FALSE(text.contains("\"Delay\"")) << text;
        EXPECT_FALSE(placed.plan.hasProperty("module")) << text;
        ASSERT_EQ(placed.plan["nodes"].size(), 2) << "the free LFO and the edit of the user's filter stay: " << text;
        EXPECT_EQ(placed.plan["modulations"].size(), 1);
        EXPECT_EQ(placed.plan["connections"].size(), 0);
        const auto names = opNames(placed.plan);
        EXPECT_EQ(std::count(names.begin(), names.end(), juce::String("writeLane")), 1);
    }
}

TEST(PlanPlacementTests, APatchWithNothingLeftIsTakenOut) {
    const auto plan =
        planOf(R"({"op": "addInstrumentTrack", "name": "Drums", "instrument": "Drum Kit", "instrumentId": 101},)" +
                   place(R"("Drums")", 0, 16),
               R"("nodes": [{"id": 10, "type": "Delay"}], "connections": [{"src": 101, "dst": 10}], "remove": [],)");
    const auto placed = placePlan(plan, project({track("Drums", {{0, 16}})}), pick(Choice::merge));
    for (const auto* key : {"nodes", "connections", "remove"})
        EXPECT_FALSE(placed.plan.hasProperty(key)) << key;
}

TEST(PlanPlacementTests, AClearOfATrackThatIsNotBuiltIsRetargeted) {
    const auto plan = planOf(R"({"op": "clearRange", "tracks": ["Drums"], "startBeat": 0, "endBeat": 32}, )" +
                             kNewDrums + place(R"("Drums")", 0, 16));
    const auto there = project({track("Drums", {{0, 64}})});
    EXPECT_EQ(placePlan(plan, there, {}).choice, Choice::replace) << "the plan itself clears those bars";
    const auto replaced = placePlan(plan, there, pick(Choice::replace));
    EXPECT_EQ(opNames(replaced.plan), (std::vector<juce::String>{"clearRange", "placeClips"}));
    EXPECT_EQ((double)op(replaced.plan, 0)["endBeat"], 32.0) << "the old part goes whole";
    EXPECT_EQ(json(op(replaced.plan, 0)["tracks"]), R"(["Drums"])");
    EXPECT_EQ(opNames(placePlan(plan, there, pick(Choice::merge)).plan), (std::vector<juce::String>{"placeClips"}));
}

TEST(PlanPlacementTests, WritingOntoATrackThatPlaysOffersTheSameChoices) {
    const auto there = project({track("Bass", {{0, 32}}, {5, 6}), track("Pad", {{0, 32}})});
    const auto plan = planOf(place(R"("Bass")", 0, 16));
    const auto fresh = placePlan(plan, there, {});
    ASSERT_TRUE(fresh.asks);
    EXPECT_EQ(fresh.choice, Choice::newTrack);
    ASSERT_EQ(fresh.copies.size(), 1u);
    EXPECT_EQ(fresh.copies[0].source, 0);
    EXPECT_EQ(fresh.copies[0].name, "Bass 2");
    EXPECT_EQ(joinedText(fresh.current().lines), "A second track Bass 2 will be added, with the same sound");
    EXPECT_EQ(op(fresh.plan, 0)["track"].toString(), "Bass 2");
    EXPECT_EQ(opNames(placePlan(plan, there, pick(Choice::replace)).plan),
              (std::vector<juce::String>{"clearRange", "placeClips"}));
    EXPECT_EQ(opNames(placePlan(plan, there, pick(Choice::merge)).plan), (std::vector<juce::String>{"placeClips"}));
    EXPECT_FALSE(placePlan(planOf(place(R"("Bass")", 32, 16)), there, {}).asks) << "free bars";
}

TEST(PlanPlacementTests, AClearOfEveryTrackKeepsTheTrackThatIsMergedInto) {
    const auto plan = planOf(R"({"op": "clearRange", "startBeat": 0, "endBeat": 16}, )" + place(R"("Bass")", 0, 16));
    const auto placed = placePlan(plan, project({track("Bass", {{0, 32}}), track("Pad", {{0, 32}}), track("Keys", {})}),
                                  pick(Choice::merge));
    EXPECT_EQ(json(op(placed.plan, 0)["tracks"]), R"(["Pad", "Keys"])");
}

TEST(PlanPlacementTests, TracksGivenByIndexFollowTheCopies) {
    const auto there = project({track("Bass", {{0, 32}}), track("Pad", {})});
    const auto plan = planOf(kNewDrums + place(R"({"index": 0})", 0, 16) + ", " + place(R"({"index": 1})", 0, 16) +
                             ", " + place(R"({"index": 2})", 0, 16));
    const auto placed = placePlan(plan, there, {});
    ASSERT_EQ(placed.copies.size(), 1u);
    EXPECT_EQ(op(placed.plan, 1)["track"].toString(), "Bass 2");
    EXPECT_EQ((int)op(placed.plan, 2)["track"]["index"], 2) << "the copy sits below Bass and moves Pad down";
    EXPECT_EQ(op(placed.plan, 3)["track"].toString(), "Drums");
}

TEST(PlanPlacementTests, ANewTrackIsOffWhenItsSoundCannotFollow) {
    auto bass = track("Bass", {{0, 32}}, {5});
    bass.moduleUuids = {"u5"};
    auto plugin = bass;
    plugin.cannotCopy = "Bass plays a plugin";
    const auto off = placePlan(planOf(place(R"("Bass")", 0, 16)), project({plugin}), {});
    EXPECT_EQ(off.option(Choice::newTrack).whyOff, "Bass plays a plugin");
    EXPECT_EQ(off.choice, Choice::merge) << "the next choice that leaves the old notes alone";

    const auto sound = planOf(place(R"("Bass")", 0, 16), R"("nodes": [{"id": 5, "params": {"cutoff": 200}}],)");
    EXPECT_FALSE(placePlan(sound, project({bass}), {}).option(Choice::newTrack).available());
    const auto lane =
        planOf(place(R"("Bass")", 0, 16) + R"(, {"op": "writeLane", "nodeUuid": "u5", "paramId": "cutoff"})");
    EXPECT_FALSE(placePlan(lane, project({bass}), {}).option(Choice::newTrack).available());

    auto full = project({bass});
    full.maxTracks = 1;
    EXPECT_FALSE(placePlan(planOf(place(R"("Bass")", 0, 16)), full, {}).option(Choice::newTrack).available());
}

TEST(PlanPlacementTests, AFrozenTrackAndTwoTracksOfOneNameSayWhy) {
    auto frozen = track("Drums", {{0, 64}});
    frozen.frozen = true;
    const auto locked = placePlan(newDrums(), project({frozen}), pick(Choice::replace));
    EXPECT_EQ(locked.choice, Choice::newTrack);
    EXPECT_EQ(locked.option(Choice::replace).whyOff, "Drums is frozen. Unfreeze it first");
    EXPECT_FALSE(locked.option(Choice::merge).available());

    const auto twins = project({track("Drums", {{0, 64}}), track("Drums", {})});
    EXPECT_FALSE(placePlan(newDrums(), twins, {}).option(Choice::replace).available());
    const auto merged = placePlan(newDrums(), twins, pick(Choice::merge));
    EXPECT_EQ(merged.choice, Choice::merge);
    EXPECT_EQ((int)op(merged.plan, 0)["track"]["index"], 0);
}

TEST(PlanPlacementTests, ThePersonsWordsPickTheStart) {
    const std::vector<TrackInfo> drums{track("Drums", {{0, 64}})};
    EXPECT_EQ(choiceFromWords("Replace the drums with something faster", drums), Choice::replace);
    EXPECT_EQ(choiceFromWords("house drums instead", drums), Choice::replace);
    EXPECT_EQ(choiceFromWords("add some ghost snares to my drums", drums), Choice::merge);
    EXPECT_EQ(choiceFromWords("put shakers on top of it", drums), Choice::merge);
    EXPECT_EQ(choiceFromWords("layer a clap", drums), Choice::merge);
    EXPECT_EQ(choiceFromWords("add a new drum part to my song", drums), Choice::newTrack);
    EXPECT_EQ(choiceFromWords("another beat", drums), Choice::newTrack);
    EXPECT_EQ(choiceFromWords("add drums to my bass line", drums), std::nullopt)
        << "the bass is not what is in the way";
    EXPECT_EQ(choiceFromWords("give me drums", drums), std::nullopt);

    Request request;
    request.words = "add hats to my drums";
    EXPECT_EQ(placePlan(newDrums(), project(drums), request).choice, Choice::merge);
    request.chosen = Choice::replace;
    EXPECT_EQ(placePlan(newDrums(), project(drums), request).choice, Choice::replace) << "a pick wins over the words";
}

TEST(PlanPlacementTests, NamesTellTheKindOfPart) {
    EXPECT_EQ(roleOfName("Drum Kit"), Role::drums);
    EXPECT_EQ(roleOfName("Bass drum"), Role::drums);
    EXPECT_EQ(roleOfName("Closed hats"), Role::drums);
    EXPECT_EQ(roleOfName("Sub"), Role::bass);
    EXPECT_EQ(roleOfName("808s"), Role::bass);
    EXPECT_EQ(roleOfName("Bassline 2"), Role::bass);
    EXPECT_EQ(roleOfName("Lead melody"), Role::lead);
    EXPECT_EQ(roleOfName("Warm pad"), Role::pad);
    EXPECT_EQ(roleOfName("Subtle texture"), Role::unknown);
    EXPECT_EQ(roleOfName("Tomorrow"), Role::unknown);
}

TEST(PlanPlacementTests, ASectionPlayedAgainCountsWhereItPlays) {
    const auto plan = planOf(kNewDrums + place(R"("Drums")", 0, 16) +
                             R"(, {"op": "makeSection", "name": "Verse", "startBeat": 0, "endBeat": 16},
                                 {"op": "placeSection", "name": "Verse", "beat": 32})");
    const auto placed = placePlan(plan, project({track("Drums", {{32, 48}})}), {});
    ASSERT_TRUE(placed.asks);
    EXPECT_EQ(joinedText(placed.option(Choice::replace).lines),
              "Clears bars 1-4 and 9-12 on Drums. Puts the new part there");
}

TEST(PlanPlacementTests, ASongAsksOnceForAllItsParts) {
    const auto song =
        planOf(kNewDrums + R"({"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator"}, )" +
               place(R"("Drums")", 0, 64) + ", " + place(R"("Bass")", 0, 64));
    Request request;
    request.song = true;
    request.songBeats = 128;
    const auto there = project({track("Beat", {{0, 32}}), track("Vocals", {{0, 32}})});
    const auto fresh = placePlan(song, there, request);
    ASSERT_TRUE(fresh.asks);
    EXPECT_EQ(joinedText(fresh.current().lines), "New tracks Drums and Bass will be added");

    request.chosen = Choice::replace;
    const auto replaced = placePlan(song, there, request);
    EXPECT_EQ(joinedText(replaced.current().lines), "Clears bars 1-32 on your MIDI tracks. Puts the song there");
    EXPECT_EQ(opNames(replaced.plan)[2], "clearRange");
    EXPECT_FALSE(op(replaced.plan, 2).hasProperty("tracks")) << "every MIDI track";
    EXPECT_EQ((double)op(replaced.plan, 2)["endBeat"], 128.0);

    request.chosen = Choice::merge;
    const auto merged = placePlan(song, there, request);
    EXPECT_EQ(joinedText(merged.current().lines),
              "New notes play together with yours on Beat, with your sound. Bass becomes a new track");
    EXPECT_EQ(op(merged.plan, 1)["track"].toString(), "Beat");

    request.chosen = {};
    EXPECT_FALSE(placePlan(song, project({track("Beat", {{128, 160}})}), request).asks) << "after the song's end";
    const auto unlike = placePlan(song, project({track("Vocals", {{0, 32}})}), request);
    EXPECT_FALSE(unlike.option(Choice::merge).available());
}

TEST(PlanPlacementTests, ASongPutsOnePartOnEachOfYours) {
    const auto song = planOf(kNewDrums + R"({"op": "addInstrumentTrack", "name": "Perc", "instrument": "Drum Kit"}, )" +
                             place(R"("Drums")", 0, 64) + ", " + place(R"("Perc")", 0, 64));
    Request request;
    request.song = true;
    request.chosen = Choice::merge;
    const auto placed = placePlan(song, project({track("Beat", {{0, 32}})}), request);
    EXPECT_EQ(joinedText(placed.current().lines),
              "New notes play together with yours on Beat, with your sound. Perc becomes a new track");
}

TEST(PlanPlacementTests, ReplaceIsOffWhenThePlanHasNoRoomForTheClear) {
    juce::String ops = kNewDrums + place(R"("Drums")", 0, 16);
    for (int i = 0; i < 62; ++i)
        ops += R"(, {"op": "addMarker", "name": "M", "beat": )" + juce::String(i) + "}";
    const auto plan = planOf(ops + ", " + R"({"op": "addMarker", "name": "M", "beat": 90})");
    const auto placed = placePlan(plan, project({track("Drums", {{0, 64}})}), {});
    ASSERT_EQ(plan["timelineOps"].size(), 65);
    EXPECT_FALSE(placed.option(Choice::replace).available()) << "65 operations, one over the limit";
    EXPECT_TRUE(placed.option(Choice::merge).available());
}

TEST(PlanPlacementTests, ChoicesAreSavedAsWords) {
    for (const auto choice : {Choice::newTrack, Choice::replace, Choice::merge})
        EXPECT_EQ(choiceForKey(keyOf(choice)), choice);
    EXPECT_EQ(choiceForKey("other"), std::nullopt);
}

TEST(PlanPlacementTests, APreviewLineNamesBarsForAPersonAndLeavesNamesAlone) {
    EXPECT_EQ(beatsAsBars("Places 1 clip (32 notes) at 16-32 on \"Drums\"."),
              "Places 1 clip (32 notes) in bars 5-8 on \"Drums\".");
    EXPECT_EQ(beatsAsBars("places 2 clips (no notes) at 0-4, 8.5-12 on \"Bass\""),
              "places 2 clips (no notes) in bars 1 and 3 on \"Bass\"");
    EXPECT_EQ(beatsAsBars("places 5 clips (5 notes) at 0-4, 4-8, 8-12, 12-16, ... on \"Bass\""),
              "places 5 clips (5 notes) in bars 1-4, ... on \"Bass\"");
    EXPECT_EQ(beatsAsBars("places 1 clip (1 note) at 6-10 on \"Bass\""),
              "places 1 clip (1 note) in bars 2-3 on \"Bass\"")
        << "part of a bar names the whole bar, as the clear line does";
    EXPECT_EQ(beatsAsBars("writes 12 points to Filter cutoff over beats 0-11."),
              "writes 12 points to Filter cutoff in bars 1-3.");
    EXPECT_EQ(beatsAsBars("Writes 1 point to Filter cutoff at beat 4."), "Writes 1 point to Filter cutoff in bar 2.");
    EXPECT_EQ(beatsAsBars("adds midi track \"Hit at 0-4\"; places 1 clip (1 note) at 0-4 on \"Hit at 0-4\""),
              "adds midi track \"Hit at 0-4\"; places 1 clip (1 note) in bar 1 on \"Hit at 0-4\"");
    EXPECT_EQ(beatsAsBars("clears bars 5-8 on 1 track (Drums), removing 1 clip"),
              "clears bars 5-8 on 1 track (Drums), removing 1 clip");
}

namespace {

const synth::TempoMapData kThreeFour(120.0, 3, 4);

// 3/4 for eight bars (beats 0-24), then 4/4.
synth::TempoMapData changingMeter() {
    synth::TempoChangeList changes;
    changes.count = 1;
    changes.items[0].bar = 8;
    changes.items[0].numerator = 4;
    changes.items[0].denominator = 4;
    return synth::TempoMapData(120.0, 3, 4, changes);
}

} // namespace

TEST(PlanPlacementTests, BarsFollowTheSongsTimeSignature) {
    EXPECT_EQ(barsText(wholeBars({{12, 24}}, &kThreeFour), &kThreeFour), "bars 5-8");
    EXPECT_EQ(barsText(wholeBars({{13, 23}}, &kThreeFour), &kThreeFour), "bars 5-8") << "part of a bar is the bar";
    const synth::TempoMapData sixEight(120.0, 6, 8); // three quarter-note beats a bar
    EXPECT_EQ(barsText(wholeBars({{3, 6}}, &sixEight), &sixEight), "bar 2");
    const auto changing = changingMeter();
    EXPECT_EQ(barsText(wholeBars({{21, 28}}, &changing), &changing), "bars 8-9");
    EXPECT_EQ(beatsAsBars("Places 1 clip at 24-32 on \"Drums\".", &changing),
              "Places 1 clip in bars 9-10 on \"Drums\".");
}

TEST(PlanPlacementTests, ReplaceInThreeFourClearsExactlyTheBarsItNames) {
    auto there = project({track("Drums", {{0, 36}})});
    there.meter = kThreeFour;
    const auto placed = placePlan(newDrums(12, 12), there, pick(Choice::replace));
    EXPECT_EQ(joinedText(placed.current().lines), "Clears bars 5-8 on Drums. Puts the new part there");
    EXPECT_EQ((double)op(placed.plan, 0)["startBeat"], 12.0);
    EXPECT_EQ((double)op(placed.plan, 0)["endBeat"], 24.0);
}

TEST(PlanPlacementTests, ReplaceInSixEightAndAcrossAChangeClearsExactlyTheBarsItNames) {
    auto there = project({track("Drums", {{0, 40}})});
    there.meter = synth::TempoMapData(120.0, 6, 8);
    auto placed = placePlan(newDrums(12, 12), there, pick(Choice::replace));
    EXPECT_EQ(joinedText(placed.current().lines), "Clears bars 5-8 on Drums. Puts the new part there");
    EXPECT_EQ((double)op(placed.plan, 0)["endBeat"], 24.0);

    there.meter = changingMeter();
    placed = placePlan(newDrums(21, 7), there, pick(Choice::replace));
    EXPECT_EQ(joinedText(placed.current().lines), "Clears bars 8-9 on Drums. Puts the new part there");
    EXPECT_EQ((double)op(placed.plan, 0)["startBeat"], 21.0);
    EXPECT_EQ((double)op(placed.plan, 0)["endBeat"], 28.0);
}

TEST(PlanPlacementTests, EveryChoiceListsOneLinePerEffect) {
    const auto plan = planOf(kNewDrums + place(R"("Drums")", 0, 16));
    const auto placed = placePlan(plan, project({track("Drums", {{0, 16}})}), {});
    ASSERT_TRUE(placed.asks);
    const auto effects = [](const std::vector<Line>& lines) {
        std::vector<Effect> out;
        for (const auto& line : lines)
            out.push_back(line.effect);
        return out;
    };
    using E = std::vector<Effect>;
    for (const auto* what : {&placed.option(Choice::newTrack).lines, &placed.option(Choice::newTrack).resting})
        EXPECT_EQ(effects(*what), E{Effect::added});
    for (const auto* what : {&placed.option(Choice::replace).lines, &placed.option(Choice::replace).resting})
        EXPECT_EQ(effects(*what), (E{Effect::removed, Effect::added}));
    for (const auto* what : {&placed.option(Choice::merge).lines, &placed.option(Choice::merge).resting})
        EXPECT_EQ(effects(*what), E{Effect::changed});
}
