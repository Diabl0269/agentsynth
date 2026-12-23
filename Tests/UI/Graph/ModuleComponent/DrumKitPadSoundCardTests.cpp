// DrumKitPadSoundCardTests.cpp
// A Drum Kit pad's sound on the card: the Sound row's menu and its groups, a built-in sound replacing a file in one
// undo step, an instrument pad (its pitch, Open, a deleted module), the pad menu from a right-click and Shift+F10,
// and a sound from the Sounds view dropped onto the pad under the pointer only.

#include "../../../Modules/Sampler/SamplerTestWavs.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/Pluck/PluckModule.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Library/SoundBrowser/SoundDragPayload.h"
#include "UI/Library/SoundBrowser/SoundDragState.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using namespace cardbody_test;
using namespace sampler_test;
using synth::drums::PadKind;
using synth::ui::DrumKitChrome;
using synth::ui::DrumKitPadsSection;
using synth::ui::DrumPadGrid;
using synth::ui::DrumPadSoundMenu;
using synth::ui::SoundDragState;

namespace {

struct Shown {
    juce::PopupMenu menu;
    int index = -1;
    bool padMenu = false;
    int count = 0;
};

struct Scene {
    TempDir dir;
    CardCanvas canvas;
    NodeID id, pluckId;
    juce::File wav = dir.file("hit.wav");
    Shown shown;

    Scene() {
        writeWav(wav, 4410, 1, 44100.0, [](int, int) { return 0.3f; });
        id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
        pluckId = canvas.add(std::make_unique<PluckModule>(), 900, 0);
        canvas.editor.updateComponents();
        pads().showMenuForTest = [this](juce::PopupMenu& menu, int index, bool padMenu) {
            shown = {menu, index, padMenu, shown.count + 1};
        };
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(id)); }
    ModuleComponent& card() { return *canvas.card(id); }
    DrumKitPadsSection& pads() { return dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome())->getPads(); }
    void poll() { card().timerCallback(); }

    // The id of the item called `text` in the menu last shown (searching submenus too), or 0.
    int itemCalled(const juce::String& text) const { return find(shown.menu, text); }
    static int find(const juce::PopupMenu& menu, const juce::String& text) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            const auto& item = it.getItem();
            if (item.text == text && item.itemID > 0)
                return item.itemID;
            if (item.subMenu != nullptr)
                if (const int found = find(*item.subMenu, text); found > 0)
                    return found;
        }
        return 0;
    }
    bool hasText(const juce::String& text) const {
        std::function<bool(const juce::PopupMenu&)> walk = [&](const juce::PopupMenu& menu) {
            for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
                if (it.getItem().text == text || (it.getItem().subMenu != nullptr && walk(*it.getItem().subMenu)))
                    return true;
            return false;
        };
        return walk(shown.menu);
    }
    void openSoundMenu(int pad) {
        pads().grid().pick(pad, false);
        pads().controls().showPad(pad, false);
        pads().controls().soundButton().onClick();
    }
    void choose(int pad, const juce::String& text) {
        openSoundMenu(pad);
        const int item = itemCalled(text);
        ASSERT_GT(item, 0) << text;
        pads().applyMenuResult(pad, item);
        poll();
    }
    juce::String pluckTitle() {
        auto* p = canvas.processor(pluckId);
        return p != nullptr ? p->getName() : juce::String();
    }
};

} // namespace

TEST(DrumKitPadSoundCard, TheSoundRowOpensTheGroupsForThePickedPad) {
    Scene s;
    s.openSoundMenu(1);
    EXPECT_EQ(s.shown.count, 1);
    EXPECT_EQ(s.shown.index, 1);
    EXPECT_FALSE(s.shown.padMenu);
    for (const char* text :
         {DrumPadSoundMenu::kFileGroup, "Choose a file...", "Recent files", DrumPadSoundMenu::kBuiltInGroup, "Kick",
          "Snare", "Clap", DrumPadSoundMenu::kMoreDrums, "Closed hat", "Low floor tom", "Ride",
          DrumPadSoundMenu::kInstrumentGroup, DrumPadSoundMenu::kKitGroup, "No kit loaded", "Reset to kit sound"})
        EXPECT_TRUE(s.hasText(text)) << text;
    EXPECT_GT(s.itemCalled(s.pluckTitle()), 0) << "the Pluck on the canvas is offered";
    EXPECT_FALSE(s.hasText(s.kit().getName())) << "a kit never plays itself";
    EXPECT_EQ(s.pads().controls().soundButton().getTitle(), "Sound for Snare, Snare, built-in");
}

