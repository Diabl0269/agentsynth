// CardBodyFaceSourceTests.cpp
//
// A card body's parameter source is per item: a macro's face names a member node on each item, so two members of one
// type (both with a "cutoff") stay two items, each bound to its own processor's parameter, with its own conditions,
// and every per-control call to the host carries that item's node. Source/UI/Graph/CardBody/CardBodyPlan.cpp
// (forFace) and CardBody.cpp, on a plain host that is no module card.

#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyHost.h"
#include <gtest/gtest.h>
#include <map>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::CardBodyItem;

// A host that is a bare component and records which node each per-control call carried.
class RecordingHost final : public synth::CardBodyHost {
public:
    juce::Component component;
    std::vector<NodeID> bound, registered, gestures, sliders, combos, toggles;
    int updateLayoutCalls = 0;

    juce::Component& hostComponent() override { return component; }
    NodeID ownNode() const override { return NodeID(999); }
    void updateLayout() override { ++updateLayoutCalls; }
    bool updateLayoutGliding() override { return false; }
    void hostResized() override {}
    void moduleResized() override {}
    void moduleContentChanged() override {}
    void glideCableEnds() override {}
    void beginCableEndGlide(bool) override {}
    void syncPortAccessibility() override {}
    std::optional<int> parkedDotChannelAt(juce::Point<int>) const override { return std::nullopt; }
    bool refusesEdit() const override { return false; }
    void bindLearnableControl(juce::Component&, juce::RangedAudioParameter*, NodeID node, bool) override {
        bound.push_back(node);
    }
    void registerLearnable(juce::Component&, juce::RangedAudioParameter*, NodeID node) override {
        registered.push_back(node);
    }
    void listenToMouse(juce::Component&, NodeID, bool) override {}
    void wireKnobGestures(juce::Slider&, synth::ui::CardControlGestures&, juce::RangedAudioParameter*,
                          NodeID node) override {
        gestures.push_back(node);
    }
    void addSlider(juce::Slider&, juce::RangedAudioParameter&, juce::Label&, NodeID node) override {
        sliders.push_back(node);
    }
    void addCombo(juce::ComboBox&, juce::RangedAudioParameter&, juce::Label&, NodeID node) override {
        combos.push_back(node);
    }
    void addComboCaption(juce::Label&, NodeID) override {}
    void addToggle(juce::ToggleButton&, NodeID node) override { toggles.push_back(node); }
    void polyPillClicked(NodeID, bool) override {}
    void toggleMacroPolarity(NodeID, int) override {}
};

// Two filters (same parameter ids) and an LFO in a real graph, named "a", "b" and "c" as a face's layout names them.
struct Members {
    juce::AudioProcessorGraph graph;
    std::map<juce::String, NodeID> ids;

    Members() {
        ids["a"] = graph.addNode(std::make_unique<FilterModule>())->nodeID;
        ids["b"] = graph.addNode(std::make_unique<FilterModule>())->nodeID;
        ids["c"] = graph.addNode(std::make_unique<LFOModule>())->nodeID;
    }

    juce::AudioProcessor* processor(const juce::String& name) {
        auto* node = graph.getNodeForId(ids[name]);
        return node != nullptr ? node->getProcessor() : nullptr;
    }

    synth::FaceParamResolver resolver() {
        return [this](const juce::String& node, const juce::String& paramId) {
            synth::FaceParam out;
            const auto found = ids.find(node);
            if (found == ids.end())
                return out;
            out.module = processor(node);
            out.node = found->second;
            out.param = out.module != nullptr
                            ? dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(out.module, paramId))
                            : nullptr;
            return out;
        };
    }
};

synth::CardParamItem faceItem(const juce::String& node, const juce::String& paramId) {
    synth::CardParamItem item;
    item.node = node;
    item.paramId = paramId;
    return item;
}

synth::CardLayout faceLayout(std::vector<synth::CardParamItem> items) {
    synth::CardSection section;
    section.id = "main";
    section.columns = 3;
    for (auto& item : items)
        section.items.emplace_back(std::move(item));
    synth::CardLayout layout;
    layout.sections = {section};
    return layout;
}

