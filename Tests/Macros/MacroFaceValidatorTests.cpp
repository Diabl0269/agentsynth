// MacroFaceValidatorTests.cpp
// validateMacroFace, the gate every face from a file or the assistant passes: what it refuses and what it lets
// through, and macroFaceParamsInGraph answering the paramIds of a live built-in module node.

#include "MacroFace.h"
#include "Modules/MacroInletModule.h"
#include "Modules/OscillatorModule.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

using synth::CardParamItem;
using synth::CardSection;
using synth::CardViewItem;
using synth::MacroFace;

namespace {

CardParamItem paramItem(const juce::String& node, const juce::String& paramId) {
    CardParamItem item;
    item.paramId = paramId;
    item.node = node;
    return item;
}

/** A face with one section holding `item`. */
MacroFace faceWith(CardParamItem item) {
    MacroFace face;
    CardSection s;
    s.id = "main";
    s.items.emplace_back(std::move(item));
    face.layout.sections.push_back(std::move(s));
    return face;
}

struct Fixture {
    std::set<juce::String> nodes{"osc", "port", "hosted"};
    synth::MacroFaceParamLookup paramsOf = [](const juce::String& node) -> std::optional<juce::StringArray> {
        if (node == "osc")
            return juce::StringArray{"cutoff", "mix", "res"};
        return std::nullopt; // a port or a hosted plugin
    };

    juce::String check(const MacroFace& face) const { return synth::validateMacroFace(face, nodes, paramsOf); }
};

} // namespace

TEST(MacroFaceValidator, AValidFacePasses) {
    Fixture f;
    auto item = paramItem("osc", "cutoff");
    item.label = "Brightness";
    item.yParamId = "mix";
    item.when = synth::CardCondition{"res", {"x"}, synth::CardConditionEffect::Dim};
    auto face = faceWith(item);
    face.widthStep = 2.5;
    face.layout.sections[0].title = "Tone";
    EXPECT_EQ(f.check(face), juce::String());
}

TEST(MacroFaceValidator, RefusesAnItemWhoseNodeIsNotInTheFaceNodes) {
    Fixture f;
    EXPECT_NE(f.check(faceWith(paramItem("elsewhere", "cutoff"))), juce::String());
}

TEST(MacroFaceValidator, RefusesANodeThatCannotBeShownOnAFace) {
    Fixture f;
    EXPECT_NE(f.check(faceWith(paramItem("port", "level"))), juce::String());
    EXPECT_NE(f.check(faceWith(paramItem("hosted", "level"))), juce::String());
}

TEST(MacroFaceValidator, RefusesAnItemWithNoNode) {
    Fixture f;
    auto item = paramItem("osc", "cutoff");
    item.node.reset();
    EXPECT_NE(f.check(faceWith(item)), juce::String());
}

TEST(MacroFaceValidator, RefusesUnknownParamIds) {
    Fixture f;
    EXPECT_NE(f.check(faceWith(paramItem("osc", "nope"))), juce::String());

    auto pad = paramItem("osc", "cutoff");
    pad.yParamId = "nope";
    EXPECT_NE(f.check(faceWith(pad)), juce::String());

    auto conditional = paramItem("osc", "cutoff");
    conditional.when = synth::CardCondition{"nope", {"x"}, synth::CardConditionEffect::Show};
    EXPECT_NE(f.check(faceWith(conditional)), juce::String());
}

TEST(MacroFaceValidator, RefusesTextOverFortyCharacters) {
    Fixture f;
    auto labelled = paramItem("osc", "cutoff");
    labelled.label = juce::String::repeatedString("x", 41);
    EXPECT_NE(f.check(faceWith(labelled)), juce::String());
    labelled.label = juce::String::repeatedString("x", 40);
    EXPECT_EQ(f.check(faceWith(labelled)), juce::String()) << "40 is the limit, so 40 passes";

    auto titled = faceWith(paramItem("osc", "cutoff"));
    titled.layout.sections[0].title = juce::String::repeatedString("x", 41);
    EXPECT_NE(f.check(titled), juce::String());
}

TEST(MacroFaceValidator, RefusesASectionIdOver32Characters) {
    Fixture f;
    auto face = faceWith(paramItem("osc", "cutoff"));
    face.layout.sections[0].id = juce::String::repeatedString("x", 33);
    EXPECT_NE(f.check(face), juce::String());
}

TEST(MacroFaceValidator, RefusesTooManyItemsOrSections) {
    Fixture f;
    auto manyItems = faceWith(paramItem("osc", "cutoff"));
    for (int i = 0; i < 96; ++i) // 97 in all
        manyItems.layout.sections[0].items.emplace_back(paramItem("osc", "mix"));
    EXPECT_NE(f.check(manyItems), juce::String());
    manyItems.layout.sections[0].items.pop_back();
    EXPECT_EQ(f.check(manyItems), juce::String()) << "96 is the limit";

    MacroFace manySections;
    for (int i = 0; i < 17; ++i) {
        CardSection s;
        s.id = "s" + juce::String(i);
        manySections.layout.sections.push_back(s);
    }
    EXPECT_NE(f.check(manySections), juce::String());
    manySections.layout.sections.pop_back();
    EXPECT_EQ(f.check(manySections), juce::String());
}

TEST(MacroFaceValidator, RefusesViewsSectionConditionsBadWidthAndHiddenParams) {
    Fixture f;

    auto view = faceWith(paramItem("osc", "cutoff"));
    view.layout.sections[0].items.emplace_back(CardViewItem{});
    EXPECT_NE(f.check(view), juce::String());

    auto conditional = faceWith(paramItem("osc", "cutoff"));
    conditional.layout.sections[0].visibleWhen = synth::CardCondition{"res", {"x"}, synth::CardConditionEffect::Show};
    EXPECT_NE(f.check(conditional), juce::String());

    auto wide = faceWith(paramItem("osc", "cutoff"));
    wide.widthStep = 3.0;
    EXPECT_NE(f.check(wide), juce::String());

    auto hidden = faceWith(paramItem("osc", "cutoff"));
    hidden.layout.hidden.add("mix");
    EXPECT_NE(f.check(hidden), juce::String());
}

TEST(MacroFaceValidator, ParamsInGraphAnswerBuiltInModulesOnly) {
    juce::AudioProcessorGraph graph;
    auto osc = graph.addNode(std::make_unique<OscillatorModule>());
    osc->properties.set("uuid", "osc-uuid");
    auto inlet = graph.addNode(std::make_unique<MacroInletModule>());
    inlet->properties.set("uuid", "inlet-uuid");

    const auto paramsOf = synth::macroFaceParamsInGraph(graph);

    const auto oscParams = paramsOf("osc-uuid");
    ASSERT_TRUE(oscParams.has_value());
    EXPECT_GT(oscParams->size(), 0);
    for (auto* param : osc->getProcessor()->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            EXPECT_TRUE(oscParams->contains(withId->paramID));

    EXPECT_FALSE(paramsOf("inlet-uuid").has_value()) << "a macro port node has no face parameters";
    EXPECT_FALSE(paramsOf("unknown-uuid").has_value());
}