TEST(DrumKitPadSoundCard, ABuiltInSoundReplacesAFilePadAndOneUndoBringsTheFileBack) {
    Scene s;
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    EXPECT_EQ(s.kit().pad(0).kind, PadKind::File);
    s.choose(0, "Snare");
    EXPECT_EQ(s.kit().pad(0).kind, PadKind::BuiltIn);
    EXPECT_EQ(s.kit().pad(0).sound, 38);
    EXPECT_EQ(s.kit().pad(0).name, "Snare");
    ASSERT_TRUE(s.canvas.undo.undo());
    s.poll();
    EXPECT_EQ(s.kit().pad(0).kind, PadKind::File);
    EXPECT_EQ(s.kit().pad(0).file, s.wav.getFullPathName());
    ASSERT_TRUE(s.canvas.undo.undo());
    EXPECT_EQ(s.kit().pad(0).kind, synth::drums::defaultPad(0).kind) << "the file pick was its own step";
}

TEST(DrumKitPadSoundCard, AnInstrumentPadLinksAndShowsItsPitchAndOpen) {
    Scene s;
    s.choose(2, s.pluckTitle());
    const auto& pad = s.kit().pad(2);
    EXPECT_EQ(pad.kind, PadKind::Instrument);
    EXPECT_EQ(pad.name, s.pluckTitle());
    EXPECT_TRUE(s.kit().padInstrumentLinked(2));
    auto& controls = s.pads().controls();
    EXPECT_TRUE(controls.openButton().isVisible());
    EXPECT_TRUE(controls.pitchStepper().isVisible());
    // Wide enough for "C3 (60)" between its two buttons, not squeezed into a knob column.
    EXPECT_GE(controls.pitchStepper().getWidth(), 90);
    EXPECT_FALSE(controls.knob(DrumKitModule::PadParam::Start).isVisible());
    EXPECT_TRUE((bool)controls.knob(DrumKitModule::PadParam::Decay)
                    .getProperties()[synth::theme::AppLookAndFeel::kDimmedProperty])
        << "an instrument shapes its own notes";
    EXPECT_TRUE(controls.soundButton().getTitle().contains("instrument"));
    EXPECT_TRUE(controls.openButton().getTitle().startsWith("Open "));
    EXPECT_TRUE(controls.openButton().getTooltip().isNotEmpty());

    controls.pitchStepper().onStep(+1);
    EXPECT_EQ(s.kit().pad(2).instrumentPitch, 61);
    ASSERT_TRUE(s.canvas.undo.undo());
    s.poll();
    EXPECT_EQ(s.kit().pad(2).instrumentPitch, 60) << "a pitch step is one undo step";
}

TEST(DrumKitPadSoundCard, OpenSelectsTheInstrumentOnTheCanvas) {
    Scene s;
    s.choose(2, s.pluckTitle());
    s.pads().controls().openButton().onClick();
    const auto selected = s.canvas.editor.getSelectedNodes();
    ASSERT_EQ(selected.size(), 1u);
    EXPECT_EQ(selected[0], s.pluckId);
}

TEST(DrumKitPadSoundCard, ADeletedInstrumentLeavesThePadSilentAndTheRowSaysSo) {
    Scene s;
    s.choose(2, s.pluckTitle());
    s.canvas.engine.getGraph().removeNode(s.pluckId);
    s.canvas.engine.refreshMidiWiring();
    s.poll();
    EXPECT_FALSE(s.kit().padInstrumentLinked(2));
    EXPECT_EQ(s.pads().describeSound(2).second, "removed, silent");
    EXPECT_TRUE(s.pads().controls().soundButton().getTitle().contains("removed"));
}

TEST(DrumKitPadSoundCard, AnInstrumentPadsHoverAndSpokenNameSayWhatItPlaysAndThatItNeedsNoCable) {
    Scene s;
    s.choose(2, s.pluckTitle());
    auto& grid = s.pads().grid();
    EXPECT_EQ(grid.padTooltip(2), "Plays " + s.pluckTitle() +
                                      " on your canvas, no cable needed: click to play, Shift+click to pick without "
                                      "sound, right-click for its sound");
    EXPECT_EQ(grid.padCell(2).getTitle(),
              s.pluckTitle() + " pad, instrument, plays " + s.pluckTitle() + " on your canvas, 3 of 8");

    const auto name = s.kit().pad(2).name;
    s.canvas.engine.getGraph().removeNode(s.pluckId);
    s.canvas.engine.refreshMidiWiring();
    s.poll();
    EXPECT_EQ(grid.padTooltip(2), name + " was removed, so this pad is silent: right-click for another sound");
    EXPECT_EQ(grid.padCell(2).getTitle(), name + " pad, instrument, removed, silent, 3 of 8");
}

