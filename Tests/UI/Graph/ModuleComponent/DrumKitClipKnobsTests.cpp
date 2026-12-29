// The Drum Kit card's two clip knobs: above the kit picker and before it in the Tab order, dimmed (but turning) while
// no track plays the kit, one undo step per gesture, and a cable dropped on one moves it from its own value.
// docs/modules/drum-kit.md#the-card.

#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"

using namespace cardbody_test;
using synth::ui::DrumKitChrome;
using synth::ui::DrumKitClipKnobs;

namespace {

struct KitCard {
    CardCanvas canvas;
    NodeID lfoId, kitId;
    bool trackPlays = false;

    KitCard() {
        canvas.editor.drumKit.clipsPlay = [this](NodeID) { return trackPlays; };
        lfoId = canvas.add(synth::AIStateMapper::createModule("LFO"), 0, 0);
        kitId = canvas.add(std::make_unique<DrumKitModule>(), 700, 0);
        canvas.editor.updateComponents();
        canvas.card(lfoId)->setTopLeftPosition(0, 0);
        canvas.card(kitId)->setTopLeftPosition(700, 0);
        canvas.undo.getUndoManager().clearUndoHistory();
    }
    ModuleComponent& card() { return *canvas.card(kitId); }
    DrumKitChrome& chrome() { return *dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome()); }
    DrumKitClipKnobs& knobs() { return chrome().getClipKnobs(); }
    float value(const char* id) {
        return findParameterByID(dynamic_cast<ModuleBase*>(canvas.processor(kitId)), id)->getValue();
    }
};

} // namespace

TEST(DrumKitClipKnobs, AreNamedAndSitAboveThePickerAndBeforeItInTheTabOrder) {
    KitCard c;
    auto& density = c.knobs().density();
    auto& variation = c.knobs().variation();
    EXPECT_EQ(density.getTitle(), "Density, clips on this kit");
    EXPECT_EQ(variation.getTitle(), "Variation, clips on this kit");
    EXPECT_TRUE(density.getWantsKeyboardFocus());
    EXPECT_TRUE(variation.getWantsKeyboardFocus());
    EXPECT_EQ(density.getY(), variation.getY());
    EXPECT_LT(density.getX(), variation.getX());
    EXPECT_GE(c.knobs().line().getY(), density.getBottom());
    EXPECT_LE(c.knobs().line().getBottom(), c.chrome().getRow().picker().getY());
    EXPECT_TRUE(c.card().getLocalBounds().contains(c.knobs().line().getBounds()));
}

TEST(DrumKitClipKnobs, SayWhetherATrackPlaysTheKitAndTurnEitherWay) {
    const struct Mode {
        Mode() { synth::ui::setAnimationMode(synth::ui::AnimationMode::off); }
        ~Mode() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
    } mode;
    KitCard c;
    auto& knobs = c.knobs();
    EXPECT_EQ(knobs.line().getText(), "No track plays this kit yet");
    EXPECT_EQ(knobs.density().getTooltip(), "No track plays this kit yet, so this has nothing to change");
    EXPECT_LT(knobs.density().getAlpha(), 1.0f);
    EXPECT_TRUE(knobs.density().isEnabled()) << "it still turns";
    knobs.density().setValue(0.8, juce::sendNotificationSync);
    EXPECT_NEAR(c.value(DrumKitModule::kClipDensityId), 0.8f, 1.0e-3f);

    c.trackPlays = true;
    knobs.refresh();
    EXPECT_EQ(knobs.line().getText(), "For all clips that play this kit");
    EXPECT_FLOAT_EQ(knobs.density().getAlpha(), 1.0f);
    EXPECT_FLOAT_EQ(knobs.variation().getAlpha(), 1.0f);
    EXPECT_TRUE(knobs.density().getTooltip().startsWith("Density of every clip that plays this kit"));
    c.trackPlays = false;
    knobs.refresh();
    EXPECT_LT(knobs.variation().getAlpha(), 1.0f);
}

TEST(DrumKitClipKnobs, ADragIsOneUndoStep) {
    KitCard c;
    auto& knob = c.knobs().density();
    const auto centre = knob.getLocalBounds().getCentre().toFloat();
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    knob.mouseDown(mouseAt(knob, centre, left));
    knob.mouseDrag(mouseAt(knob, centre.translated(0, -20), left));
    knob.mouseDrag(mouseAt(knob, centre.translated(0, -50), left));
    knob.mouseUp(mouseAt(knob, centre.translated(0, -50), {}));
    EXPECT_GT(c.value(DrumKitModule::kClipDensityId), 0.5f);
    ASSERT_TRUE(c.canvas.undo.undo());
    EXPECT_NEAR(c.value(DrumKitModule::kClipDensityId), 0.5f, 1.0e-3f);
    EXPECT_FALSE(c.canvas.undo.canUndo());
}

TEST(DrumKitClipKnobs, ACableDroppedOnAKnobLandsOnItsOwnChannel) {
    KitCard c;
    const auto drop = [&](juce::Slider& knob) {
        const auto point = c.card().getPosition() + c.card().getLocalPoint(&knob, knob.getLocalBounds().getCentre());
        c.canvas.editor.beginConnectionDrag(c.canvas.card(c.lfoId), 0, false, false, {0, 0});
        c.canvas.editor.dragConnection(point);
        c.canvas.editor.endConnectionDrag(point);
    };
    const auto routedTo = [&](int channel) {
        for (const auto& routing : c.canvas.engine.getModulationRoutings())
            if (routing.sourceNodeID == c.lfoId && routing.destNodeID == c.kitId && routing.destChannelIndex == channel)
                return true;
        return false;
    };
    drop(c.knobs().density());
    EXPECT_TRUE(routedTo(DrumKitModule::kClipModBase));
    EXPECT_FALSE(routedTo(DrumKitModule::kClipModBase + 1));
    drop(c.knobs().variation());
    EXPECT_TRUE(routedTo(DrumKitModule::kClipModBase + 1));
    EXPECT_NEAR(c.value(DrumKitModule::kClipDensityId), 0.5f, 1.0e-4f) << "a cable never writes the knob";
}
