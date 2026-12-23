// Concern: the plain name each kind of undo step gets in the Undo History (AppUndoManagerStepLabels.cpp), worked out
// from the before and after documents: every kind names what it did, and the encoded transaction name round-trips.
#include "AppUndoManagerStepLabels.h"
#include "Transport/TransportDoc.h"
#include <gtest/gtest.h>

namespace {

juce::var json(const char* text) { return juce::JSON::parse(juce::String(text)); }

juce::String graphLabel(const char* before, const char* after) {
    return undo_label::forGraph(json(before), json(after), nullptr).text;
}
juce::String timelineLabel(const char* before, const char* after) {
    return undo_label::forTimeline(json(before), json(after)).text;
}
juce::String macroLabel(const char* before, const char* after) {
    return undo_label::forMacros(json(before), json(after)).text;
}

const char* kOneNode =
    R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Osc","params":{"fine":0.5},"position":{"x":0,"y":0}}],
        "connections":[],"modulations":[]})";

} // namespace

TEST(UndoStepLabels, GraphStepsNameWhatChanged) {
    EXPECT_EQ(graphLabel(R"({"nodes":[],"connections":[],"modulations":[]})", kOneNode), "Add module");
    EXPECT_EQ(graphLabel(kOneNode, R"({"nodes":[],"connections":[],"modulations":[]})"), "Delete module");
    EXPECT_EQ(graphLabel(kOneNode, R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Osc",
        "params":{"fine":0.5},"position":{"x":40,"y":0}}],"connections":[],"modulations":[]})"),
              "Move module");
    EXPECT_EQ(graphLabel(kOneNode, R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Lead",
        "params":{"fine":0.5},"position":{"x":0,"y":0}}],"connections":[],"modulations":[]})"),
              "Rename module");
    EXPECT_TRUE(graphLabel(kOneNode, R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Osc",
        "params":{"fine":0.7},"position":{"x":0,"y":0}}],"connections":[],"modulations":[]})")
                    .startsWith("Change"));
    EXPECT_EQ(graphLabel(kOneNode, R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Osc",
        "params":{"fine":0.5},"position":{"x":0,"y":0}}],"connections":[{"src":1,"dst":2}],"modulations":[]})"),
              "Connect cable");
    EXPECT_EQ(graphLabel(kOneNode, R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator","displayName":"Osc",
        "params":{"fine":0.5},"position":{"x":0,"y":0}}],"connections":[],"modulations":[{"src":1,"amount":1}]})"),
              "Add modulation");
}

TEST(UndoStepLabels, AChannelsMuteAndSoloReadAsTheButtonsSay) {
    const char* strip = R"({"nodes":[{"id":2,"uuid":"s","type":"ChannelStrip","displayName":"Audio 1",
        "params":{"muted":0},"state":{"solo":false},"position":{"x":0,"y":0}}],"connections":[],"modulations":[]})";
    const auto muted = undo_label::forGraph(json(strip), json(R"({"nodes":[{"id":2,"uuid":"s","type":"ChannelStrip",
        "displayName":"Audio 1","params":{"muted":1},"state":{"solo":false},"position":{"x":0,"y":0}}],
        "connections":[],"modulations":[]})"),
                                            nullptr);
    EXPECT_EQ(muted.text, "Mute channel");
    EXPECT_EQ(muted.detail, "Audio 1");
    EXPECT_EQ(graphLabel(strip, R"({"nodes":[{"id":2,"uuid":"s","type":"ChannelStrip","displayName":"Audio 1",
        "params":{"muted":0},"state":{"solo":true},"position":{"x":0,"y":0}}],"connections":[],"modulations":[]})"),
              "Solo channel");
}

TEST(UndoStepLabels, ADeletedModuleNamesIt) {
    const auto label =
        undo_label::forGraph(json(kOneNode), json(R"({"nodes":[],"connections":[],"modulations":[]})"), nullptr);
    EXPECT_EQ(label.detail, "Osc");
}