TEST(DrumKitPadSoundCard, ResetToKitSoundIsOneUndoStep) {
    Scene s;
    s.choose(1, "Clap");
    s.choose(1, "Reset to kit sound");
    EXPECT_EQ(s.kit().pad(1).sound, 38);
    EXPECT_EQ(s.kit().pad(1).name, "Snare");
    ASSERT_TRUE(s.canvas.undo.undo());
    EXPECT_EQ(s.kit().pad(1).sound, 39);
}

TEST(DrumKitPadSoundCard, ARightClickOpensThePadMenuOnThatPad) {
    Scene s;
    auto& grid = s.pads().grid();
    const auto mods = juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier);
    grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(3).getCentre(), mods));
    EXPECT_EQ(s.shown.count, 1);
    EXPECT_TRUE(s.shown.padMenu);
    EXPECT_EQ(s.shown.index, 3);
    EXPECT_EQ(grid.picked(), 3);
    for (const char* text : {"Play", "Replace from file...", "Reset to kit sound", "Hide pad", "Show all pads",
                             DrumPadSoundMenu::kBuiltInGroup, DrumPadSoundMenu::kInstrumentGroup})
        EXPECT_TRUE(s.hasText(text)) << text;
}

TEST(DrumKitPadSoundCard, ShiftF10OpensThePadMenuForThePickedPad) {
    Scene s;
    auto& grid = s.pads().grid();
    grid.pick(5, false);
    EXPECT_TRUE(synth::ui::openContextMenuForFocusedComponent(&grid));
    EXPECT_TRUE(s.shown.padMenu);
    EXPECT_EQ(s.shown.index, 5);
    const int play = s.itemCalled("Play");
    ASSERT_GT(play, 0);
    s.pads().applyMenuResult(5, play);
    s.kit().prepareToPlay(44100.0, 256);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    s.kit().processBlock(buffer, midi);
    EXPECT_EQ(s.kit().lastPlayedPad(), 5);
}

// The component JUCE's drag would drop on at `point` (in `root`): the deepest hit, then up through its parents to the
// first interested target, asked with `details` as JUCE asks it.
static juce::Component* dropTargetAt(juce::Component& root, juce::Point<int> point,
                                     const juce::DragAndDropTarget::SourceDetails& details) {
    for (auto* hit = root.getComponentAt(point); hit != nullptr; hit = hit->getParentComponent()) {
        if (auto* target = dynamic_cast<juce::DragAndDropTarget*>(hit);
            target != nullptr && target->isInterestedInDragSource(details))
            return hit;
        if (hit == &root)
            break;
    }
    return nullptr;
}

// Regression test for FRO1116: the grid decided by the details' position, which JUCE's drag fills with where the drag
// started, so a real drop on a pad fell through to the canvas and made a Sampler.
TEST(DrumKitPadSoundCard, ASoundDropsOnlyOnThePadUnderThePointer) {
    Scene s;
    auto& grid = s.pads().grid();
    const auto before = s.kit().padTable();
    SoundDragState::begin(s.wav);
    EXPECT_TRUE(grid.isShowingSoundOutline()) << "every pad shows the faint outline";
    s.poll();
    EXPECT_EQ(s.pads().caption().getText(), "Drop on a pad to play this sound there");

    const auto onPad = grid.padBounds(6).getCentre();
    const auto gap = juce::Point<int>(grid.padBounds(0).getRight() + DrumPadGrid::kGap / 2, onPad.y);
    const juce::var payload = synth::ui::makeSoundPayload(s.wav.getFullPathName());
    // As JUCE's drag looks for a target: hit-test down from the card, then ask with the drag's starting position
    // (a point in the Sounds view, nowhere near the pad).
    const juce::DragAndDropTarget::SourceDetails started(payload, nullptr, {80, 72});
    EXPECT_EQ(dropTargetAt(s.card(), s.card().getLocalPoint(&grid, onPad), started), &grid);
    EXPECT_EQ(dropTargetAt(s.card(), s.card().getLocalPoint(&grid, gap), started), nullptr)
        << "a gap passes the drop to the card, and the card on to the canvas";
    juce::DragAndDropTarget::SourceDetails details(payload, nullptr, onPad);
    ASSERT_TRUE(grid.isInterestedInDragSource(details));
    grid.itemDragEnter(details);
    EXPECT_EQ(grid.dropTarget(), 6);
    EXPECT_EQ(s.pads().caption().getText(), "Drop to make " + s.kit().pad(6).name + " play this sound");
    // The Sounds view ends its drag state on the release, before the container asks the target and drops.
    SoundDragState::end();
    ASSERT_TRUE(grid.isInterestedInDragSource(started)) << "the drop is still taken";
    grid.itemDropped(details);
    EXPECT_EQ(grid.dropTarget(), -1);

    for (int i = 0; i < synth::drums::kMaxPads; ++i)
        if (i == 6)
            EXPECT_EQ(s.kit().pad(i).kind, PadKind::File);
        else
            EXPECT_EQ(s.kit().pad(i), before.pads[(size_t)i]) << "only the pad under the pointer changes: " << i;
    EXPECT_EQ(s.kit().pad(6).file, s.wav.getFullPathName());
    ASSERT_TRUE(s.canvas.undo.undo());
    EXPECT_EQ(s.kit().pad(6), before.pads[6]) << "one undo step";
}

