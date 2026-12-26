// DrumKitFollowKeyCardTests.cpp
// Following the song key on the Drum Kit's card: the switch and the key's name, the note on each tile, the picked
// pad's tick and readout, a file pad's Root, the line naming two pads on one note, keys and undo.

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "AppUndoManager.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/FollowKeyField.h"
#include <algorithm>
#include <gtest/gtest.h>

using namespace cardbody_test;
using synth::ui::DrumKitChrome;
using synth::ui::DrumKitPadsSection;
using PadParam = DrumKitModule::PadParam;

namespace {

struct FollowScene {
    CardCanvas canvas;
    NodeID id;

    FollowScene() {
        id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas.editor.updateComponents();
        pick(0);
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(id)); }
    ModuleComponent& card() { return *canvas.card(id); }
    DrumKitPadsSection& pads() { return dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome())->getPads(); }
    synth::ui::DrumPadControls& controls() { return pads().controls(); }
    void pick(int pad) {
        pads().grid().pick(pad, false);
        controls().showPad(pad, false);
    }
    void setKey(const std::optional<synth::MusicalScale>& key) {
        canvas.engine.getTransport().setSongKey(key);
        pads().poll();
    }
    // Two instrument pads a semitone apart, which D minor puts on one note.
    void twoInstrumentPads() {
        for (const auto [index, pitch] : {std::pair{6, 66}, std::pair{7, 65}}) {
            auto pad = kit().pad(index);
            pad.kind = synth::drums::PadKind::Instrument;
            pad.instrumentUuid = "gone";
            pad.instrumentPitch = pitch;
            pad.name = index == 6 ? "Pluck hi" : "Pluck lo";
            kit().setPad(index, pad);
        }
        pads().poll();
    }
    void pressSwitch() {
        pads().keyRow().toggle().setToggleState(!kit().followsSongKey(), juce::sendNotificationSync);
        pads().poll();
    }
};

const synth::MusicalScale kDMinor = synth::makeScale(2, 1);
const synth::MusicalScale kFSharpMajor = synth::makeScale(6, 0);

} // namespace

TEST(DrumKitFollowKeyCard, TheRowNamesTheKey) {
    FollowScene scene;
    auto& row = scene.pads().keyRow();
    EXPECT_EQ(row.toggle().getTitle(), "Follow song key");
    EXPECT_TRUE(row.toggle().getToggleState());
    EXPECT_EQ(row.keyLabel().getText(), "No key");
    EXPECT_TRUE(scene.pads().grid().noteShown(0).isEmpty());
    scene.setKey(kDMinor);
    EXPECT_EQ(row.keyLabel().getText(), "D Natural Minor");
    EXPECT_GT(row.getBottom(), 0);
    EXPECT_LE(row.getBottom(), scene.pads().grid().getY() + synth::ui::DrumPadGrid::kRingRoom);
}

TEST(DrumKitFollowKeyCard, TonalTilesShowTheirNoteAndOnlyMovedOnesAreMarked) {
    FollowScene scene;
    scene.setKey(kFSharpMajor);
    auto& grid = scene.pads().grid();
    EXPECT_EQ(grid.noteShown(0), "F#0");
    EXPECT_TRUE(grid.noteMoved(0));
    EXPECT_EQ(grid.noteShown(1), "F#2");
    EXPECT_FALSE(grid.noteMoved(1));
    EXPECT_TRUE(grid.noteShown(3).isEmpty()) << "a hat has no note";
    EXPECT_TRUE(grid.padTitle(0).contains("sounds F#0"));
}

