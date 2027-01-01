// A folded macro card's stereo port splits into Left and Right rows, and joins back, with a glide: the rows move, the
// card grows by the row and the cables stay on their jacks every frame; Cmd+Z and Cmd+Shift+Z glide the same way.
// Driven through MacroGroupController::toggleStereoPortSplit, what the macro's right-click item calls, and stepped
// with the fade's test seam (no VBlank headless).
// docs/macros/ports.md#switching-a-stereo-port-between-one-jack-and-two.

#include "../UI/Layout/UndoGlideSurfaces.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardPortGlide.h"
#include <gtest/gtest.h>

namespace macro_card_port_glide_tests {

using NodeID = juce::AudioProcessorGraph::NodeID;

struct Motion {
    explicit Motion(synth::ui::AnimationMode mode = synth::ui::AnimationMode::full, bool reduced = false) {
        synth::ui::setAnimationMode(mode);
        synth::ui::setReducedMotionForTest(reduced);
        synth::ui::ShownFade::setAnimateOffScreenForTest(true);
    }
    ~Motion() {
        synth::ui::ShownFade::setAnimateOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
};

// A folded macro with one stereo input port, made by dropping an outside Oscillator's cable on its card.
struct Rig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    juce::String macroId;
    NodeID extOsc;

    /** `portsBelow`: mono ports under the stereo one. With none the card keeps its minimum height through a split. */
    explicit Rig(int portsBelow = 4) {
        undo.setGraphEditor(&editor);
        editor.setSize(1600, 1200);
        const auto a = add(std::make_unique<OscillatorModule>(), 100, 100);
        const auto b = add(std::make_unique<FilterModule>(), 500, 100);
        editor.setSelectedNodes({a, b});
        macroId = editor.getMacroController().groupSelectionIntoMacro();
        auto osc = std::make_unique<OscillatorModule>();
        for (auto* p : osc->getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p); withId->paramID == "dualIO")
                p->setValueNotifyingHost(0.0f);
        extOsc = add(std::move(osc), 900, 900);
        dropOnCard();
        card().stepPortEnterForTest(1000.0);
        // Rows below the stereo one, so the card's height follows the split too.
        for (int i = 0; i < portsBelow; ++i) {
            editor.getMacroController().addMacroPort(macroId, true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono,
                                                     1, "Extra");
            card().stepPortEnterForTest(1000.0);
        }
    }

    NodeID add(std::unique_ptr<juce::AudioProcessor> processor, int x, int y) {
        auto node = engine.getGraph().addNode(std::move(processor));
        node->properties.set("x", x);
        node->properties.set("y", y);
        node->properties.set("uuid", juce::Uuid().toDashedString());
        editor.updateComponents();
        return node->nodeID;
    }

    void dropOnCard() {
        ModuleComponent* source = nullptr;
        for (auto* c : editor.getModuleComponents())
            if (c->getNodeId() == extOsc)
                source = c;
        const auto press = source->getPortCenter(0, false);
        const auto at = source->getLocalPoint(nullptr, card().localPointToGlobal(juce::Point<int>(100, 60)));
        const auto event = [&](juce::Point<int> local, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), local.toFloat(),
                                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                    0.0f, source, source, juce::Time::getCurrentTime(), press.toFloat(),
                                    juce::Time::getCurrentTime(), 1, dragged);
        };
        source->mouseDown(event(press, false));
        source->mouseDrag(event(at, true));
        source->mouseUp(event(at, true));
    }

    MacroCardComponent& card() { return *editor.getMacroController().getMacroCardForTest(macroId); }
    juce::String portUuid() { return editor.getMacros().find(macroId)->ports.at(0).nodeUuid; }
    void toggle() { editor.getMacroController().toggleStereoPortSplit(macroId, portUuid()); }
    auto rows() { return editor.getMacroController().macroCardPortLayout(macroId); }

    // Where the card draws row `visibleJack` now, card-local.
    float rowY(int visibleJack) {
        if (visibleJack == 1 &&
            !synth::ui::prefersReducedMotion()) // a Right still sliding into the joined row is drawn there
            for (const auto& ghost : card().portGlide().ghosts())
                if (ghost.dot)
                    return ghost.at.y;
        for (const auto& r : rows())
            if (r.nodeUuid == portUuid() && (r.visibleJack == visibleJack || r.visibleJack < 0))
                return card().portGlide().jack(r.nodeUuid, r.visibleJack, r.jackPos).y;
        return -1.0f;
    }
    // The card-local height of the cable end that lands on the port's Left (raw 0) or Right leg; -1 when not drawn.
    float cableY(bool right) {
        for (const auto& c : editor.buildVisibleCables())
            if (c.id.srcUid == extOsc.uid && (c.id.dstPort != 0) == right)
                return c.p2.y - (float)card().getY();
        return -1.0f;
    }
    int cableCount() { return (int)editor.buildVisibleCables().size(); }
    // The Right leg's row in the layout: 1 when split, the whole port (-1) when joined.
    int rightJack() {
        for (const auto& r : rows())
            if (r.nodeUuid == portUuid() && r.visibleJack == 1)
                return 1;
        return -1;
    }
};