TEST(DrumKitPadSoundCard, AFinderFileDropsOnThePadUnderThePointer) {
    Scene s;
    auto& grid = s.pads().grid();
    EXPECT_TRUE(grid.isInterestedInFileDrag({s.wav.getFullPathName()}));
    EXPECT_FALSE(grid.isInterestedInFileDrag({"/tmp/notes.txt"}));
    EXPECT_FALSE(grid.isInterestedInFileDrag({s.wav.getFullPathName(), s.wav.getFullPathName()})) << "one file a pad";
    const auto aimedAt = s.kit().pad(3).name;
    const auto onPad = grid.padBounds(3).getCentre();
    grid.filesDropped({s.wav.getFullPathName()}, onPad.x, onPad.y);
    EXPECT_EQ(s.pads().caption().getText(), aimedAt + " now plays " + s.wav.getFileName())
        << "the hint names the pad the user aimed at, not the file it is now named after";
    EXPECT_EQ(s.kit().pad(3).kind, PadKind::File);
    EXPECT_EQ(s.kit().pad(3).file, s.wav.getFullPathName());
}

TEST(DrumKitPadSoundCard, TheSoundRowSitsInsideThePanelWithoutOverlaps) {
    Scene s;
    s.choose(2, s.pluckTitle());
    auto& controls = s.pads().controls();
    std::vector<juce::Component*> shown;
    for (auto* c : controls.getChildren())
        if (c->isVisible() && !c->getBounds().isEmpty())
            shown.push_back(c);
    for (auto* c : shown) {
        EXPECT_TRUE(controls.getLocalBounds().contains(c->getBounds())) << c->getTitle();
        for (auto* other : shown)
            if (other != c)
                EXPECT_FALSE(c->getBounds().intersects(other->getBounds()))
                    << c->getTitle() << " / " << other->getTitle();
    }
}

// ---- The kind mark and the Sound row text animate ----

using synth::ui::AnimationMode;
using Mark = DrumPadGrid::Mark;

TEST(DrumKitPadSoundCard, TheWaveMarkFadesInWhenAPadGetsAFileAndTheSoundTextFadesWithIt) {
    Scene s;
    FadeAnimateGuard guard;
    auto& grid = s.pads().grid();
    auto& sound = s.pads().controls().soundButton();
    ASSERT_EQ(s.pads().controls().boundPad(), 0);
    ASSERT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f);
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    ASSERT_TRUE(grid.isMarkFading());
    ASSERT_TRUE(sound.isFading());
    EXPECT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f) << "frame 0 is the first fade frame";
    grid.markDriverForTest().stepForTest(80.0);
    sound.fadeDriverForTest().stepForTest(80.0);
    EXPECT_GT(grid.markAlpha(0, Mark::Wave), 0.1f);
    EXPECT_LT(grid.markAlpha(0, Mark::Wave), 0.9f);
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), sound.textAlpha()) << "the row's text keeps the mark's time";
    grid.markDriverForTest().completeForTest();
    sound.fadeDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);
    EXPECT_FLOAT_EQ(sound.textAlpha(), 1.0f);
    EXPECT_FALSE(grid.isMarkFading());
    EXPECT_FALSE(sound.isFading());
}

