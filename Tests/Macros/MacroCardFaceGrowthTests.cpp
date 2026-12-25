// A folded macro card whose front gets a row while it is on screen
// (docs/layout/macro-fold-motion.md#a-face-that-gets-a-row): the card glides to its new height with the new knobs
// growing in, an undo glides it back, the neighbours are given their room once, and any other change of a front, or
// Reduce Motion, shows the new face at once. Also the tooltip that says which module a face control belongs to. Stepped
// with the motion's test seam (no VBlank headless).

#include "../UI/Layout/UndoGlideSurfaces.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFace.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardFaceGrowth.h"
#include <gtest/gtest.h>

namespace macro_card_face_growth_tests {

using NodeID = juce::AudioProcessorGraph::NodeID;

struct Motion {
    explicit Motion(synth::ui::AnimationMode mode = synth::ui::AnimationMode::full, bool reduced = false) {
        synth::ui::setAnimationMode(mode);
        synth::ui::setReducedMotionForTest(reduced);
    }
    ~Motion() {
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
};

struct Rig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    juce::String macroId, filterUuid;
    NodeID below;

    Rig() {
        undo.setGraphEditor(&editor);
        editor.setSize(1600, 1200);
        const auto osc = add(std::make_unique<OscillatorModule>(), 100, 100);
        const auto filter = add(std::make_unique<FilterModule>(), 500, 100);
        filterUuid = engine.getGraph().getNodeForId(filter)->properties["uuid"].toString();
        editor.setSelectedNodes({osc, filter});
        macroId = editor.getMacroController().groupSelectionIntoMacro();
        editor.getMacroController().setMacroFace(macroId, face({"cutoff"}), true);
        editor.getMacroController().setMacroCollapsed(macroId, true);
        const auto bounds = card().getBounds();
        below = add(std::make_unique<FilterModule>(), bounds.getX(), bounds.getBottom() + 12);
        card().faceGrowthForTest().setAnimateOffScreenForTest(true);
    }
    NodeID add(std::unique_ptr<juce::AudioProcessor> processor, int x, int y) {
        auto node = engine.getGraph().addNode(std::move(processor));
        node->properties.set("x", x);
        node->properties.set("y", y);
        node->properties.set("uuid", juce::Uuid().toDashedString());
        editor.updateComponents();
        return node->nodeID;
    }
    // One section for each list of the filter's controls.
    synth::MacroFace face(std::initializer_list<const char*> first, std::initializer_list<const char*> second = {}) {
        synth::MacroFace out;
        out.layout.version = synth::CardLayout::kCurrentVersion;
        for (const auto& params : {first, second}) {
            if (params.size() == 0)
                continue;
            synth::CardSection section;
            section.id = "s" + juce::String((int)out.layout.sections.size());
            section.title = juce::String("Row");
            for (const char* id : params) {
                synth::CardParamItem item;
                item.paramId = id;
                item.node = filterUuid;
                section.items.emplace_back(item);
            }
            out.layout.sections.push_back(section);
        }
        return out;
    }
    MacroCardComponent& card() { return *editor.getMacroController().getMacroCard(macroId); }
    synth::MacroCardFaceGrowth& growth() { return card().faceGrowthForTest(); }
    void apply(const synth::MacroFace& wanted) {
        undo.recordGraphAndMacroChange(engine.getGraph(), editor.getMacros(), [&] {
            editor.getMacroController().applyQuickControls(macroId, "Keys", {}, wanted);
        });
    }
    int belowY() { return (int)engine.getGraph().getNodeForId(below)->properties["y"]; }
};

TEST(MacroCardFaceGrowth, ANewRowGrowsInWhileTheCardGlidesToItsHeight) {
    Motion motion;
    Rig rig;
    const int before = rig.card().getHeight();
    rig.apply(rig.face({"cutoff"}, {"resonance", "drive"}));
    const int after = rig.card().getFaceSize().y;
    ASSERT_GT(after, before);
    ASSERT_TRUE(rig.growth().isGliding());
    EXPECT_EQ(rig.card().getHeight(), before) << "nothing jumps on the first frame";
    ASSERT_NE(rig.growth().controlsForTest(), nullptr) << "the knobs grow in";

    rig.growth().stepForTest(60.0);
    EXPECT_GT(rig.card().getHeight(), before);
    EXPECT_LT(rig.card().getHeight(), after);
    const int midway = rig.card().getHeight();
    rig.editor.updateComponents();
    EXPECT_EQ(rig.card().getHeight(), midway) << "a sync in between keeps the frame";

    rig.growth().stepForTest(400.0);
    EXPECT_FALSE(rig.growth().isGliding());
    EXPECT_EQ(rig.card().getHeight(), after);
    EXPECT_EQ(rig.card().getFaceControlCount(), 3);
}

TEST(MacroCardFaceGrowth, TheNeighbourGetsItsRoomOnceAndUndoGlidesBack) {
    Motion motion;
    Rig rig;
    const int before = rig.card().getHeight(), neighbour = rig.belowY();
    rig.apply(rig.face({"cutoff"}, {"resonance"}));
    const int pushed = rig.belowY();
    EXPECT_GT(pushed, neighbour);
    rig.growth().stepForTest(400.0);
    const int after = rig.card().getHeight();
    EXPECT_EQ(rig.belowY(), pushed) << "no second push when the glide lands";

    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.belowY(), neighbour);
    ASSERT_TRUE(rig.growth().isGliding());
    EXPECT_EQ(rig.card().getHeight(), after);
    EXPECT_FALSE(rig.growth().controlsForTest()->ghostRects().empty()) << "the knob that goes shrinks as a picture";
    rig.growth().stepForTest(400.0);
    EXPECT_EQ(rig.card().getHeight(), before);
}