// Steps the glide to its end, checking on every frame that each cable end sits on its row and nothing jumps.
void expectGlide(Rig& rig, float fromY, float toY, int fromHeight, int toHeight, const char* what) {
    SCOPED_TRACE(what);
    ASSERT_TRUE(rig.card().portGlide().isLive());
    EXPECT_NEAR(rig.rowY(1), fromY, 1.0f) << "the first frame is where it was";
    EXPECT_EQ(rig.card().getHeight(), fromHeight);
    EXPECT_FALSE(rig.editor.getCableRetractForTest().isLive()) << "no cable of the port retracts or grows";
    float last = fromY;
    bool midway = false;
    for (int frame = 1; frame <= 25; ++frame) {
        rig.card().stepPortGlideForTest(8.0 * frame);
        const float y = rig.rowY(1);
        EXPECT_LE(std::abs(y - last), 6.0f) << "no jump, frame " << frame;
        EXPECT_NEAR(rig.cableY(false), rig.rowY(0), 1.0f) << "Left cable on its jack, frame " << frame;
        if (rig.card().portGlide().isLive())
            EXPECT_NEAR(rig.cableY(true), y, 1.0f) << "Right cable on its jack, frame " << frame;
        midway = midway || (std::abs(y - fromY) > 1.0f && std::abs(y - toY) > 1.0f);
        last = y;
    }
    EXPECT_TRUE(midway);
    EXPECT_FALSE(rig.card().portGlide().isLive());
    EXPECT_NEAR(rig.rowY(1), toY, 0.5f);
    EXPECT_EQ(rig.card().getHeight(), toHeight);
}

} // namespace macro_card_port_glide_tests

using namespace macro_card_port_glide_tests;

TEST(MacroCardPortGlide, SplitAndJoinGlideTheRowsCardAndCablesIncludingUndoAndRedo) {
    Motion motion;
    Rig rig;
    ASSERT_EQ(rig.rows().size(), 5u) << "one stereo jack and the four ports below it";
    const float joinedY = rig.rowY(1);
    const int joinedHeight = rig.card().getHeight();

    rig.toggle();
    ASSERT_EQ(rig.rows().size(), 6u);
    const float rightY = (float)rig.rows()[1].jackPos.y;
    const int splitHeight = joinedHeight + (int)(rightY - joinedY);
    ASSERT_GT(rightY, joinedY + 8.0f);
    EXPECT_LT(rig.card().portGlide().nameAlpha(rig.portUuid(), 1), 0.1f) << "the Right name fades in";
    expectGlide(rig, joinedY, rightY, joinedHeight, splitHeight, "split");

    rig.toggle();
    EXPECT_EQ(rig.card().portGlide().ghosts().empty(), false) << "the Right jack slides into the joined one";
    expectGlide(rig, rightY, joinedY, splitHeight, joinedHeight, "join");
    EXPECT_EQ(rig.cableCount(), 1) << "joined, one cable again";

    ASSERT_TRUE(rig.undo.undo());
    expectGlide(rig, joinedY, rightY, joinedHeight, splitHeight, "undo splits");
    ASSERT_TRUE(rig.undo.redo());
    expectGlide(rig, rightY, joinedY, splitHeight, joinedHeight, "redo joins");
}