TEST(DrumKitPadSoundCard, SwitchingToABuiltInFadesTheMarkOutFasterThanItCameIn) {
    Scene s;
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav)); // animations are off: the mark lands at once
    auto& grid = s.pads().grid();
    ASSERT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);
    FadeAnimateGuard guard;
    // The keyboard path: Return on the Sound row opens its menu, the pick is the same edit as with the mouse.
    s.pads().controls().soundButton().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    const int snare = s.itemCalled("Snare");
    ASSERT_GT(snare, 0);
    s.pads().applyMenuResult(0, snare);
    s.poll();
    ASSERT_EQ(s.kit().pad(0).kind, PadKind::BuiltIn);
    ASSERT_TRUE(grid.isMarkFading());
    grid.markDriverForTest().stepForTest(55.0); // 55 of 160 ms: the leaving mark is 1 - 55/110 = half gone
    EXPECT_NEAR(grid.markAlpha(0, Mark::Wave), 0.5f, 0.1f);
    grid.markDriverForTest().stepForTest(110.0);
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f) << "gone after 110 ms, before the 160 ms fade ends";
    grid.markDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f);
}

TEST(DrumKitPadSoundCard, AFileToInstrumentChangeCrossFadesTheTwoMarks) {
    Scene s;
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    auto& grid = s.pads().grid();
    FadeAnimateGuard guard;
    s.choose(0, s.pluckTitle());
    ASSERT_EQ(s.kit().pad(0).kind, PadKind::Instrument);
    grid.markDriverForTest().stepForTest(40.0);
    EXPECT_GT(grid.markAlpha(0, Mark::Wave), 0.0f);
    EXPECT_LT(grid.markAlpha(0, Mark::Wave), 1.0f);
    EXPECT_GT(grid.markAlpha(0, Mark::Keys), 0.0f);
    EXPECT_LT(grid.markAlpha(0, Mark::Keys), 1.0f);
    grid.markDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f);
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Keys), 1.0f);
}

TEST(DrumKitPadSoundCard, ARefreshMidFadeEndsWithTheMarkFullyDrawn) {
    Scene s;
    FadeAnimateGuard guard;
    auto& grid = s.pads().grid();
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    grid.markDriverForTest().stepForTest(60.0);
    const float mid = grid.markAlpha(0, Mark::Wave);
    ASSERT_GT(mid, 0.0f);
    auto& sound = s.pads().controls().soundButton();
    sound.fadeDriverForTest().stepForTest(60.0);
    grid.refresh(); // nothing changed for the marks or the text: the fades carry on
    s.pads().controls().refresh();
    s.poll();
    EXPECT_TRUE(grid.isMarkFading());
    EXPECT_TRUE(sound.isFading());
    sound.fadeDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(sound.textAlpha(), 1.0f);
    EXPECT_NEAR(grid.markAlpha(0, Mark::Wave), mid, 0.001f);
    grid.markDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);

    // A second change mid-fade starts from the opacity the mark has, never from an end.
    s.choose(0, "Snare");
    grid.markDriverForTest().stepForTest(30.0);
    const float leaving = grid.markAlpha(0, Mark::Wave);
    ASSERT_GT(leaving, 0.0f);
    ASSERT_LT(leaving, 1.0f);
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    EXPECT_NEAR(grid.markAlpha(0, Mark::Wave), leaving, 0.001f) << "it turns round from where it is";
    grid.markDriverForTest().completeForTest();
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);
}

TEST(DrumKitPadSoundCard, WithAnimationsOffTheMarkAndTheSoundTextLandAtOnce) {
    Scene s;
    FadeAnimateGuard guard(AnimationMode::off);
    auto& grid = s.pads().grid();
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    EXPECT_FALSE(grid.isMarkFading());
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);
    EXPECT_FALSE(s.pads().controls().soundButton().isFading());
    EXPECT_EQ(s.pads().controls().soundButton().getInstrumentName(), "hit.wav");
    s.choose(0, "Snare");
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 0.0f);
    EXPECT_FALSE(grid.isMarkFading());
}

TEST(DrumKitPadSoundCard, ReduceMotionFadesTheMarkOver80Ms) {
    Scene s;
    FadeAnimateGuard guard(AnimationMode::reduced);
    auto& grid = s.pads().grid();
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    ASSERT_TRUE(grid.isMarkFading());
    grid.markDriverForTest().stepForTest(40.0);
    EXPECT_NEAR(grid.markAlpha(0, Mark::Wave), 0.5f, 0.1f);
    grid.markDriverForTest().stepForTest(80.0);
    EXPECT_FLOAT_EQ(grid.markAlpha(0, Mark::Wave), 1.0f);
}

TEST(DrumKitPadSoundCard, PickingAnotherPadChangesTheSoundTextAtOnce) {
    Scene s;
    ASSERT_TRUE(s.pads().setPadFileUndoably(2, s.wav));
    FadeAnimateGuard guard;
    s.pads().controls().showPad(2, true);
    EXPECT_FALSE(s.pads().controls().soundButton().isFading()) << "a pick is not a change of sound";
    EXPECT_EQ(s.pads().controls().soundButton().getInstrumentName(), "hit.wav");
    EXPECT_FALSE(s.pads().grid().isMarkFading()) << "nor is it a change of kind";
}