TEST(MacroCardFaceGrowth, MoreKnobsInTheLastRowGrowTheSameWay) {
    Motion motion;
    Rig rig;
    rig.apply(rig.face({"cutoff", "resonance"}));
    EXPECT_NE(rig.growth().controlsForTest(), nullptr);
}

TEST(MacroCardFaceGrowth, AnyOtherChangeOfTheFrontIsShownAtOnce) {
    Motion motion;
    Rig rig;
    rig.apply(rig.face({"resonance"}, {"cutoff"}));
    EXPECT_FALSE(rig.growth().isGliding());
    EXPECT_EQ(rig.growth().controlsForTest(), nullptr);
    EXPECT_EQ(rig.card().getHeight(), rig.card().getFaceSize().y);
}

TEST(MacroCardFaceGrowth, ReduceMotionAndAnimationsOffShowTheRowAtOnce) {
    for (const bool off : {false, true}) {
        Motion motion(off ? synth::ui::AnimationMode::off : synth::ui::AnimationMode::full, !off);
        Rig rig;
        rig.apply(rig.face({"cutoff"}, {"resonance"}));
        EXPECT_FALSE(rig.growth().isGliding());
        EXPECT_EQ(rig.card().getHeight(), rig.card().getFaceSize().y);
        EXPECT_EQ(rig.card().getFaceControlCount(), 2);
    }
}

// The body is freed with its card while its knobs still grow in.
TEST(MacroCardFaceGrowth, DeletingTheMacroInTheMiddleIsSafe) {
    Motion motion;
    Rig rig;
    rig.apply(rig.face({"cutoff"}, {"resonance"}));
    rig.growth().stepForTest(40.0);
    rig.card().dropFaceBody();
    rig.editor.getMacroController().deleteMacroAndMembers(rig.macroId);
    EXPECT_EQ(rig.editor.getMacros().find(rig.macroId), nullptr);
}

TEST(MacroFaceTooltip, SaysWhoseControlItIs) {
    Rig rig;
    const auto* body = rig.card().getCardBody();
    ASSERT_NE(body, nullptr);
    ASSERT_FALSE(body->getPlan().items.empty());
    auto* tip = dynamic_cast<juce::SettableTooltipClient*>(body->getPlan().items.front().widget);
    ASSERT_NE(tip, nullptr);
    EXPECT_EQ(tip->getTooltip(), "Cutoff, in Filter");
}

} // namespace macro_card_face_growth_tests
