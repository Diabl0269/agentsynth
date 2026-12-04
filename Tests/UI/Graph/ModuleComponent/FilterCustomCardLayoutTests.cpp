// FilterCustomCardLayoutTests.cpp -- the Custom Filter card's layout (and the LFO's Custom morph section): Morph X and
// Morph Y as small knobs under Key Track in the Motion lane, no lower than the other lanes; Resonance Mode under the
// Shape lane's two columns; the card's width the same whether the morph map or the response picture shows; the Show
// Morph Map and Show Curve pills in their own row under Edit shapes, then the map, then the curve; and the Tab order
// through all of it.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyLanes.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include <algorithm>
#include <functional>
#include <map>

using namespace synth::ui;

namespace {

template <typename Module>
struct Rig {
    AudioEngine engine;
    Module* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit Rig(const char* choiceParam, int index, std::function<void(Module&)> prepare = {}) {
        module = new Module();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        if (prepare)
            prepare(*module);
        setChoice(choiceParam, index);
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
    }

    void setChoice(const char* paramId, int index) {
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, paramId)) = index;
        if (card != nullptr) {
            card->timerCallback(); // the card reads the type on its gated tick
            card->getCardBody()->flushPendingConditionUpdate();
        }
    }
    MorphShapesCard& morph() { return *card->getMorphCard(); }
    // The widget the card body built for `paramId` (a knob, a choice), or null.
    juce::Component* widget(const juce::String& paramId) {
        const auto& plan = card->getCardBody()->getPlan();
        const int index = plan.findParam(paramId);
        return index >= 0 ? plan.items[(size_t)index].widget : nullptr;
    }
    // The caption over `paramId`'s widget, which spans its lane cell.
    juce::Rectangle<int> caption(const juce::String& paramId) {
        const auto& plan = card->getCardBody()->getPlan();
        const int index = plan.findParam(paramId);
        auto* label = index >= 0 ? plan.items[(size_t)index].label : nullptr;
        return label != nullptr ? label->getBounds() : juce::Rectangle<int>();
    }
    juce::Rectangle<int> bounds(const juce::String& paramId) {
        auto* w = widget(paramId);
        return w != nullptr ? w->getBounds() : juce::Rectangle<int>();
    }
    juce::ToggleButton* toggleNamed(const juce::String& text) {
        for (auto* child : card->getChildren())
            if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
                if (toggle->getButtonText() == text || toggle->getTitle() == text)
                    return toggle;
        return nullptr;
    }
};

struct FilterRig : Rig<FilterModule> {
    explicit FilterRig(int type = FilterModule::kCustomTypeIndex)
        : Rig("filterType", type) {}
    void setType(int index) { setChoice("filterType", index); }
};

// Three shapes on the diagonal, so the map shows by default.
void threeShapes(LFOModule& lfo) {
    synth::LfoCustomShapes list;
    for (int i = 0; i < 3; ++i) {
        const float t = (float)i / 2.0f;
        list.shapes.push_back({"s" + juce::String(i),
                               synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                               {t * 0.8f + 0.1f, t * 0.8f + 0.1f}});
    }
    lfo.setCustomShapes(list);
}

struct LfoRig : Rig<LFOModule> {
    LfoRig()
        : Rig("shape", LFOModule::kCustomShapeIndex, threeShapes) {}
};

const juce::StringArray kBodyParams{"cutoff",   "resonance", "drive",  "shift", "depth", "resonanceMode",
                                    "keyTrack", "morphX",    "morphY", "mix",   "pan",   "outputLevel"};

} // namespace

TEST_F(ModuleComponentTest, CustomFilterMotionLaneStacksKeyTrackAndBothMorphKnobsInOneColumn) {
    FilterRig rig;
    const auto key = rig.bounds("keyTrack");
    const auto x = rig.bounds("morphX");
    const auto y = rig.bounds("morphY");
    for (const auto& id : {"keyTrack", "morphX", "morphY"})
        ASSERT_TRUE(rig.widget(id) != nullptr && rig.widget(id)->isVisible()) << id;
    EXPECT_EQ(x.getCentreX(), key.getCentreX()) << "one column";
    EXPECT_EQ(y.getCentreX(), key.getCentreX());
    EXPECT_GT(x.getY(), key.getBottom());
    EXPECT_GT(y.getY(), x.getBottom());
    EXPECT_EQ(key.getHeight(), rig.bounds("mix").getHeight()) << "drawn small, like the Out lane's knobs";

    int otherBottom = 0;
    for (const auto& id :
         {"cutoff", "resonance", "drive", "shift", "depth", "resonanceMode", "mix", "pan", "outputLevel"})
        otherBottom = std::max(otherBottom, rig.bounds(id).getBottom());
    EXPECT_LE(y.getBottom(), otherBottom) << "the Motion lane is no taller than the other lanes";
}