TEST(UndoStepLabels, TimelineStepsNameWhatChanged) {
    const char* one = R"({"tracks":[{"id":1,"name":"Bass","muted":false,"soloed":false,"armed":false,"clips":[],
        "lanes":[]}],"markers":[]})";
    EXPECT_EQ(timelineLabel(R"({"tracks":[],"markers":[]})", one), "Add track");
    EXPECT_EQ(timelineLabel(one, R"({"tracks":[],"markers":[]})"), "Delete track");
    EXPECT_EQ(timelineLabel(one, R"({"tracks":[{"id":1,"name":"Bass","muted":true,"soloed":false,"armed":false,
        "clips":[],"lanes":[]}],"markers":[]})"),
              "Mute track");
    EXPECT_EQ(timelineLabel(one, R"({"tracks":[{"id":1,"name":"Bass","muted":false,"soloed":false,"armed":false,
        "clips":[{"id":7,"startBeat":0,"lengthBeats":4,"notes":[]}],"lanes":[]}],"markers":[]})"),
              "Add clip");
    EXPECT_EQ(timelineLabel(one, R"({"tracks":[{"id":1,"name":"Bass","muted":false,"soloed":false,"armed":false,
        "clips":[],"lanes":[]}],"markers":[{"id":3,"beat":8}]})"),
              "Add marker");
    const char* clip = R"({"tracks":[{"id":1,"name":"Bass","clips":[{"id":7,"startBeat":0,"lengthBeats":4,
        "notes":[]}],"lanes":[]}],"markers":[]})";
    EXPECT_EQ(timelineLabel(clip, R"({"tracks":[{"id":1,"name":"Bass","clips":[{"id":7,"startBeat":4,
        "lengthBeats":4,"notes":[]}],"lanes":[]}],"markers":[]})"),
              "Move clip");
    EXPECT_TRUE(timelineLabel(clip, R"({"tracks":[{"id":1,"name":"Bass","clips":[{"id":7,"startBeat":0,
        "lengthBeats":4,"notes":[{"pitch":60}]}],"lanes":[]}],"markers":[]})")
                    .startsWith("Add note"));
}

TEST(UndoStepLabels, MacroStepsNameWhatChanged) {
    const char* one = R"([{"id":"m1","name":"Drums","collapsed":false,"members":["a"]}])";
    EXPECT_EQ(macroLabel("[]", one), "Group into macro");
    EXPECT_EQ(macroLabel(one, "[]"), "Ungroup macro");
    EXPECT_EQ(macroLabel(one, R"([{"id":"m1","name":"Drums","collapsed":true,"members":["a"]}])"), "Collapse macro");
    EXPECT_EQ(macroLabel(one, R"([{"id":"m1","name":"Kit","collapsed":false,"members":["a"]}])"), "Rename macro");
}

TEST(UndoStepLabels, TransportStepsNameWhatChanged) {
    synth::TransportDoc before, after;
    after.bpm = 128.0;
    EXPECT_EQ(undo_label::forTransport(before, after).text, "Change tempo");
    after = before;
    after.loopEnabled = true;
    EXPECT_TRUE(undo_label::forTransport(before, after).text.isNotEmpty());
    after = before;
    after.timeSigNumerator = 3;
    EXPECT_EQ(undo_label::forTransport(before, after).text, "Change time signature");
}

TEST(UndoStepLabels, AnythingElseStillGetsAName) {
    EXPECT_TRUE(graphLabel("{}", "{}").isNotEmpty());
    EXPECT_TRUE(timelineLabel("{}", "{}").isNotEmpty());
    EXPECT_TRUE(macroLabel("[]", "[]").isNotEmpty());
    EXPECT_TRUE(undo_label::forTransport({}, {}).text.isNotEmpty());
}

TEST(UndoStepLabels, TheTransactionNameRoundTripsAndAForeignNameIsItsOwnLabel) {
    undo_label::StepLabel label{"Move clip", "Bass", undo_label::kMove}, read;
    int id = 0;
    ASSERT_TRUE(undo_label::decode(undo_label::encode(label, 42), read, id));
    EXPECT_EQ(read.text, "Move clip");
    EXPECT_EQ(read.detail, "Bass");
    EXPECT_EQ(read.weight, undo_label::kMove);
    EXPECT_EQ(id, 42);

    EXPECT_FALSE(undo_label::decode("AI patch", read, id));
    EXPECT_EQ(read.text, "AI patch");
}