TEST(MacroCardPortGlide, ASecondStepMidGlideStartsFromWhereThingsAreDrawn) {
    Motion motion;
    Rig rig;
    rig.toggle();
    rig.card().stepPortGlideForTest(40.0);
    const float y = rig.rowY(1);
    const int height = rig.card().getHeight();
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_NEAR(rig.rowY(1), y, 1.0f);
    EXPECT_EQ(rig.card().getHeight(), height);
}

TEST(MacroCardPortGlide, ReduceMotionFadesInPlaceAndAnimationsOffIsInstant) {
    {
        Motion motion(synth::ui::AnimationMode::reduced, true);
        Rig rig;
        rig.toggle();
        ASSERT_TRUE(rig.card().portGlide().isLive());
        EXPECT_NEAR(rig.rowY(1), (float)rig.rows()[1].jackPos.y, 0.5f) << "in place at once";
        EXPECT_LT(rig.card().portGlide().dotAlpha(rig.portUuid(), 1), 0.1f);
        EXPECT_FLOAT_EQ(rig.card().portGlide().dotAlpha(rig.portUuid(), 0), 1.0f) << "the Left dot does not blink";
        rig.card().stepPortGlideForTest(40.0);
        EXPECT_FLOAT_EQ(rig.card().portGlide().dotAlpha(rig.portUuid(), 0), 1.0f);
        EXPECT_GT(rig.card().portGlide().dotAlpha(rig.portUuid(), 1), 0.1f);
        rig.card().stepPortGlideForTest(200.0);
        EXPECT_FALSE(rig.card().portGlide().isLive());
        rig.toggle();
        EXPECT_FLOAT_EQ(rig.card().portGlide().dotAlpha(rig.portUuid(), -1), 1.0f) << "nor does the joined one";
    }
    Motion motion(synth::ui::AnimationMode::off);
    Rig rig;
    rig.toggle();
    EXPECT_FALSE(rig.card().portGlide().isLive());
    EXPECT_NEAR(rig.rowY(1), (float)rig.rows()[1].jackPos.y, 0.5f);
}

// The undo-glide registry's "Macro port stereo split" entry (UndoGlideSurfaces.h): drawn() is the Right row's height.
namespace undo_glide_test {
namespace {
class MacroPortSplitSurface : public Surface {
public:
    // Starts split, so the move joins and an undo brings the Right row back (what fades in under Reduce Motion).
    MacroPortSplitSurface() {
        synth::ui::ShownFade::setAnimateOffScreenForTest(true);
        rig_.toggle();
        rig_.card().stepPortGlideForTest(1000.0);
        rig_.undo.clearUndoHistory();
    }
    ~MacroPortSplitSurface() override { synth::ui::ShownFade::setAnimateOffScreenForTest(false); }
    void move() override {
        rig_.toggle();
        rig_.card().stepPortGlideForTest(1000.0);
    }
    bool undo() override { return rig_.undo.undo(); }
    bool redo() override { return rig_.undo.redo(); }
    double drawn() const override { return rig_.rowY(1); }
    bool gliding() const override { return rig_.card().portGlide().isLive(); }
    void stepTo(double elapsedMs) override { rig_.card().stepPortGlideForTest(elapsedMs); }
    float alpha() const override { return rig_.card().portGlide().dotAlpha(rig_.portUuid(), rig_.rightJack()); }
    juce::Component* paintedComponent() override { return &rig_.card(); }
    bool repaintsWholeComponent() const override { return true; }

private:
    // No ports below: the card keeps one size, so the frame-repaint check compares like with like.
    mutable macro_card_port_glide_tests::Rig rig_{0};
};
} // namespace

std::unique_ptr<Surface> makeMacroPortSplit() { return std::make_unique<MacroPortSplitSurface>(); }
} // namespace undo_glide_test