TEST_F(ModuleComponentTest, CustomFilterResonanceModeSitsUnderTheShapeColumnsBetweenThem) {
    FilterRig rig;
    const auto mode = rig.bounds("resonanceMode");
    ASSERT_FALSE(mode.isEmpty());
    EXPECT_GT(mode.getY(), rig.bounds("drive").getBottom()) << "under the first column";
    EXPECT_GT(mode.getY(), rig.bounds("depth").getBottom()) << "under the second column";
    EXPECT_GT(mode.getCentreX(), rig.bounds("resonance").getCentreX()) << "between the columns";
    EXPECT_LT(mode.getCentreX(), rig.bounds("shift").getCentreX());
    // The columns' cells are as wide as their captions, so the block runs from the first column's caption to the
    // second's.
    const int left = std::min(rig.caption("resonance").getX(), rig.caption("drive").getX());
    const int right = std::max(rig.caption("shift").getRight(), rig.caption("depth").getRight());
    EXPECT_NEAR(mode.getCentreX(), (left + right) / 2, 1) << "centred under both columns";
}

// Key Track and the whole lane grid stay put when the type changes: the band is the LP24 card's, and Key Track sits at
// the top of its lane in both.
TEST_F(ModuleComponentTest, CustomFilterLaneGridKeepsTheLadderBandAndKeyTrackStaysPut) {
    FilterRig rig(0);
    const auto keyLadder = rig.bounds("keyTrack");
    const auto outLadder = rig.bounds("outputLevel");
    // In LP24 the Morph knobs take no cell, so a Morph cable has no knob to land on (it goes to the gutter), never
    // the hidden knob's stale corner.
    EXPECT_FALSE(rig.card->getModTargetKnobAnchor(FilterModule::kMorphXCVChannel).has_value());
    rig.setType(FilterModule::kCustomTypeIndex);
    EXPECT_EQ(rig.bounds("keyTrack").getY(), keyLadder.getY()) << "Key Track does not jump on a type switch";
    const auto anchor = rig.card->getModTargetKnobAnchor(FilterModule::kMorphXCVChannel);
    ASSERT_TRUE(anchor.has_value());
    EXPECT_TRUE(rig.bounds("morphX").expanded(12).contains(anchor->roundToInt())) << "in Custom it lands on the knob";
    EXPECT_EQ(rig.bounds("outputLevel").getY(), outLadder.getY()) << "the band is the LP24 card's";
}

TEST_F(ModuleComponentTest, CustomFilterCardKeepsItsWidthAndItsKnobsWhenTheMapOrTheResponseToggles) {
    FilterRig rig;
    auto* response = rig.toggleNamed("Show Response");
    ASSERT_NE(response, nullptr);
    const int width = rig.card->getWidth();
    {
        FilterRig ladder(0);
        const int column = std::max(rig.caption("shift").getWidth(), rig.caption("depth").getWidth());
        EXPECT_LE(width - ladder.card->getWidth(), column + synth::cardbody::kLaneColumnGap + 4)
            << "Custom adds one Shape column and nothing else: Resonance Mode sits under the columns";
    }
    std::map<juce::String, int> knobX;
    for (const auto& id : kBodyParams)
        knobX[id] = rig.bounds(id).getX();
    for (const bool responseShown : {true, false})
        for (const bool mapShown : {false, true}) {
            SCOPED_TRACE(juce::String("response ") + (responseShown ? "on" : "off") + ", map " +
                         (mapShown ? "on" : "off"));
            response->setToggleState(responseShown, juce::sendNotificationSync);
            rig.morph().getToggle().setToggleState(mapShown, juce::sendNotificationSync);
            EXPECT_EQ(rig.card->getWidth(), width);
            EXPECT_TRUE(rig.widget("morphX")->isVisible());
            EXPECT_TRUE(rig.widget("morphY")->isVisible());
            for (const auto& id : kBodyParams)
                EXPECT_EQ(rig.bounds(id).getX(), knobX[id]) << id;
        }
}