TEST(DrumKitFollowKeyCard, TheSwitchIsAReachableOneUndoStepAndUndoShowsItAgain) {
    FollowScene scene;
    scene.setKey(kFSharpMajor);
    auto& toggle = scene.pads().keyRow().toggle();
    const auto all = scene.card().createKeyboardFocusTraverser()->getAllComponents(&scene.card());
    EXPECT_NE(std::find(all.begin(), all.end(), &toggle), all.end());
    EXPECT_FALSE(static_cast<juce::Component&>(toggle).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)))
        << "Space stays with the transport";

    scene.pressSwitch();
    EXPECT_FALSE(scene.kit().followsSongKey());
    EXPECT_EQ(scene.pads().keyRow().keyLabel().getText(), "Off");
    EXPECT_TRUE(scene.pads().grid().noteShown(0).isEmpty());
    ASSERT_TRUE(scene.canvas.undo.undo());
    scene.pads().poll();
    EXPECT_TRUE(scene.kit().followsSongKey());
    EXPECT_TRUE(toggle.getToggleState());
    EXPECT_EQ(scene.pads().grid().noteShown(0), "F#0");
}

TEST(DrumKitFollowKeyCard, ThePickedPadReadsWhereItWentAndCanOptOut) {
    FollowScene scene;
    scene.setKey(kFSharpMajor);
    auto& controls = scene.controls();
    EXPECT_EQ(controls.readout().text(), juce::String::fromUTF8("G0 \xe2\x86\x92 F#0"));
    EXPECT_NEAR(controls.tuneKeyField().getAlpha(), 0.45f, 0.01f);
    controls.followTick().setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(scene.kit().pad(0).followsKey);
    EXPECT_TRUE(scene.pads().grid().noteShown(0).isEmpty());
    EXPECT_FLOAT_EQ(controls.tuneKeyField().getAlpha(), 1.0f);
    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_TRUE(scene.kit().pad(0).followsKey);

    scene.pick(3);
    EXPECT_EQ(controls.readout().text(), "No pitch");
    EXPECT_FALSE(controls.followTick().isVisible());
}

TEST(DrumKitFollowKeyCard, SwitchingOnGivesTheTickItsOwnPlaceBesideTheReadout) {
    FollowScene scene;
    scene.setKey(kFSharpMajor);
    scene.pressSwitch();
    scene.pressSwitch();
    auto& controls = scene.controls();
    EXPECT_GE(controls.readout().getX(), controls.followTick().getRight());
    EXPECT_TRUE(scene.pads().grid().padTitle(0).contains("sounds F#0"));
}

TEST(DrumKitFollowKeyCard, AFilePadAsksForItsRootAndTheStepperSetsItAsOneUndoStep) {
    FollowScene scene;
    sampler_test::TempDir dir;
    const auto wav = dir.file("vox.wav");
    sampler_test::writeWav(wav, 2000, 1, 44100.0, [](int, int) { return 0.5f; });
    ASSERT_TRUE(scene.kit().setPadFile(0, wav));
    scene.pads().poll();
    scene.setKey(kDMinor);
    auto& root = scene.controls().rootStepper();
    EXPECT_TRUE(root.isVisible());
    EXPECT_EQ(root.getValueText(), "Set");
    EXPECT_EQ(scene.controls().readout().text(), "Set root");
    root.onTypedValue("A#3");
    EXPECT_EQ(scene.kit().pad(0).root, 70);
    EXPECT_EQ(scene.pads().grid().noteShown(0), "A#3");
    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_EQ(scene.kit().pad(0).root, -1);
}

TEST(DrumKitFollowKeyCard, TheCaptionNamesTwoPadsTheKeyPutOnOneNote) {
    FollowScene scene;
    scene.twoInstrumentPads();
    scene.pads().grid().pick(0, true); // a silent pick's hint would hold the caption line for a moment
    EXPECT_TRUE(scene.pads().sharedNoteText().isEmpty());
    scene.setKey(kDMinor);
    EXPECT_EQ(scene.pads().caption().getText(), "Pluck hi and Pluck lo both sound F3");
    scene.pressSwitch();
    EXPECT_EQ(scene.pads().caption().getText(), "Click to play, right-click for a sound");
}