void setPlain(juce::RangedAudioParameter& param, float plain) {
    param.setValueNotifyingHost(param.convertTo0to1(plain));
}

} // namespace

TEST(CardBodyFaceSource, ItemsBindToTheirOwnMembersParameterEvenWhenIdsAreShared) {
    Members members;
    const auto layout = faceLayout(
        {faceItem("a", "cutoff"), faceItem("b", "cutoff"), faceItem("a", "resonance"), faceItem("c", "shape")});
    const auto plan = synth::CardBodyPlan::forFace(layout, members.resolver());
    ASSERT_EQ(plan.items.size(), 4u);
    EXPECT_TRUE(plan.face);

    const int a = plan.findParam("cutoff", "a");
    const int b = plan.findParam("cutoff", "b");
    ASSERT_GE(a, 0);
    ASSERT_GE(b, 0);
    EXPECT_NE(a, b);
    EXPECT_EQ(plan.items[(size_t)a].param, findParameterByID(members.processor("a"), "cutoff"));
    EXPECT_EQ(plan.items[(size_t)b].param, findParameterByID(members.processor("b"), "cutoff"));
    EXPECT_NE(plan.items[(size_t)a].param, plan.items[(size_t)b].param);
    EXPECT_EQ(plan.items[(size_t)a].module, members.processor("a"));
    EXPECT_EQ(plan.items[(size_t)b].module, members.processor("b"));
    EXPECT_EQ(plan.items[(size_t)b].node, members.ids["b"]);

    const int shape = plan.findParam("shape", "c");
    ASSERT_GE(shape, 0);
    EXPECT_EQ(plan.items[(size_t)shape].module, members.processor("c"));
    EXPECT_EQ(plan.items[(size_t)shape].kind, CardBodyItem::Kind::Choice);
    EXPECT_TRUE(plan.more.empty());
    for (const auto& item : plan.items)
        EXPECT_GE(item.section, 0) << "every resolved item is placed";
}

TEST(CardBodyFaceSource, AnUnknownNodeParameterOrRepeatIsDroppedNeverACrash) {
    Members members;
    const auto layout = faceLayout({faceItem("a", "cutoff"), faceItem("nope", "cutoff"), faceItem("a", "noSuchParam"),
                                    faceItem("a", "cutoff"), faceItem("b", "resonance")});
    const auto plan = synth::CardBodyPlan::forFace(layout, members.resolver());
    ASSERT_EQ(plan.items.size(), 2u);
    EXPECT_GE(plan.findParam("cutoff", "a"), 0);
    EXPECT_GE(plan.findParam("resonance", "b"), 0);
    EXPECT_LT(plan.findParam("cutoff", "nope"), 0);

    EXPECT_TRUE(synth::CardBodyPlan::forFace(layout, {}).items.empty()) << "no resolver, no items";
    EXPECT_TRUE(synth::CardBodyPlan::forFace({}, members.resolver()).items.empty());
}