TEST_F(ModuleComponentTest, CustomFilterPillsSitUnderEditShapesThenTheMapThenTheCurve) {
    FilterRig rig;
    auto& morph = rig.morph();
    const auto edit = morph.getEditButton().getBounds();
    const auto mapPill = morph.getToggle().getBounds();
    const auto curvePill = morph.getCurveToggle().getBounds();
    ASSERT_TRUE(morph.getToggle().isVisible());
    ASSERT_TRUE(morph.getCurveToggle().isVisible());
    EXPECT_GT(mapPill.getY(), edit.getBottom()) << "under Edit shapes, not in the mode row";
    EXPECT_GT(mapPill.getY(), rig.bounds("filterType").getBottom());
    EXPECT_EQ(curvePill.getY(), mapPill.getY()) << "one row";
    EXPECT_LT(mapPill.getRight(), curvePill.getX());
    const int rowCentre = (mapPill.getX() + curvePill.getRight()) / 2;
    EXPECT_NEAR(rowCentre, edit.getX() + (morph.getPickButton().getRight() - edit.getX()) / 2, 2) << "centred";
    EXPECT_GT(morph.getMap().getY(), curvePill.getBottom());
    EXPECT_GT(morph.getCurveView().getY(), morph.getMap().getBottom()) << "the map first, then the curve";
    EXPECT_TRUE(morph.getToggle().getTooltip().contains("under Edit shapes, above the curve"));
}

TEST_F(ModuleComponentTest, CustomFilterTabWalksShapeMotionOutThenTheMorphSection) {
    FilterRig rig;
    auto& morph = rig.morph();
    std::vector<juce::Component*> expected;
    for (const auto& id : {"resonance", "drive", "shift", "depth", "resonanceMode", "keyTrack", "morphX", "morphY",
                           "mix", "pan", "outputLevel"})
        expected.push_back(rig.widget(id));
    for (juce::Component* c :
         {static_cast<juce::Component*>(&morph.getEditButton()), static_cast<juce::Component*>(&morph.getPickButton()),
          static_cast<juce::Component*>(&morph.getToggle()), static_cast<juce::Component*>(&morph.getCurveToggle()),
          static_cast<juce::Component*>(&morph.getMap())})
        expected.push_back(c);
    // The curve view is a stop while it can edit: put the cursor on the "ah" dot (X 0.20, Y 0.25).
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.module, "morphX")) = 0.20f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.module, "morphY")) = 0.25f;
    rig.card->timerCallback();
    ASSERT_TRUE(morph.getCurveView().getWantsKeyboardFocus()) << "on a dot the curve view edits";
    expected.push_back(&morph.getCurveView());
    const auto stops = rig.card->getKeyboardControls();
    int last = -1;
    for (auto* want : expected) {
        ASSERT_NE(want, nullptr);
        const auto at = std::find_if(stops.begin(), stops.end(), [want](juce::Component* stop) {
            return stop == want || stop->isParentOf(want) || want->isParentOf(stop);
        });
        ASSERT_NE(at, stops.end()) << want->getTitle() << " is a Tab stop";
        const int index = (int)(at - stops.begin());
        EXPECT_GT(index, last) << want->getTitle() << " comes after the stop before it";
        last = index;
    }
}

TEST_F(ModuleComponentTest, LfoCustomPillSitsUnderEditShapesAndTheKnobsStayWithTheMap) {
    LfoRig rig;
    auto& morph = rig.morph();
    ASSERT_TRUE(morph.getMap().isVisible());
    EXPECT_GT(morph.getToggle().getY(), morph.getEditButton().getBottom());
    EXPECT_GT(morph.getMap().getY(), morph.getToggle().getBottom());
    EXPECT_TRUE(morph.getToggle().getTooltip().contains("under Edit shapes"));
    const int width = rig.card->getWidth();
    const auto x = rig.bounds("morphX");
    for (const bool mapShown : {false, true}) {
        morph.getToggle().setToggleState(mapShown, juce::sendNotificationSync);
        EXPECT_EQ(rig.card->getWidth(), width);
        EXPECT_TRUE(rig.widget("morphX")->isVisible());
        EXPECT_EQ(rig.bounds("morphX"), x);
    }
}
