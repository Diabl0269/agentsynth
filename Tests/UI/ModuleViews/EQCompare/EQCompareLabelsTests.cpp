// The pure parts of the EQ window's Compare (docs/layout/visualizers.md#comparing-with-other-tracks): which clashes get
// a label, where it sits, how long it stays, and what everything says.

#include "UI/ModuleViews/EQCompare/EQCompareLabels.h"
#include "UI/ModuleViews/EQCompare/EQCompareLook.h"
#include "UI/ModuleViews/EQCompare/EQCompareText.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;

struct LabelRig {
    CompareLabelRoom room;
    CompareLabels state;

    explicit LabelRig(float width = 900.0f) {
        room.plot = {10.0f, 10.0f, width, 300.0f};
        room.xForHz = [width](float hz) { return 10.0f + width * std::log10(hz / 20.0f) / 3.0f; };
        room.widthOf = [](const CompareLabel&) { return 110.0f; };
        room.isCompared = [](const juce::String&) { return true; };
    }
    void step(const std::vector<CompareClash>& clashes, double ms = 33.0) {
        state = stepCompareLabels(std::move(state), groupCompareClashes(clashes), room, ms);
        checkRoom();
    }
    void checkRoom() const {
        for (size_t i = 0; i < state.labels.size(); ++i) {
            const auto& box = state.labels[i].box;
            EXPECT_TRUE(room.plot.contains(box)) << box.toString();
            for (const auto& obstacle : room.obstacles)
                EXPECT_FALSE(box.intersects(obstacle)) << box.toString() << " on " << obstacle.toString();
            for (size_t j = i + 1; j < state.labels.size(); ++j)
                EXPECT_FALSE(box.intersects(state.labels[j].box)) << box.toString();
        }
        EXPECT_LE((int)state.labels.size(), maxCompareLabels(room.plot.getWidth()));
    }
    const CompareLabel* of(const juce::String& id) const {
        for (const auto& label : state.labels)
            for (const auto& member : label.members)
                if (member.id == id)
                    return &label;
        return nullptr;
    }
};

CompareClash clash(const juce::String& id, float hz, float strength = 0.5f, float octaves = 0.25f) {
    const float reach = std::exp2(octaves * 0.5f);
    return {id, hz, hz / reach, hz * reach, strength};
}
} // namespace

TEST(EQCompareLabels, ClashesInOnePlaceReadAsOne) {
    const auto groups =
        groupCompareClashes({clash("bass", 1010.0f, 0.4f), clash("vocal", 1000.0f, 0.9f), clash("pad", 4000.0f, 0.2f)});
    ASSERT_EQ(groups.size(), 2u);
    EXPECT_EQ(groups[0].ids, (std::vector<juce::String>{"vocal", "bass"})) << "strongest first";
    EXPECT_FLOAT_EQ(groups[0].frequencyHz, 1000.0f);
    EXPECT_EQ(groups[1].ids, (std::vector<juce::String>{"pad"}));
}

TEST(EQCompareLabels, ManyTracksStayWithinTheCapAndNeverOverlap) {
    for (const float width : {440.0f, 900.0f}) {
        LabelRig rig(width);
        std::vector<CompareClash> crowd;
        for (int i = 0; i < 24; ++i)
            crowd.push_back(
                clash("t" + juce::String(i), 200.0f * std::pow(1.15f, (float)i), 0.3f + 0.02f * (float)i, 0.1f));
        for (int i = 0; i < 20; ++i)
            rig.step(crowd);
        EXPECT_EQ((int)rig.state.labels.size(), width < 700.0f ? 3 : 5);
    }
}

TEST(EQCompareLabels, ALabelKeepsClearOfADotAndTheAxis) {
    LabelRig rig;
    const float x = rig.room.xForHz(1000.0f);
    rig.step({clash("vocal", 1000.0f)});
    const auto free = rig.of("vocal")->box;
    rig.room.obstacles = {juce::Rectangle<float>(24.0f, 24.0f).withCentre({x, free.getCentreY()})};
    rig.step({clash("vocal", 1000.0f)});
    ASSERT_NE(rig.of("vocal"), nullptr);
    EXPECT_LT(rig.of("vocal")->box.getY(), free.getY()) << "it moves up a row";
    const auto moved = rig.of("vocal")->box;
    rig.room.obstacles.clear();
    rig.step({clash("vocal", 1000.0f)});
    EXPECT_EQ(rig.of("vocal")->box, moved) << "and stays there when the dot leaves";
}