TEST(CardBodyFaceSource, AFaceBodyBuildsWidgetsAndMovingOneMovesOnlyItsMember) {
    Members members;
    auto host = std::make_unique<RecordingHost>();
    auto* recorded = host.get();
    synth::CardBody body(std::move(host),
                         faceLayout({faceItem("a", "cutoff"), faceItem("b", "cutoff"), faceItem("a", "filterType"),
                                     faceItem("b", "poly"), faceItem("c", "shape")}),
                         members.resolver());
    body.createParameterWidgets();

    for (const auto& item : body.getPlan().items) {
        EXPECT_NE(item.widget, nullptr) << item.param->paramID.toStdString();
        EXPECT_EQ(item.widget->getParentComponent(), &recorded->component);
    }
    EXPECT_EQ(recorded->bound.size(), 5u);
    EXPECT_EQ(recorded->gestures, (std::vector<NodeID>{members.ids["a"], members.ids["b"]}));
    EXPECT_EQ(recorded->sliders, (std::vector<NodeID>{members.ids["a"], members.ids["b"]}));
    EXPECT_EQ(recorded->combos, (std::vector<NodeID>{members.ids["a"], members.ids["c"]}));
    EXPECT_EQ(recorded->toggles, (std::vector<NodeID>{members.ids["b"]}));
    for (const auto& node : recorded->bound)
        EXPECT_NE(node, NodeID(999)) << "an item's own node, never the host's";

    auto* cutoffA = findParameterByID(members.processor("a"), "cutoff");
    auto* cutoffB = findParameterByID(members.processor("b"), "cutoff");
    const float untouchedB = cutoffB->getValue();
    auto* knobA = dynamic_cast<juce::Slider*>(body.findWidget("cutoff", "a"));
    ASSERT_NE(knobA, nullptr);
    knobA->setValue(knobA->getMaximum(), juce::sendNotificationSync);
    EXPECT_NEAR(cutoffA->getValue(), 1.0f, 1.0e-4f);
    EXPECT_FLOAT_EQ(cutoffB->getValue(), untouchedB);

    auto* knobB = dynamic_cast<juce::Slider*>(body.findWidget("cutoff", "b"));
    ASSERT_NE(knobB, nullptr);
    EXPECT_NE(knobA, knobB);
    knobB->setValue(knobB->getMinimum(), juce::sendNotificationSync);
    EXPECT_NEAR(cutoffB->getValue(), 0.0f, 1.0e-4f);
    EXPECT_NEAR(cutoffA->getValue(), 1.0f, 1.0e-4f) << "the other member keeps its value";

    const auto g = synth::cardbody::BodyGeometry::forCardWidth(280);
    const int measured = body.layout(0, g, false);
    EXPECT_GT(measured, 0);
    EXPECT_EQ(body.layout(0, g, true), measured) << "measure and apply agree on a face";
}

TEST(CardBodyFaceSource, AnItemsConditionReadsItsOwnMembersProcessor) {
    Members members;
    auto condition = faceItem("a", "cutoff");
    condition.when = synth::CardCondition{"filterType", {"LPF24"}, synth::CardConditionEffect::Dim};
    auto conditionB = condition;
    conditionB.node = "b";
    auto layout = faceLayout({condition, conditionB});

    auto* typeB = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(members.processor("b"), "filterType"));
    ASSERT_NE(typeB, nullptr);
    setPlain(*typeB, 6.0f); // Notch: the condition fails for b only

    synth::CardBody body(std::make_unique<RecordingHost>(), layout, members.resolver());
    const auto& plan = body.getPlan();
    const int a = plan.findParam("cutoff", "a");
    const int b = plan.findParam("cutoff", "b");
    ASSERT_GE(a, 0);
    ASSERT_GE(b, 0);
    EXPECT_FALSE(plan.items[(size_t)a].dimmed) << "member a still holds LPF24";
    EXPECT_TRUE(plan.items[(size_t)b].dimmed);

    body.createParameterWidgets();
    const auto watched = plan.watchedParameters();
    EXPECT_EQ(watched.size(), 2u);
    EXPECT_NE(std::find(watched.begin(), watched.end(), findParameterByID(members.processor("a"), "filterType")),
              watched.end());
    EXPECT_NE(std::find(watched.begin(), watched.end(), typeB), watched.end());

    // A flip on member a re-reads: a dims, b was already dimmed.
    auto* typeA = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(members.processor("a"), "filterType"));
    setPlain(*typeA, 6.0f);
    body.flushPendingConditionUpdate();
    EXPECT_TRUE(body.getPlan().items[(size_t)a].dimmed);
    setPlain(*typeB, 0.0f);
    body.flushPendingConditionUpdate();
    EXPECT_FALSE(body.getPlan().items[(size_t)b].dimmed);
    EXPECT_TRUE(body.getPlan().items[(size_t)a].dimmed) << "b's flip never touches a";
}
