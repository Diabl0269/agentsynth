// DrumKitPadLightTests.cpp
// The light a struck pad leaves (UI/Layout/HitLight.h) on the Drum Kit card and the drum machine's row names: it starts
// within a frame, fades, nothing stays lit, old hits light nothing, a click lights at once without a second blink, it
// follows the Animations setting, a hidden pad lights the hidden-pads line, and names and rings stay readable on every
// theme. The clock is stepped by hand, so no test waits.

#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/DrumMachine/DrumLanes.h"
#include "UI/DrumMachine/DrumRowLabels.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/HitLight.h"
#include "UI/Layout/PlaybackFlash.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>

using namespace cardbody_test;
using synth::ui::DrumKitChrome;
using synth::ui::DrumKitPadsSection;
using synth::ui::DrumPadGrid;
using synth::ui::HitLevel;
using synth::ui::HitLights;

namespace {

struct LightClock {
    double ms = 10000.0;
    LightClock() {
        HitLights::setClockForTest([this] { return ms; });
        HitLights::setPollOffScreenForTest(true);
        synth::ui::setReducedMotionForTest(false);
    }
    ~LightClock() {
        HitLights::setClockForTest({});
        HitLights::setPollOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

void playBlock(DrumKitModule& kit, int note = -1, float velocity = 1.0f) {
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer midi;
    if (note >= 0)
        midi.addEvent(juce::MidiMessage::noteOn(10, note, velocity), 0);
    kit.processBlock(audio, midi);
}

/** The flash switch off for a test, back on at its end: it is one flag for the whole process. */
struct FlashOff {
    FlashOff() { synth::ui::setPlaybackFlashes(false); }
    ~FlashOff() { synth::ui::setPlaybackFlashes(true); }
};

struct LightScene {
    LightClock clock;
    CardCanvas canvas;
    NodeID id;
    LightScene() {
        id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas.editor.updateComponents();
        kit().prepareToPlay(44100.0, 256);
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(id)); }
    DrumKitPadsSection& pads() {
        return dynamic_cast<DrumKitChrome*>(canvas.card(id)->getInstrumentChrome())->getPads();
    }
    DrumPadGrid& grid() { return pads().grid(); }
    // One sound block with a hit on `pad`, then one screen frame.
    void strike(int pad, float velocity = 1.0f) {
        playBlock(kit(), kit().pad(pad).note, velocity);
        grid().lightsForTest().poll();
    }
    void after(double ms) {
        clock.ms += ms;
        grid().lightsForTest().poll();
    }
};

} // namespace

TEST(DrumKitPadLight, AHitLightsItsPadAtOnceAndFadesOutCompletely) {
    LightScene scene;
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f);
    scene.strike(0);
    EXPECT_NEAR(scene.grid().lightLevel(0), 1.0f, 0.01f);
    EXPECT_EQ(scene.grid().lightLevel(1), 0.0f);
    scene.after(100.0);
    EXPECT_GT(scene.grid().lightLevel(0), 0.2f);
    EXPECT_LT(scene.grid().lightLevel(0), 0.8f);
    scene.after(150.0);
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f) << "nothing stays lit";
}

TEST(DrumKitPadLight, ASofterHitIsDimmerAndStillShows) {
    LightScene scene;
    scene.strike(0, 0.1f);
    scene.strike(2, 1.0f);
    EXPECT_GT(scene.grid().lightLevel(0), 0.3f);
    EXPECT_LT(scene.grid().lightLevel(0), scene.grid().lightLevel(2));
}

TEST(DrumKitPadLight, HitsFromBeforeTheCardOpenedLightNothing) {
    LightClock clock;
    DrumKitModule kit;
    kit.prepareToPlay(44100.0, 256);
    playBlock(kit, kit.pad(0).note);
    DrumPadGrid grid(kit);
    grid.lightsForTest().poll();
    EXPECT_EQ(grid.lightLevel(0), 0.0f);
}

TEST(DrumKitPadLight, AClickLightsAtOnceAndItsOwnSoundDoesNotBlinkItAgain) {
    LightScene scene;
    auto& grid = scene.grid();
    grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(2).getCentre(),
                                           juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
    const float clicked = grid.lightLevel(2);
    EXPECT_GT(clicked, 0.5f) << "before any audio block";
    scene.clock.ms += 20.0;
    playBlock(scene.kit()); // the audition strikes now
    grid.lightsForTest().poll();
    EXPECT_GE(grid.lightLevel(2), clicked - 0.001f) << "never darker than what the click lit";
}