TEST(EQCompareLabels, AShortClashKeepsItsLabelForTheHoldAndNoLonger) {
    LabelRig rig;
    rig.step({clash("vocal", 1000.0f)});
    const auto key = rig.of("vocal")->key;
    for (double quiet = 0.0; quiet < kCompareLabelHoldMs - 100.0; quiet += 50.0)
        rig.step({}, 50.0);
    ASSERT_NE(rig.of("vocal"), nullptr);
    rig.step({clash("vocal", 1040.0f)});
    EXPECT_EQ(rig.of("vocal")->key, key) << "the same clash back is the same label, not a flicker";
    EXPECT_FLOAT_EQ(rig.of("vocal")->frequencyHz, 1000.0f) << "a small wander does not move it";
    rig.step({}, kCompareLabelHoldMs + 1.0);
    EXPECT_TRUE(rig.state.labels.empty());
}

TEST(EQCompareLabels, TwoClashesInOnePlaceKeepOneLabel) {
    LabelRig rig;
    rig.step({clash("snare", 2700.0f, 0.5f, 0.1f)});
    const auto key = rig.of("snare")->key;
    rig.step({clash("vocal", 3000.0f, 0.9f, 0.1f)});
    ASSERT_EQ(rig.state.labels.size(), 1u) << "a neighbour joins the label there is";
    EXPECT_EQ(rig.of("vocal")->key, key);
    rig.step({clash("snare", 1500.0f, 0.5f, 0.1f), clash("lead", 6000.0f, 0.5f, 0.1f)}, kCompareLabelHoldMs + 1.0);
    ASSERT_EQ(rig.state.labels.size(), 2u);
    rig.step({clash("snare", 2000.0f, 0.5f, 0.1f), clash("lead", 6000.0f, 0.5f, 0.1f)});
    rig.step(
        {clash("snare", 2000.0f, 0.5f, 0.1f), clash("lead", 6000.0f, 0.5f, 0.1f), clash("pad", 2200.0f, 0.5f, 0.1f)});
    EXPECT_EQ(rig.state.labels.size(), 2u);
    EXPECT_EQ(rig.of("pad"), rig.of("snare"));
}

TEST(EQCompareLabels, ALabelNamesAPlaceInsideItsRange) {
    LabelRig rig;
    rig.step({clash("keys", 339.0f, 0.5f, 0.1f)});
    rig.step({clash("keys", 381.0f, 0.5f, 0.1f)});
    ASSERT_NE(rig.of("keys"), nullptr);
    EXPECT_FLOAT_EQ(rig.of("keys")->frequencyHz, 381.0f) << "339 Hz is no longer where they clash";
}

TEST(EQCompareLabels, ALabelBeingReadDoesNotEndOrChange) {
    LabelRig rig;
    rig.step({clash("vocal", 1000.0f)});
    rig.room.pinned = {rig.of("vocal")->key};
    rig.step({clash("vocal", 1300.0f)});
    EXPECT_FLOAT_EQ(rig.of("vocal")->frequencyHz, 1000.0f);
    rig.step({}, 60000.0);
    EXPECT_NE(rig.of("vocal"), nullptr);
    rig.room.pinned.clear();
    rig.step({}, 33.0);
    EXPECT_EQ(rig.of("vocal"), nullptr);
}

TEST(EQCompareLabels, AnUntickedTrackLeavesAtOnceEvenWhilePointedAt) {
    LabelRig rig;
    rig.step({clash("vocal", 1000.0f)});
    rig.room.pinned = {rig.of("vocal")->key};
    rig.room.isCompared = [](const juce::String& id) { return id != "vocal"; };
    rig.step({});
    EXPECT_TRUE(rig.state.labels.empty());
}

TEST(EQCompareLabels, AMuchStrongerClashTakesASlotOnlyAfterItsTime) {
    LabelRig rig(440.0f);
    const std::vector<CompareClash> weak{clash("a", 60.0f, 0.2f), clash("b", 600.0f, 0.3f), clash("c", 8000.0f, 0.3f)};
    rig.step(weak);
    ASSERT_EQ(rig.state.labels.size(), 3u);
    auto withStrong = weak;
    withStrong.push_back(clash("d", 2200.0f, 0.9f));
    rig.step(withStrong);
    EXPECT_EQ(rig.of("d"), nullptr) << "a label is not swapped the moment it is up";
    rig.step(withStrong, kCompareLabelHoldMs);
    rig.step(withStrong);
    EXPECT_NE(rig.of("d"), nullptr);
    EXPECT_EQ(rig.of("a"), nullptr) << "the weakest made room";
}

