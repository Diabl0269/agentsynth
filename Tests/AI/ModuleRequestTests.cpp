// ModuleRequestTests.cpp
//
// The edit plan's "module" request (Source/AI/ModuleRequest.h, docs/ai/patch-format.md#the-module-request): the shape
// gate refuses every rule it holds and reads a valid request; the plan card's sentence counts modules and controls.

#include "AI/ModuleRequest.h"
#include <gtest/gtest.h>

namespace {

const std::set<juce::uint32> kPatchIdsMR{901, 902, 903};

juce::var parseMR(const juce::String& json) {
    const auto value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << json;
    return value;
}

// A valid request; `face` and `members` swap in a part to break.
juce::String requestMR(const juce::String& members = "[901, 902, 903]",
                       const juce::String& face = R"({"width": 1.5, "rows": [
                         {"title": "Tone", "items": [{"node": 902, "param": "cutoff", "label": "Cutoff"}]},
                         {"title": "Wobble", "items": [{"node": 903, "param": "level", "label": "Wobble"},
                                                       {"node": 903, "param": "rateSync", "widget": "choice"}]}]})",
                       const juce::String& name = "\"Wobble Bass\"") {
    return R"({"name": )" + name + R"(, "members": )" + members + R"(, "face": )" + face + "}";
}

juce::String refusalMR(const juce::String& json) {
    synth::ModuleRequest out;
    return synth::readModuleRequest(parseMR(json), kPatchIdsMR, out);
}

juce::String faceWithItemsMR(const juce::String& items) { return R"({"rows": [{"items": [)" + items + "]}]}"; }

juce::String repeatedMR(const juce::String& part, int count) {
    juce::StringArray parts;
    for (int i = 0; i < count; ++i)
        parts.add(part);
    return parts.joinIntoString(", ");
}

} // namespace

TEST(ModuleRequest, AValidRequestIsReadInOrder) {
    synth::ModuleRequest out;
    ASSERT_EQ(synth::readModuleRequest(parseMR(requestMR()), kPatchIdsMR, out), "");
    EXPECT_EQ(out.name, "Wobble Bass");
    EXPECT_EQ(out.members, (std::vector<juce::uint32>{901, 902, 903}));
    EXPECT_EQ(out.width, 1.5);
    ASSERT_EQ(out.rows.size(), 2u);
    EXPECT_EQ(out.rows[0].title, juce::String("Tone"));
    EXPECT_EQ(out.rows[1].controls[1].param, "rateSync");
    EXPECT_EQ(out.rows[1].controls[1].widget, synth::CardWidget::Choice);
    EXPECT_FALSE(out.rows[1].controls[1].label.has_value());
    EXPECT_EQ(out.controlCount(), 3);
}

TEST(ModuleRequest, TheWidthDefaultsToOneColumn) {
    synth::ModuleRequest out;
    ASSERT_EQ(
        synth::readModuleRequest(
            parseMR(requestMR("[901, 902]", faceWithItemsMR(R"({"node": 902, "param": "cutoff"})"))), kPatchIdsMR, out),
        "");
    EXPECT_EQ(out.width, 1.0);
}

TEST(ModuleRequest, TheShapeIsRefused) {
    EXPECT_NE(refusalMR("[]"), "");
    EXPECT_TRUE(refusalMR(R"({"name": "A", "members": [901, 902], "face": {"rows": []}, "macros": []})")
                    .contains("unknown field \"macros\""));
    EXPECT_TRUE(refusalMR(R"({"members": [901, 902], "face": {"rows": []}})").contains("needs a \"name\""));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", "{}", "\"\"")).contains("non-empty"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", "{}", "\"" + juce::String::repeatedString("x", 41) + "\""))
                    .contains("longer than 40"));
}

TEST(ModuleRequest, MembersMustBeSeveralNodesThisPatchCreates) {
    EXPECT_TRUE(refusalMR(R"({"name": "A", "face": {}})").contains("\"members\" array"));
    EXPECT_TRUE(refusalMR(requestMR("[]")).contains("at least 2"));
    EXPECT_TRUE(refusalMR(requestMR("[901]")).contains("at least 2"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 7]")).contains("does not create"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 901]")).contains("twice"));
    EXPECT_TRUE(refusalMR(requestMR("[901, \"902\"]")).contains("integer node ids"));
    EXPECT_TRUE(refusalMR(requestMR("[" + repeatedMR("901", 33) + "]")).contains("more than 32"));
}

TEST(ModuleRequest, TheFaceKeepsItsBounds) {
    const auto ok = juce::String(R"({"node": 902, "param": "cutoff"})");
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", "[]")).contains("\"face\" object"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", R"({"rows": [], "x": 1})")).contains("unknown field \"x\""));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", R"({"width": 3, "rows": []})")).contains("1, 1.5, 2 or 2.5"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", R"({"rows": []})")).contains("non-empty array"));
    EXPECT_TRUE(
        refusalMR(requestMR("[901, 902, 903]", R"({"rows": [{"title": "A"}]})")).contains("non-empty \"items\""));
    EXPECT_TRUE(
        refusalMR(requestMR("[901, 902, 903]", R"({"rows": [)" + repeatedMR(R"({"items": [)" + ok + "]}", 17) + "]}"))
            .contains("more than 16 rows"));
    EXPECT_TRUE(refusalMR(requestMR("[901, 902, 903]", faceWithItemsMR(repeatedMR(ok, 97)))).contains("more than 96"));
    EXPECT_TRUE(
        refusalMR(requestMR("[901, 902, 903]", R"({"rows": [{"title": ")" + juce::String::repeatedString("t", 41) +
                                                   R"(", "items": [)" + ok + "]}]}"))
            .contains("longer than 40"));
}

TEST(ModuleRequest, EveryControlNamesAMemberAndAKnownWidget) {
    const auto face = [](const juce::String& item) { return requestMR("[901, 902]", faceWithItemsMR(item)); };
    EXPECT_TRUE(refusalMR(face(R"({"node": 903, "param": "level"})")).contains("not one of its members"));
    EXPECT_TRUE(refusalMR(face(R"({"param": "cutoff"})")).contains("needs \"node\""));
    EXPECT_TRUE(refusalMR(face(R"({"node": 902})")).contains("needs \"param\""));
    EXPECT_TRUE(refusalMR(face(R"({"node": 902, "param": "cutoff", "widget": "xyPad"})")).contains("must be one of"));
    EXPECT_TRUE(refusalMR(face(R"({"node": 902, "param": "cutoff", "x": 10})")).contains("unknown field \"x\""));
    EXPECT_TRUE(refusalMR(face(R"({"node": 902, "param": "cutoff", "label": ")" +
                               juce::String::repeatedString("l", 41) + "\"}"))
                    .contains("longer than 40"));
    EXPECT_TRUE(refusalMR(face("7")).contains("must be an object"));
}

TEST(ModuleRequest, ThePlanCardCountsModulesAndControls) {
    synth::ResolvedModule module;
    module.name = "Wobble Bass";
    module.members.resize(3);
    module.controlCount = 3;
    EXPECT_EQ(synth::describeModule(module),
              "Adds a custom module \"Wobble Bass\" with 3 modules and 3 controls on its face");
    module.controlCount = 1;
    EXPECT_EQ(synth::describeModule(module),
              "Adds a custom module \"Wobble Bass\" with 3 modules and 1 control on its face");
}