TEST(DrumKitPadLight, ReduceMotionFadesShortlyAndAnimationsOffShowsItFlat) {
    LightScene scene;
    synth::ui::setReducedMotionForTest(true);
    scene.strike(0);
    scene.after(150.0);
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f) << "the reduced light is over by now";

    synth::ui::setReducedMotionForTest(false);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    scene.strike(1);
    scene.after(100.0);
    EXPECT_NEAR(scene.grid().lightLevel(1), 1.0f, 0.01f) << "flat, no fade";
    scene.after(100.0);
    EXPECT_EQ(scene.grid().lightLevel(1), 0.0f);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

TEST(DrumKitPadLight, AnIdleKitReportsNoChange) {
    LightScene scene;
    int changes = 0;
    auto& lights = scene.grid().lightsForTest();
    lights.onChanged = [&](int) { ++changes; };
    for (int i = 0; i < 30; ++i)
        scene.after(16.0);
    EXPECT_EQ(changes, 0);
    scene.strike(0);
    for (int i = 0; i < 30; ++i)
        scene.after(16.0);
    const int afterHit = changes;
    EXPECT_GT(afterHit, 0);
    for (int i = 0; i < 30; ++i)
        scene.after(16.0);
    EXPECT_EQ(changes, afterHit) << "dark again: not one more repaint";
}

TEST(DrumKitPadLight, AHitOnAHiddenPadLightsTheHiddenPadsLine) {
    LightScene scene;
    // A pad beyond the count with a setting of its own is what the line speaks of.
    scene.kit().padParameter(7, DrumKitModule::PadParam::Level)->setValueNotifyingHost(0.2f);
    scene.pads().setPadCountUndoably(4);
    ASSERT_EQ(scene.pads().caption().getText(), "1 hidden pad keeps its sound");
    EXPECT_EQ(scene.pads().caption().lightLevel(), 0.0f);
    scene.strike(7);
    EXPECT_GT(scene.pads().caption().lightLevel(), 0.3f);
    scene.after(300.0);
    EXPECT_EQ(scene.pads().caption().lightLevel(), 0.0f);
}

TEST(DrumKitPadLight, TheFocusRingHasRoomInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        EXPECT_GE((float)DrumPadGrid::kRingRoom, synth::ui::focusRingInset(theme)) << theme.name;
    }
}

TEST(DrumKitPadLight, APadNameStaysReadableOnItsLightInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        SCOPED_TRACE(theme.name);
        const auto text = theme.colors.textPrimary;
        const auto base = theme.colors.surfaceHi;
        const double before = synth::theme::contrastBetween(text, base);
        std::vector<juce::Colour> lights = {juce::Colours::yellow, juce::Colours::white, juce::Colours::black};
        DrumKitModule kit;
        for (int i = 0; i < synth::drums::kMaxPads; ++i)
            lights.push_back(synth::ui::padColour(i, kit.pad(i)));
        for (const auto light : lights) {
            const auto fill = synth::ui::hitLightFill(base, light, {text}, 1.0f);
            EXPECT_GE(synth::theme::contrastBetween(text, fill), std::min(before, 4.5) - 0.01) << light.toString();
        }
        const auto red = juce::Colour(0xffe0524a);
        EXPECT_NE(synth::ui::hitLightFill(base, red, {text}, 1.0f), base) << "the light still shows";
    }
}

TEST(DrumKitPadLight, TheDrumMachinesRowNamesLightWithTheKit) {
    LightClock clock;
    DrumKitModule kit;
    kit.prepareToPlay(44100.0, 256);
    const auto rows = synth::ui::kitRowsFor(kit);
    synth::ui::DrumRowLabels labels;
    playBlock(kit, kit.pad(0).note); // before the labels knew the kit
    labels.setKit(&rows);
    labels.lightsForTest().poll();
    const int kickPitch = kit.pad(0).note;
    EXPECT_EQ(labels.lightLevel(kickPitch), 0.0f);
    playBlock(kit, kickPitch);
    labels.lightsForTest().poll();
    EXPECT_NEAR(labels.lightLevel(kickPitch), 1.0f, 0.01f);
    EXPECT_EQ(labels.lightLevel(kit.pad(1).note), 0.0f);
    const auto again = synth::ui::kitRowsFor(kit); // the grid rebuilds its rows on every kit read
    labels.setKit(&again);
    EXPECT_NEAR(labels.lightLevel(kickPitch), 1.0f, 0.01f) << "a re-read keeps the light";
    clock.ms += 300.0;
    labels.lightsForTest().poll();
    EXPECT_EQ(labels.lightLevel(kickPitch), 0.0f);
    labels.setKit(nullptr);
}