// ---- A sample drop keeps the ring in place and grows the wave from its centre ----

namespace {

// The grid painted into a software image (the native image type reads back zeros on a Windows runner).
juce::Image paintGrid(DrumPadGrid& grid) {
    juce::Image image(juce::Image::ARGB, grid.getWidth(), grid.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    grid.paintEntireComponent(g, false);
    return image;
}

} // namespace

// Regression test for FRO2705: a drop slid the picked ring from the old pad.
TEST(DrumKitPadSoundCard, ADropLeavesTheRingOnTheDropPadAtTheFirstFrameWithAnOutlineThatMatchesIt) {
    Scene s;
    FadeAnimateGuard guard;
    auto& grid = s.pads().grid();
    ASSERT_EQ(grid.picked(), 0);
    const auto onPad = grid.padBounds(6).getCentre();
    SoundDragState::begin(s.wav);
    const juce::var payload = synth::ui::makeSoundPayload(s.wav.getFullPathName());
    const juce::DragAndDropTarget::SourceDetails details(payload, nullptr, onPad);
    grid.itemDragEnter(details);
    ASSERT_EQ(grid.dropTarget(), 6);
    const auto during = paintGrid(grid);
    SoundDragState::end();
    grid.itemDropped(details);
    EXPECT_EQ(grid.picked(), 6);
    EXPECT_EQ(grid.ringBounds(), grid.padBounds(6).toFloat()) << "no slide from pad 1";
    const auto after = paintGrid(grid);
    // A sample on the pad's left edge, mid-height: the target's outline and the ring paint the same pixels.
    const auto pad = grid.padBounds(6);
    for (int dx = 0; dx < 4; ++dx) {
        const int x = pad.getX() + dx;
        const int y = pad.getCentreY();
        EXPECT_EQ(during.getPixelAt(x, y).getARGB(), after.getPixelAt(x, y).getARGB()) << "column " << dx;
    }
    const auto old = grid.padBounds(0);
    EXPECT_NE(after.getPixelAt(old.getX(), old.getCentreY()), during.getPixelAt(old.getX(), old.getCentreY()))
        << "the old pad's ring is gone";
}

TEST(DrumKitPadSoundCard, TheWaveGrowsFromItsCentreAndShrinksIntoItAndReduceMotionOnlyFades) {
    Scene s;
    auto& grid = s.pads().grid();
    const auto mark = DrumPadGrid::kindMarkBounds(grid.padBounds(0), false);
    {
        FadeAnimateGuard guard;
        ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
        EXPECT_FLOAT_EQ(grid.waveReveal(0), 0.0f) << "frame 0 shows no wave";
        grid.markDriverForTest().stepForTest(80.0); // half of 160 ms
        const float half = grid.waveReveal(0);
        EXPECT_NEAR(half, 0.5f, 0.1f);
        const auto clip = DrumPadGrid::waveRevealClip(mark, half);
        EXPECT_NEAR(clip.getCentreX(), mark.getCentreX(), 0.01f) << "grows from the centre";
        EXPECT_NEAR(clip.getWidth(), mark.getWidth() * half, 0.01f);
        EXPECT_GT(clip.getWidth(), 0.0f);
        EXPECT_LT(clip.getWidth(), mark.getWidth());
        grid.markDriverForTest().completeForTest();
        EXPECT_FLOAT_EQ(grid.waveReveal(0), 1.0f);
        // Undo shrinks it into the centre, then redo grows it again.
        ASSERT_TRUE(s.canvas.undo.undo());
        s.poll();
        grid.markDriverForTest().stepForTest(55.0);
        EXPECT_NEAR(grid.waveReveal(0), 0.5f, 0.1f);
        EXPECT_NEAR(DrumPadGrid::waveRevealClip(mark, grid.waveReveal(0)).getCentreX(), mark.getCentreX(), 0.01f);
        grid.markDriverForTest().completeForTest();
        EXPECT_FLOAT_EQ(grid.waveReveal(0), 0.0f);
        ASSERT_TRUE(s.canvas.undo.redo());
        s.poll();
        grid.markDriverForTest().stepForTest(40.0);
        EXPECT_GT(grid.waveReveal(0), 0.0f);
        EXPECT_LT(grid.waveReveal(0), 1.0f);
        grid.markDriverForTest().completeForTest();
    }
    ASSERT_TRUE(s.canvas.undo.undo());
    s.poll();
    FadeAnimateGuard reduced(AnimationMode::reduced);
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    grid.markDriverForTest().stepForTest(40.0);
    EXPECT_GT(grid.markAlpha(0, Mark::Wave), 0.0f);
    EXPECT_LT(grid.markAlpha(0, Mark::Wave), 1.0f);
    EXPECT_FLOAT_EQ(grid.waveReveal(0), 1.0f) << "Reduce Motion is a plain fade: the whole wave, fading";
}

TEST(DrumKitPadSoundCard, WithAnimationsOffTheWaveIsFullyRevealedAtOnce) {
    Scene s;
    FadeAnimateGuard guard(AnimationMode::off);
    ASSERT_TRUE(s.pads().setPadFileUndoably(0, s.wav));
    EXPECT_FLOAT_EQ(s.pads().grid().waveReveal(0), 1.0f);
    EXPECT_FALSE(s.pads().grid().isMarkFading());
}

using synth::ui::ColourPickerPopup;
using synth::ui::DrumMachineComponent;
using Choice = synth::ui::DrumPadSoundMenu::Choice;
// ---- Pad colour: one colour on the card and the drum machine, whatever the pad plays ----

namespace {

const auto kPink = juce::Colour(0xffff2288);

struct ColourScene {
    cardbody_test::CardCanvas canvas;
    cardbody_test::NodeID id;
    synth::TimelineDoc doc;
    DrumMachineComponent machine;
    std::unique_ptr<juce::Component> popup; // the picker either side asked to open