TEST(EQCompareText, SaysWhoAndWhere) {
    EXPECT_EQ(compareLabelText({"Vocal"}, 2600.0f), "Vocal, 2.6 kHz");
    EXPECT_EQ(compareLabelText({"Vocal", "Bass", "Pad"}, 2600.0f), "Vocal +2, 2.6 kHz");
    EXPECT_EQ(trackCountText(1), "1 track");
    EXPECT_EQ(compareTipText({"Vocal"}, "Guitar", 2100.0f, 3000.0f, false, false),
              "Vocal and Guitar are both loud here, from 2.1 kHz to 3 kHz. Double-click adds a band.");
    EXPECT_TRUE(compareTipText({"Vocal"}, {}, 2100.0f, 3000.0f, true, false).contains("Vocal and this EQ"));
    EXPECT_TRUE(compareTipText({"Vocal"}, "Guitar", 2100.0f, 3000.0f, true, false).endsWith("Return adds a band."));
    EXPECT_FALSE(compareTipText({"Vocal"}, "Guitar", 2100.0f, 3000.0f, true, true).contains("adds a band"));
    EXPECT_TRUE(compareTipText({"A", "B", "C", "D", "E"}, "Guitar", 90.0f, 200.0f, false, false)
                    .startsWith("A, B, 3 more tracks and Guitar are all loud here"));
}

TEST(EQCompareLook, ATraceComesAndGoesOverTheHouseTime) {
    EQCompareLook look;
    synth::ListenFrame frame;
    synth::ListenedChannel vocal;
    vocal.id = "vocal";
    vocal.sounding = true;
    vocal.pointsDb.assign((size_t)EQCompareLook::kPoints, -30.0f);
    frame.edited = vocal;
    frame.compared = {vocal};
    const std::vector<EQCompareLook::Channel> one{{"vocal", juce::Colours::orange}};
    EXPECT_TRUE(look.step(&frame, one, {}, std::nullopt, 40.0, true));
    EXPECT_GT(look.traceAlpha("vocal"), 0.0f);
    EXPECT_LT(look.traceAlpha("vocal"), 1.0f) << "it does not pop in";
    look.step(&frame, one, {}, std::nullopt, 400.0, true);
    EXPECT_FLOAT_EQ(look.traceAlpha("vocal"), 1.0f);
    look.step(nullptr, {}, {}, std::nullopt, 40.0, true);
    EXPECT_GT(look.traceAlpha("vocal"), 0.0f) << "nor out";
    look.step(nullptr, {}, {}, std::nullopt, 400.0, true);
    look.step(nullptr, {}, {}, std::nullopt, 400.0, true);
    EXPECT_TRUE(look.isEmpty());

    look.step(&frame, one, {}, std::nullopt, 1.0, false);
    EXPECT_FLOAT_EQ(look.traceAlpha("vocal"), 1.0f) << "at once under Reduce Motion";
}

TEST(EQCompareLook, HarmonicsAreDrawnAsOneHillAtTheirOwnLevel) {
    std::vector<float> comb((size_t)EQCompareLook::kPoints, -80.0f);
    for (int i = 300; i <= 380; i += 10)
        comb[(size_t)i] = -20.0f;
    const auto hill = EQCompareLook::outlineOf(comb);
    for (int i = 300; i <= 380; ++i)
        EXPECT_NEAR(hill[(size_t)i], -20.0f, 0.01f) << "no gap at point " << i;
    EXPECT_FLOAT_EQ(hill[200], -80.0f) << "silence beside it stays silent";
    float steepest = 0.0f;
    for (size_t i = 1; i < hill.size(); ++i)
        steepest = std::max(steepest, std::abs(hill[i] - hill[i - 1]));
    EXPECT_LT(steepest, 15.0f) << "it rises over several points, from a floor 60 dB down";
}

TEST(EQCompareLook, FromTheThirdTrackTheLinesAreThinAndHaveNoFill) {
    EXPECT_FLOAT_EQ(EQCompareLook::lineWidthFor(2), 1.5f);
    EXPECT_GT(EQCompareLook::fillAlphaFor(2), 0.0f);
    EXPECT_FLOAT_EQ(EQCompareLook::lineWidthFor(3), 1.1f);
    EXPECT_FLOAT_EQ(EQCompareLook::fillAlphaFor(3), 0.0f);
}

TEST(EQCompareLook, ManyLinesStepBackToAReadableFloor) {
    EXPECT_GT(EQCompareLook::lineAlphaFor(1), EQCompareLook::lineAlphaFor(8));
    EXPECT_GE(EQCompareLook::lineAlphaFor(100), 0.4f);
}