TEST(DrumKitPadLight, APadShownMidFadeStillPutsTheHiddenPadsLineOut) {
    LightScene scene;
    scene.pads().setPadShown(7, false);
    scene.strike(7);
    ASSERT_GT(scene.pads().caption().lightLevel(), 0.0f);
    scene.pads().toggleShowAll();
    ASSERT_TRUE(scene.grid().isPadVisible(7));
    scene.after(300.0);
    EXPECT_EQ(scene.pads().caption().lightLevel(), 0.0f);
}

TEST(DrumKitPadLight, ARowShownAgainDoesNotLightForHitsStruckWhileHidden) {
    LightClock clock;
    DrumKitModule kit;
    kit.prepareToPlay(44100.0, 256);
    synth::ui::DrumRowLabels labels;
    const int pitch = kit.pad(7).note;
    auto rows = synth::ui::kitRowsFor(kit);
    labels.setKit(&rows);
    kit.setPadShown(7, false);
    rows = synth::ui::kitRowsFor(kit);
    labels.setKit(&rows);
    playBlock(kit, pitch);
    labels.lightsForTest().poll();
    clock.ms += 300.0;
    labels.lightsForTest().poll();
    kit.setPadShown(7, true);
    rows = synth::ui::kitRowsFor(kit);
    labels.setKit(&rows);
    labels.lightsForTest().poll();
    EXPECT_EQ(labels.lightLevel(pitch), 0.0f);
}

// ---- Preferences > Flash drums and steps as they play, off ----

TEST(DrumKitPadLight, WithFlashingOffPlayedHitsLightNoPadOrHiddenLineButAClickStillDoes) {
    LightScene scene;
    scene.pads().setPadShown(7, false);
    FlashOff off;
    int changes = 0;
    auto& lights = scene.grid().lightsForTest();
    const auto report = lights.onChanged;
    lights.onChanged = [&](int key) {
        ++changes;
        report(key);
    };
    scene.strike(0);
    scene.strike(7);
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f);
    EXPECT_EQ(scene.pads().caption().lightLevel(), 0.0f);
    EXPECT_EQ(changes, 0) << "no repaint either";

    auto& grid = scene.grid();
    grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(2).getCentre(),
                                           juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
    scene.after(16.0);
    EXPECT_GT(grid.lightLevel(2), 0.3f) << "a click is the user's own act";
    scene.after(400.0);
    ASSERT_EQ(grid.lightLevel(2), 0.0f);
    ASSERT_TRUE(grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey))); // plays the picked pad
    EXPECT_GT(grid.lightLevel(2), 0.3f) << "so is a key";
}

TEST(DrumKitPadLight, TurningFlashingOnLightsNoHitPlayedWhileItWasOff) {
    LightScene scene;
    {
        FlashOff off;
        scene.strike(0);
    }
    scene.after(16.0);
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f);
    scene.strike(0);
    EXPECT_GT(scene.grid().lightLevel(0), 0.5f);
}

TEST(DrumKitPadLight, TurningFlashingOffPutsPlaybackLightsOutAtTheNextFrame) {
    LightScene scene;
    scene.strike(0);
    ASSERT_GT(scene.grid().lightLevel(0), 0.5f);
    FlashOff off;
    scene.after(16.0);
    EXPECT_EQ(scene.grid().lightLevel(0), 0.0f);
}

TEST(DrumKitPadLight, WithFlashingOffTheDrumMachinesRowNamesStaySteady) {
    LightClock clock;
    FlashOff off;
    DrumKitModule kit;
    kit.prepareToPlay(44100.0, 256);
    const auto rows = synth::ui::kitRowsFor(kit);
    synth::ui::DrumRowLabels labels;
    labels.setKit(&rows);
    playBlock(kit, kit.pad(0).note);
    labels.lightsForTest().poll();
    EXPECT_EQ(labels.lightLevel(kit.pad(0).note), 0.0f);
    labels.setKit(nullptr);
}