    ColourScene() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
        canvas.editor.updateComponents();
        pads().showPickerForTest = [this](std::unique_ptr<juce::Component> c) { popup = std::move(c); };
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        const auto clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        machine.setTimelineDoc(&doc);
        machine.setUndoManager(&canvas.undo);
        machine.setSize(1000, 900);
        machine.kitRowsProvider = [this](synth::ui::KitRows& rows) {
            rows = synth::ui::kitRowsFor(kit());
            synth::ui::addColourEdits(
                rows, [this] { return &kit(); }, &canvas.undo, &canvas.engine.getGraph(), nullptr);
            // Taken here: the row menu shows whatever this returns, and nothing for null.
            rows.makeColourPicker = [this, make = rows.makeColourPicker](std::vector<int> picked) {
                popup = make(std::move(picked));
                return std::unique_ptr<juce::Component>();
            };
            return true;
        };
        machine.openClip(clip);
    }

    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(id)); }
    DrumKitPadsSection& pads() {
        return dynamic_cast<DrumKitChrome*>(canvas.card(id)->getInstrumentChrome())->getPads();
    }
    void tick() {
        canvas.card(id)->timerCallback();
        machine.refreshKitRows();
    }
    ColourPickerPopup& picker() { return *dynamic_cast<ColourPickerPopup*>(popup.get()); }
    void pickAndClose(juce::Colour c) {
        picker().setCurrentColourForTest(c);
        picker().commitForTest();
        popup = nullptr;
        tick();
    }
    juce::Colour gridDot(int pad) { return pads().grid().drawnColour(pad); }
    juce::Colour row(int pad) { return machine.drawnRowColour(kit().pad(pad).note); }
    juce::String state() { return juce::JSON::toString(kit().getExtraState()); } // what a project saves
};

void expectEveryPadAgrees(ColourScene& s, const char* when) {
    for (const int pad : s.kit().shownPads()) {
        ASSERT_GE(s.machine.rowOfPitch(s.kit().pad(pad).note), 0) << when << ", pad " << pad;
        EXPECT_EQ(s.gridDot(pad), s.row(pad)) << when << ", pad " << pad;
        s.pads().grid().pick(pad, false);
        EXPECT_EQ(s.pads().controls().colourSwatch().colour, s.row(pad)) << when << ", swatch of pad " << pad;
    }
}

} // namespace

