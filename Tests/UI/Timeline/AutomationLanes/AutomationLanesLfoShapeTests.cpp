// AutomationLanesLfoShapeTests.cpp -- "Draw your own..." in an LFO's row under an automation lane: the box starts from
// the shape the LFO plays, and using it makes that drawing the LFO's shape as one undo step.

#include "AutomationLanesModulatorFixture.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/Timeline/AutomationLanes/Modulators/LfoCurveAccess.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"

using namespace modulator_test;
using namespace automation_lanes_test;
using synth::ui::FormulaPanel;

namespace {

struct LfoShapeScene : Scene {
    std::unique_ptr<juce::Component> opened;
    juce::String lfo;
    LfoShapeScene() {
        addLfoFromLaneMenu();
        lfo = nodesOf<LFOModule>().front()->properties["uuid"].toString();
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int>) {
            opened = std::move(c);
            return nullptr;
        };
    }
    ~LfoShapeScene() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }

    LFOModule& module() { return *dynamic_cast<LFOModule*>(byUuid(lfo)->getProcessor()); }
    synth::ui::ModulatorShapeBox& shapeBox() {
        return dynamic_cast<synth::ui::ModulatorShapeBox&>(row()->getShapeCombo());
    }
    FormulaPanel* open() {
        opened.reset();
        shapeBox().onDraw();
        return dynamic_cast<FormulaPanel*>(opened.get());
    }
};

} // namespace

TEST_F(TimelinePanelIntegrationTest, TheLfoRowsShapeMenuEndsInDrawYourOwn) {
    LfoShapeScene s;
    const auto menu = s.shapeBox().popupMenuForShowing();
    juce::StringArray names;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        names.add(it.getItem().isSeparator ? "-" : it.getItem().text);
    ASSERT_GE(names.size(), 3);
    EXPECT_EQ(names[names.size() - 1], "Draw your own...");
    EXPECT_EQ(names[names.size() - 2], "-");
}

TEST_F(TimelinePanelIntegrationTest, UsingADrawingInTheLfoRowIsOneUndoStep) {
    LfoShapeScene s;
    const auto before = s.module().getCustomWave();
    auto* box = s.open();
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getUseButton().getButtonText(), "Use in the LFO");
    EXPECT_EQ(box->getField().getFormula(), "-sin(pi*x)") << "the sine it plays";
    box->setText("2*abs(x)-1");
    box->use();
    EXPECT_FLOAT_EQ(s.parameter(s.lfo, "shape"), (float)LFOModule::kCustomShapeIndex);
    EXPECT_NEAR(s.module().getCustomWave().evaluate(0.5f), 0.0f, 0.01f);
    EXPECT_NEAR(s.module().getCustomWave().evaluate(0.0f), 1.0f, 0.01f);
    ASSERT_TRUE(s.undo().undo());
    EXPECT_TRUE(s.module().getCustomWave() == before) << "one step takes back the curve and the choice";
    EXPECT_FLOAT_EQ(s.parameter(s.lfo, "shape"), 0.0f);
}

// Each ready-made shape's formula, played as a custom shape, gives the same signal as the ready-made one.
TEST_F(TimelinePanelIntegrationTest, TheBoxStartsFromTheReadyMadeShapeAsTheLfoPlaysIt) {
    LfoShapeScene s;
    synth::ui::GraphLfoCurves curves(s.mc.getAudioEngine(), s.undo());
    const auto played = [](LFOModule& lfo) {
        std::vector<float> out;
        lfo.setPlayConfigDetails(lfo.getTotalNumInputChannels(), lfo.getTotalNumOutputChannels(), 44100.0, 512);
        lfo.prepareToPlay(44100.0, 512);
        juce::AudioBuffer<float> block(juce::jmax(lfo.getTotalNumInputChannels(), lfo.getTotalNumOutputChannels()),
                                       512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 90; ++i) {
            block.clear();
            lfo.processBlock(block, midi);
            out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        }
        return out;
    };
    const auto configure = [](LFOModule& lfo, int shape) {
        findParameterByID(&lfo, "mode")->setValueNotifyingHost(0.0f);
        auto* choice = findParameterByID(&lfo, "shape");
        choice->setValueNotifyingHost(choice->convertTo0to1((float)shape));
    };
    for (int shape = 0; shape < 4; ++shape) {
        auto* choice = findParameterByID(&s.module(), "shape");
        choice->setValueNotifyingHost(choice->convertTo0to1((float)shape));
        const auto sketch = curves.getShape(s.lfo);
        ASSERT_TRUE(sketch.isUsable()) << shape;
        LFOModule ready, custom;
        configure(ready, shape);
        custom.setCustomShapeCurve(0, sketch.shape().getWave());
        configure(custom, LFOModule::kCustomShapeIndex);
        const auto a = played(ready), b = played(custom);
        double difference = 0.0, size = 0.0;
        for (size_t i = 0; i < a.size(); ++i) {
            difference += std::abs(a[i] - b[i]);
            size += std::abs(a[i]);
        }
        EXPECT_GT(size, 100.0) << shape;
        EXPECT_LT(difference, 0.05 * size) << shape;
    }
}