TEST(DrumPadColour, EveryPadHasOneColourOnBothSurfacesAcrossASoundChangeAnEditAndAReload) {
    ColourScene s;
    s.pads().setPadCountUndoably(32);
    s.tick();
    ASSERT_EQ((int)s.kit().shownPads().size(), 32);
    expectEveryPadAgrees(s, "fresh");

    std::vector<juce::Colour> before;
    for (int pad = 0; pad < 32; ++pad)
        before.push_back(s.gridDot(pad));
    for (int pad = 0; pad < 32; ++pad) {
        Choice choice{Choice::Kind::BuiltIn};
        choice.sound = synth::drums::builtInSounds()[(size_t)(pad + 1) % synth::drums::builtInSounds().size()];
        s.pads().applyChoice(pad, choice);
    }
    s.tick();
    for (int pad = 0; pad < 32; ++pad)
        EXPECT_EQ(s.gridDot(pad), before[(size_t)pad]) << "a sound change keeps the colour of pad " << pad;
    expectEveryPadAgrees(s, "after a sound change");
    // The row takes the new sound's name too, not the one its buttons were built with.
    EXPECT_EQ(s.machine.getRowLabels().getNameButton(s.kit().pad(1).note)->getButtonText(), s.kit().pad(1).name);
    EXPECT_EQ(s.machine.getRowLabels().getMuteButton(s.kit().pad(1).note)->getTooltip(),
              "Mute " + s.kit().pad(1).name + ": silence this drum without deleting its hits");
    EXPECT_EQ(s.machine.getRowLabels().getSoloButton(s.kit().pad(1).note)->getTooltip(),
              "Solo " + s.kit().pad(1).name + ": hear only the soloed drums");

    s.pads().openColourPicker(1, s.pads().grid().padCell(1));
    s.pickAndClose(kPink);
    EXPECT_EQ(s.gridDot(1), kPink);
    expectEveryPadAgrees(s, "after a colour edit");

    const auto saved = s.state();
    s.kit().setPadColour(1, 0);
    s.kit().setExtraState(juce::JSON::parse(saved));
    s.tick();
    EXPECT_EQ(s.gridDot(1), kPink);
    expectEveryPadAgrees(s, "after a reload");
}

TEST(DrumPadColour, APickIsOneUndoStepFromTheCardAndFromTheDrumMachine) {
    ColourScene s;
    const int note = s.kit().pad(1).note;
    const auto plain = s.gridDot(1);

    s.pads().controls().colourSwatch().onClick(); // the kick's, the picked pad
    ASSERT_NE(s.popup, nullptr);
    const auto kickPlain = s.gridDot(0);
    s.picker().setCurrentColourForTest(kPink);
    s.pickAndClose(kPink);
    ASSERT_EQ(s.gridDot(0), kPink);
    ASSERT_TRUE(s.canvas.undo.undo());
    s.tick();
    EXPECT_EQ(s.kit().pad(0).colour, 0u);
    EXPECT_EQ(s.row(0), kickPlain);

    s.machine.applyRowMenuChoice(note, DrumMachineComponent::kRowMenuColour);
    ASSERT_NE(s.popup, nullptr);
    s.pickAndClose(kPink);
    EXPECT_EQ(s.gridDot(1), kPink);
    EXPECT_EQ(s.row(1), kPink);
    ASSERT_TRUE(s.canvas.undo.undo());
    s.tick();
    EXPECT_EQ(s.gridDot(1), plain);
    EXPECT_EQ(s.row(1), plain);
    ASSERT_TRUE(s.canvas.undo.redo());
    s.tick();
    EXPECT_EQ(s.row(1), kPink);

    s.machine.applyRowMenuChoice(note, DrumMachineComponent::kRowMenuDefaultColour);
    s.tick();
    EXPECT_EQ(s.kit().pad(1).colour, 0u);
    EXPECT_EQ(s.gridDot(1), plain);
}

TEST(DrumPadColour, AnUntouchedKitAndAPickerClosedOnItsOwnColourSaveNothingNew) {
    ColourScene s;
    const auto fresh = s.state();
    EXPECT_FALSE(fresh.contains("\"colour\""));
    const bool couldUndo = s.canvas.undo.canUndo();

    s.pads().openColourPicker(0, s.pads().grid().padCell(0));
    const auto opened = s.picker().getCurrentColourForTest();
    s.picker().setCurrentColourForTest(kPink);
    s.pickAndClose(opened);

    EXPECT_EQ(s.kit().pad(0).colour, 0u);
    EXPECT_TRUE(s.state() == fresh);
    EXPECT_EQ(s.canvas.undo.canUndo(), couldUndo);
}

TEST(DrumPadColour, ResetToKitSoundKeepsThePickedColourAndTheMenuOffersTheDefaultBack) {
    ColourScene s;
    synth::ui::setPadColoursUndoably(nullptr, nullptr, s.kit(), {2}, kPink.getARGB());
    s.pads().applyChoice(2, Choice{Choice::Kind::Reset});
    EXPECT_EQ(s.kit().pad(2).colour, kPink.getARGB());
    s.pads().applyChoice(2, Choice{Choice::Kind::DefaultColour});
    EXPECT_EQ(s.kit().pad(2).colour, 0u);
}
