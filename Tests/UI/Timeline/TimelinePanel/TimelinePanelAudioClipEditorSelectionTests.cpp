// TimelinePanelAudioClipEditorSelectionTests.cpp -- selecting a part of the audio in the audio clip editor, the strip
// that grows out of it, and its three edits: what each does to the document, how it sounds and that it undoes in one.

#include "../../Layout/ViewportDragFollow.h"
#include "AudioClipEditorAudioBed.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorSelection.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include <gtest/gtest.h>

using synth::ui::AudioClipEditorComponent;
using synth::ui::EditTool;
using Edit = synth::ui::AudioClipEditorComponent::SelectionEdit;
using Handle = synth::ui::ClipFadeGainHandles::Handle;

namespace audio_editor_tests {
namespace {

const juce::KeyPress kShiftLeft(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kShiftRight(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kKeep('k', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kDelete(juce::KeyPress::deleteKey);
const juce::KeyPress kEscape(juce::KeyPress::escapeKey);

juce::Point<float> pointAt(AudioClipEditorComponent& editor, double beat) {
    return {(float)editor.beatToX(beat), (float)(editor.canvasTop() + (editor.getHeight() - editor.canvasTop()) / 2)};
}

void press(AudioClipEditorComponent& editor, double beat, juce::ModifierKeys mods = leftButton()) {
    const auto at = pointAt(editor, beat);
    editor.mouseDown(makeTimelineMouseEvent(editor, at, mods, false, at));
}

void dragTo(AudioClipEditorComponent& editor, double from, double to) {
    editor.mouseDrag(makeTimelineMouseEvent(editor, pointAt(editor, to), leftButton(), true, pointAt(editor, from)));
}

void release(AudioClipEditorComponent& editor, double from, double to) {
    editor.mouseUp(makeTimelineMouseEvent(editor, pointAt(editor, to), leftButton(), true, pointAt(editor, from)));
}

void select(AudioClipEditorComponent& editor, double from, double to) {
    press(editor, from);
    dragTo(editor, from, to);
    release(editor, from, to);
}

struct SelectBed : AudioEditorBed {
    SelectBed() { panel.openAudioClipEditor(audio); }
    AudioClipEditorComponent& ed() { return editor(); }
    synth::ui::AudioClipEditorStrip& strip() { return editor().selection().strip(); }
    double from() { return editor().selectedPart().value_or(synth::ui::AudioClipSpan{{}, -1.0, -1.0}).start; }
    double to() { return editor().selectedPart().value_or(synth::ui::AudioClipSpan{{}, -1.0, -1.0}).end; }
    // The pieces shown, as "start-end" in beats.
    juce::String layout() {
        juce::StringArray out;
        for (const auto id : editor().pieces()) {
            const auto* c = doc.getClip(id);
            out.add(juce::String(c->startBeat) + "-" + juce::String(c->startBeat + c->lengthBeats));
        }
        return out.joinIntoString(" ");
    }
};

struct AnimateOffScreen {
    AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~AnimateOffScreen() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

} // namespace

TEST(AudioClipEditorSelection, ADragSelectsSnappedAndTheStripGrowsOnRelease) {
    SelectBed bed;
    press(bed.ed(), 2.1);
    dragTo(bed.ed(), 2.1, 4.9);
    EXPECT_DOUBLE_EQ(bed.from(), 2.0);
    EXPECT_DOUBLE_EQ(bed.to(), 5.0);
    EXPECT_FALSE(bed.strip().isShown()) << "nothing covers the audio while it is being selected";
    release(bed.ed(), 2.1, 4.9);
    EXPECT_DOUBLE_EQ(bed.from(), 2.0);
    EXPECT_DOUBLE_EQ(bed.to(), 5.0);
    EXPECT_TRUE(bed.strip().isShown());
    EXPECT_NEAR(bed.strip().getBounds().getCentreX(), bed.ed().beatToX(3.5), 1.0);
    EXPECT_FALSE(bed.undo.canUndo()) << "selecting changes nothing in the project";
    clickBeat(bed.ed(), 6.0);
    EXPECT_FALSE(bed.ed().selectedPart().has_value()) << "a click lets it go";
    EXPECT_FALSE(bed.strip().isShown());
}

TEST(AudioClipEditorSelection, ADragPastTheClipSelectsUpToItsEndEvenOffTheGrid) {
    SelectBed bed;
    bed.doc.resizeClip(bed.audio, 7.3);
    bed.panel.closeAudioClipEditor();
    bed.panel.openAudioClipEditor(bed.audio);
    select(bed.ed(), 6.0, 7.4); // the nearest grid line is 7, before the end
    EXPECT_DOUBLE_EQ(bed.to(), 7.3);
    select(bed.ed(), 5.0, 7.05);
    EXPECT_DOUBLE_EQ(bed.to(), 7.0) << "the grid line where it is the nearer one";
}

TEST(AudioClipEditorSelection, ShiftExtendsFromTheFarEndByMouseAndByKey) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    press(bed.ed(), 6.0,
          juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier));
    release(bed.ed(), 6.0, 6.0);
    EXPECT_DOUBLE_EQ(bed.from(), 2.0);
    EXPECT_DOUBLE_EQ(bed.to(), 6.0);
    EXPECT_TRUE(bed.ed().keyPressed(kShiftLeft));
    EXPECT_DOUBLE_EQ(bed.to(), 5.0);
    for (int i = 0; i < 3; ++i)
        bed.ed().keyPressed(kShiftLeft);
    EXPECT_FALSE(bed.ed().selectedPart().has_value()) << "stepped back onto its own start";
}

TEST(AudioClipEditorSelection, ShiftArrowsSelectFromNothingAndTheStripFollowsWithoutGrowingAgain) {
    AnimateOffScreen animate;
    SelectBed bed;
    EXPECT_TRUE(bed.ed().keyPressed(kShiftRight));
    EXPECT_DOUBLE_EQ(bed.from(), 0.0);
    EXPECT_DOUBLE_EQ(bed.to(), 1.0);
    ASSERT_TRUE(bed.strip().isMovingForTest());
    bed.strip().completeForTest();
    bed.ed().keyPressed(kShiftRight);
    EXPECT_DOUBLE_EQ(bed.to(), 2.0);
    EXPECT_FALSE(bed.strip().isMovingForTest());
    EXPECT_FLOAT_EQ(bed.strip().scaleForTest(), 1.0f);
}

TEST(AudioClipEditorSelection, AStepOffTheGridLandsOnTheNextLineNotBeyondIt) {
    SelectBed bed;
    bed.doc.resizeClip(bed.audio, 7.3);
    bed.panel.closeAudioClipEditor();
    bed.panel.openAudioClipEditor(bed.audio);
    select(bed.ed(), 5.0, 7.4);
    bed.ed().keyPressed(kShiftLeft);
    EXPECT_DOUBLE_EQ(bed.to(), 7.0);
}

TEST(AudioClipEditorSelection, AHandleTakesThePressBeforeASelectionInTheSelectToolOnly) {
    SelectBed bed;
    const auto at = bed.handleCentre(Handle::Gain);
    const auto pressHandle = [&] { bed.ed().mouseDown(makeTimelineMouseEvent(bed.ed(), at, leftButton(), false, at)); };
    const auto let = [&] { bed.ed().mouseUp(makeClickEvent(bed.ed(), at)); };
    pressHandle();
    EXPECT_TRUE(bed.ed().getHandles().isDragging());
    EXPECT_FALSE(bed.ed().selection().isDragging());
    let();
    bed.panel.setActiveTool(EditTool::Range);
    pressHandle();
    EXPECT_FALSE(bed.ed().getHandles().isDragging());
    EXPECT_TRUE(bed.ed().selection().isDragging());
    let();
}

TEST(AudioClipEditorSelection, EscapeCancelsTheDragThenClearsThenCloses) {
    SelectBed bed;
    select(bed.ed(), 1.0, 3.0);
    press(bed.ed(), 5.0);
    dragTo(bed.ed(), 5.0, 7.0);
    EXPECT_TRUE(bed.ed().keyPressed(kEscape));
    EXPECT_DOUBLE_EQ(bed.from(), 1.0) << "the selection from before the drag is back";
    dragTo(bed.ed(), 5.0, 8.0);
    release(bed.ed(), 5.0, 8.0);
    EXPECT_DOUBLE_EQ(bed.to(), 3.0) << "a cancelled drag stays cancelled while the button is held";
    EXPECT_TRUE(bed.ed().keyPressed(kEscape));
    EXPECT_FALSE(bed.ed().selectedPart().has_value());
    EXPECT_TRUE(bed.ed().isOpen());
    EXPECT_TRUE(bed.ed().keyPressed(kEscape));
    EXPECT_FALSE(bed.ed().isOpen());
}

TEST(AudioClipEditorSelection, ACuttingToolLetsTheSelectionGoAndTheRangeToolKeepsIt) {
    SelectBed bed;
    select(bed.ed(), 1.0, 3.0);
    bed.panel.setActiveTool(EditTool::Range);
    EXPECT_TRUE(bed.ed().selectedPart().has_value());
    bed.panel.setActiveTool(EditTool::Split);
    EXPECT_FALSE(bed.ed().selectedPart().has_value());
}

// ---- The edits ----
TEST(AudioClipEditorSelection, DeleteLeavesAGapAndUndoesInOneStep) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    EXPECT_TRUE(bed.ed().keyPressed(kDelete));
    EXPECT_EQ(bed.layout(), "0-2 4-8");
    EXPECT_FALSE(bed.ed().selectedPart().has_value());
    EXPECT_NE(bed.doc.getClip(bed.midi), nullptr);
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.layout(), "0-8");
    EXPECT_FALSE(bed.undo.canUndo());
}

TEST(AudioClipEditorSelection, KeepOnlyThisRemovesTheRestAndUndoesInOneStep) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    EXPECT_TRUE(bed.ed().keyPressed(kKeep));
    EXPECT_EQ(bed.layout(), "2-4");
    EXPECT_DOUBLE_EQ(bed.ed().getSpan().end, 8.0) << "the view keeps showing where the rest was";
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.layout(), "0-8");
    EXPECT_FALSE(bed.undo.canUndo());
    juce::String said;
    bed.ed().onShowMessage = [&said](const juce::String& text) { said = text; };
    EXPECT_TRUE(bed.ed().keyPressed(kKeep));
    EXPECT_EQ(said, "Select a part of the audio first") << "nothing selected: the key says what it needs";
    EXPECT_FALSE(bed.undo.canUndo());
}

TEST(AudioClipEditorSelection, SplitAtEdgesCutsBothEdgesAndMakesThePartCurrent) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    bed.ed().applySelectionEdit(Edit::SplitAtEdges);
    EXPECT_EQ(bed.layout(), "0-2 2-4 4-8");
    EXPECT_DOUBLE_EQ(bed.doc.getClip(bed.ed().getClipId())->startBeat, 2.0);
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.layout(), "0-8");
    EXPECT_FALSE(bed.undo.canUndo());
}

TEST(AudioClipEditorSelection, AnEditThatWouldDoNothingOrLoseEverythingIsOff) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    bed.ed().applySelectionEdit(Edit::Delete);
    select(bed.ed(), 2.0, 4.0); // the gap
    for (const auto edit : {Edit::Delete, Edit::KeepOnly, Edit::SplitAtEdges})
        EXPECT_FALSE(bed.ed().canApplySelectionEdit(edit));
    EXPECT_FALSE(bed.strip().buttonFor("audioEditorSelectionKeep")->isEnabled());
    EXPECT_TRUE(bed.ed().keyPressed(kKeep));
    EXPECT_TRUE(bed.ed().keyPressed(kDelete));
    EXPECT_EQ(bed.layout(), "0-2 4-8");
    select(bed.ed(), 0.0, 2.0); // exactly one piece
    EXPECT_FALSE(bed.ed().canApplySelectionEdit(Edit::SplitAtEdges));
    EXPECT_TRUE(bed.ed().canApplySelectionEdit(Edit::Delete));
    EXPECT_TRUE(bed.ed().canApplySelectionEdit(Edit::KeepOnly));
    select(bed.ed(), 0.0, 8.0); // all of it
    EXPECT_FALSE(bed.ed().canApplySelectionEdit(Edit::KeepOnly));
}

TEST(AudioClipEditorSelection, AClipLyingOverThePiecesIsNotCut) {
    SelectBed bed;
    const auto other = bed.doc.addClip(bed.audioTrack, 3.0, 8.0, "Over");
    bed.doc.setClipAsset(other, "Audio/tone.wav", 0.0);
    select(bed.ed(), 2.0, 5.0);
    bed.ed().applySelectionEdit(Edit::Delete);
    EXPECT_EQ(bed.layout(), "0-2 5-8");
    EXPECT_DOUBLE_EQ(bed.doc.getClip(other)->startBeat, 3.0);
    EXPECT_DOUBLE_EQ(bed.doc.getClip(other)->lengthBeats, 8.0);
}

TEST(AudioClipEditorSelection, PLoopsTheSelectedPartElseAllOfIt) {
    SelectBed bed;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    bed.panel.setTransport(&engine.getTransport());
    synth::OfflineTransportDriver driver(engine, 48000.0, 512, 2);
    const auto loop = [&] {
        EXPECT_TRUE(bed.panel.keyPressed(juce::KeyPress('p', juce::ModifierKeys(), 'p')));
        driver.renderBlocks(1);
        return engine.getTransport().getPositionSnapshot();
    };
    select(bed.ed(), 2.0, 4.0);
    EXPECT_DOUBLE_EQ(loop().loopStartPpq, 2.0);
    EXPECT_DOUBLE_EQ(loop().loopEndPpq, 4.0);
    bed.ed().keyPressed(kEscape);
    EXPECT_DOUBLE_EQ(loop().loopEndPpq, 8.0);
    bed.panel.setTransport(nullptr);
    engine.releaseFromHost();
}

// ---- The strip, the menu and the keys ----
TEST(AudioClipEditorSelection, TabWalksTheStripsButtonsAndTheirKeysStayInTheEditor) {
    SelectBed bed;
    EXPECT_EQ(bed.ed().getTabWalk().getStops().size(), 2u); // the back chip and the Pitch box
    select(bed.ed(), 2.0, 4.0);
    juce::StringArray names;
    for (auto* stop : bed.ed().getTabWalk().getStops())
        names.add(stop->getTitle());
    EXPECT_TRUE(names.joinIntoString(",").startsWith("Delete,Keep only this,Split at edges,"));
    juce::Component* now = bed.strip().buttonFor("audioEditorSelectionSplit");
    bed.ed().getTabWalk().setFocusHooksForTest({[&] { return now; }, [&](juce::Component& target) { now = &target; }});
    EXPECT_TRUE(bed.ed().keyPressed(kShiftRight)) << "selecting goes on from the strip";
    EXPECT_DOUBLE_EQ(bed.to(), 5.0);
    EXPECT_FALSE(bed.ed().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space is still play";
    EXPECT_TRUE(bed.ed().keyPressed(kDelete));
    EXPECT_EQ(bed.layout(), "0-2 5-8");
    now = &bed.ed().getBackButton();
    EXPECT_TRUE(bed.ed().keyPressed(kDelete)) << "never on to the hidden lanes";
    EXPECT_EQ(bed.layout(), "0-2 5-8");
}

// Arrows go round inside the strip, past greyed buttons; the back chip is not part of it, and Down goes back to the
// waveform. The buttons never use the plain arrows, so the editor's own walk is what hears them.
TEST(AudioClipEditorSelection, ArrowsGoRoundInsideTheStripAndDownLeavesIt) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    const auto stops = bed.strip().stops();
    ASSERT_GE(stops.size(), 3u);
    juce::Component* now = stops.back();
    bed.ed().getTabWalk().setFocusHooksForTest({[&] { return now; }, [&](juce::Component& target) { now = &target; }});
    const auto arrow = [&](int code) { return bed.ed().getTabWalk().keyPressed(juce::KeyPress(code), &bed.ed()); };
    for (auto* stop : stops)
        stop->setEnabled(true);
    EXPECT_TRUE(arrow(juce::KeyPress::rightKey));
    EXPECT_EQ(now, stops.front()) << "Right on the last button goes to the first, not the back chip";
    EXPECT_TRUE(arrow(juce::KeyPress::leftKey));
    EXPECT_EQ(now, stops.back());
    EXPECT_TRUE(arrow(juce::KeyPress::homeKey));
    EXPECT_EQ(now, stops.front());
    EXPECT_TRUE(arrow(juce::KeyPress::endKey));
    EXPECT_EQ(now, stops.back());

    stops.front()->setEnabled(false);
    stops.back()->setEnabled(false);
    now = stops[1];
    EXPECT_TRUE(arrow(juce::KeyPress::leftKey));
    EXPECT_EQ(now, stops[stops.size() - 2]);
    EXPECT_TRUE(arrow(juce::KeyPress::rightKey));
    EXPECT_EQ(now, stops[1]);
    for (auto* stop : stops)
        stop->setEnabled(stop == stops[1]);
    EXPECT_TRUE(arrow(juce::KeyPress::rightKey));
    EXPECT_EQ(now, stops[1]);

    EXPECT_TRUE(arrow(juce::KeyPress::downKey));
    EXPECT_EQ(now, &bed.ed()) << "Down goes back to the waveform";
    now = stops[1];
    EXPECT_TRUE(bed.ed().keyPressed(kEscape));
    EXPECT_FALSE(bed.strip().isShown()) << "Escape lets the part go, and the strip with it";
}

TEST(AudioClipEditorSelection, AStripButtonDoesItsEditAndNamesItsKey) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    auto* keep = bed.strip().buttonFor("audioEditorSelectionKeep");
    ASSERT_NE(keep, nullptr);
    EXPECT_TRUE(keep->getTooltip().contains("K)")) << keep->getTooltip();
    keep->onClick();
    EXPECT_EQ(bed.layout(), "2-4");
}

TEST(AudioClipEditorSelection, TheKeepKeyIsFreeForItsAction) {
    ShortcutManager manager;
    const auto key = manager.getBinding("timelineClipKeepSelection");
    ASSERT_TRUE(key == kKeep);
    for (const auto& action : manager.getActionIds())
        if (action != "timelineClipKeepSelection")
            EXPECT_FALSE(manager.getBinding(action) == key) << action;
}

TEST(AudioClipEditorSelection, TheMenuOffersTheSameEdits) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    juce::StringArray rows;
    const auto menu = bed.ed().buildSelectionMenu();
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        rows.add(it.getItem().text);
    EXPECT_EQ(rows.joinIntoString(","),
              "Delete,Keep only this,Split at edges,Reverse,Normalize,Normalize to...,Fade in shape,Fade out shape");
}

TEST(AudioClipEditorSelection, AScreenReaderHearsWhatIsSelected) {
    SelectBed bed;
    EXPECT_FALSE(bed.ed().getAccessibilityValueText().contains("selected"));
    select(bed.ed(), 2.0, 4.0);
    EXPECT_TRUE(bed.ed().getAccessibilityValueText().endsWith("selected beat 3.00 to 5.00"));
}

TEST(AudioClipEditorSelection, ZoomAndScrollCarryTheStripAndItLeavesWithThePart) {
    SelectBed bed;
    select(bed.ed(), 1.0, 2.0);
    bed.ed().zoomHorizontal(4.0);
    bed.ed().viewport().fit().stop();
    bed.ed().viewport().scrollPixels(-1.0e6);
    EXPECT_TRUE(bed.strip().isShown());
    EXPECT_NEAR(bed.strip().getBounds().getCentreX(), bed.ed().beatToX(1.5), 1.0);
    bed.ed().viewport().scrollPixels(1.0e6);
    EXPECT_FALSE(bed.strip().isShown());
    EXPECT_TRUE(bed.ed().selectedPart().has_value());
    bed.ed().viewport().scrollPixels(-1.0e6);
    EXPECT_TRUE(bed.strip().isShown());
}

TEST(AudioClipEditorSelection, ANarrowEditorKeepsTheStripInsideAsIcons) {
    SelectBed bed;
    select(bed.ed(), 1.0, 2.0);
    const int wide = bed.strip().getWidth();
    bed.panel.setSize(420, 360);
    ASSERT_LT(bed.ed().getWidth(), wide);
    EXPECT_LT(bed.strip().getWidth(), wide);
    EXPECT_TRUE(bed.ed().getLocalBounds().contains(bed.strip().getBounds()));
    EXPECT_TRUE(bed.strip().buttonFor("audioEditorSelectionKeep")->getTooltip().containsIgnoreCase("keep only this"));
}

TEST(AudioClipEditorSelection, TheStripsButtonsAreWholeNeutralChipsLikeTheTimelinesTools) {
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    auto& strip = bed.strip();
    ASSERT_FALSE(strip.stops().empty());
    for (auto* stop : strip.stops()) {
        const auto* button = dynamic_cast<synth::ui::ToolbarButton*>(stop);
        ASSERT_NE(button, nullptr);
        EXPECT_TRUE(button->isNeutral()) << button->getTitle();
        EXPECT_GE((float)button->getHeight(),
                  synth::ui::neutralChipSpec(synth::ui::ToolbarButtonLayout::InlineStrip).height);
        EXPECT_GE(button->getWidth(), button->getPreferredWidth()) << button->getTitle();
        EXPECT_TRUE(strip.getLocalBounds().contains(button->getBounds())) << button->getTitle();
    }
}

// ---- Motion ----
TEST(AudioClipEditorSelection, TheStripGrowsAndShrinksAndNeverTakesAClickWhileLeaving) {
    AnimateOffScreen animate;
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    ASSERT_TRUE(bed.strip().isMovingForTest());
    EXPECT_FLOAT_EQ(bed.strip().scaleForTest(), synth::ui::popup_motion::kGrowInStartScale);
    EXPECT_FLOAT_EQ(bed.strip().getAlpha(), 0.0f);
    bed.strip().completeForTest();
    EXPECT_FLOAT_EQ(bed.strip().getAlpha(), 1.0f);
    bed.ed().keyPressed(kEscape);
    EXPECT_TRUE(bed.strip().isVisible());
    EXPECT_TRUE(bed.ed().getTabWalk().getStops().size() == 2u); // the back chip and the Pitch box
    bool self = true, children = true;
    bed.strip().getInterceptsMouseClicks(self, children);
    EXPECT_FALSE(self || children);
    EXPECT_FLOAT_EQ(bed.ed().selection().leavingWashAlphaForTest(), 1.0f);
    bed.strip().stepForTest(synth::ui::popup_motion::kGrowOutMs * 0.7);
    EXPECT_LT(bed.strip().scaleForTest(), 1.0f);
    bed.ed().selection().completeMotionForTest();
    EXPECT_FALSE(bed.strip().isVisible());
    EXPECT_FLOAT_EQ(bed.ed().selection().leavingWashAlphaForTest(), 0.0f);
}

TEST(AudioClipEditorSelection, ReduceMotionFadesTheStripWithoutScalingIt) {
    AnimateOffScreen animate;
    synth::ui::setReducedMotionForTest(true);
    SelectBed bed;
    select(bed.ed(), 2.0, 4.0);
    ASSERT_TRUE(bed.strip().isMovingForTest());
    EXPECT_FLOAT_EQ(bed.strip().getAlpha(), 0.0f);
    EXPECT_FLOAT_EQ(bed.strip().scaleForTest(), 1.0f);
    bed.strip().stepForTest(synth::ui::popup_motion::kReducedMs * 0.5);
    EXPECT_FLOAT_EQ(bed.strip().scaleForTest(), 1.0f);
    EXPECT_GT(bed.strip().getAlpha(), 0.0f);
    bed.strip().completeForTest();
}

TEST(AudioClipEditorSelection, ThePartIsWashedInTheTextColourAndNothingOutsideItIs) {
    SelectBed bed;
    const auto shot = [&] {
        juce::Image image(juce::Image::ARGB, bed.ed().getWidth(), bed.ed().getHeight(), true,
                          juce::SoftwareImageType());
        juce::Graphics g(image);
        bed.ed().paint(g);
        return image;
    };
    const auto before = shot();
    select(bed.ed(), 2.0, 4.0);
    const auto after = shot();
    const int y = bed.ed().clipBodyBounds().getBottom() - 6;
    const auto at = [&](const juce::Image& image, double beat) {
        return image.getPixelAt((int)bed.ed().beatToX(beat), y);
    };
    EXPECT_NE(at(before, 3.0), at(after, 3.0));
    EXPECT_EQ(at(before, 1.0), at(after, 1.0));
    EXPECT_EQ(at(before, 6.0), at(after, 6.0));
}

TEST(AudioClipEditorSelection, ADragHeldAtAnEdgeScrollsTheViewAndSelectsOn) {
    SelectBed bed;
    bed.ed().zoomHorizontal(4.0);
    bed.ed().viewport().fit().stop();
    bed.panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off; // a beat is wider than the scroll
    auto& editor = bed.ed();
    juce::Point<float> from, at;
    const auto pressAt = [&](float x) {
        editor.viewport().scrollPixels(-1.0e6);
        from = at = {x, (float)editor.getHeight() * 0.6f};
        editor.mouseDown(makeTimelineMouseEvent(editor, from, leftButton(), false, from));
    };
    const auto drag = [&](float x) {
        at.x = x;
        editor.mouseDrag(makeTimelineMouseEvent(editor, at, leftButton(), true, from));
    };
    const auto let = [&] { editor.mouseUp(makeTimelineMouseEvent(editor, at, leftButton(), true, from)); };
    const auto where = [&] { return editor.getViewState().firstVisibleBeat; };
    const float width = (float)editor.getWidth();

    viewport_drag_follow::expectPressInZoneHoldsStill({[&] {
                                                           pressAt(width - 12.0f);
                                                           drag(from.x);
                                                       },
                                                       [&] {
                                                           drag(at.x);
                                                           editor.tickEdgeScrollForTest();
                                                       },
                                                       [&] { drag(at.x + 6.0f); }, where, let});
    viewport_drag_follow::expectPastWindowFollows(
        {[&] { pressAt(width * 0.5f); }, [&](float past) { drag(width + past); },
         [&] { editor.tickEdgeScrollForTest(); }, where, [&] { return editor.beatToX(bed.to()) <= width + 0.5; }, let});
    EXPECT_GT(bed.to(), 2.2) << "the selection reached what scrolled in, with the pointer held still";
    EXPECT_FALSE(editor.isEdgeScrollRunningForTest());
}

// ---- What each edit sounds like ----
namespace {
juce::AudioBuffer<float> renderPartEdit(Edit edit) {
    return renderAfter([edit](auto& panel) {
        panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Off;
        auto& editor = panel.getAudioClipEditor();
        editor.selection().extendFrom(0.5, 1.25);
        editor.applySelectionEdit(edit);
    });
}
} // namespace

TEST(AudioClipEditorSelectionAudio, DeleteIsSilentInThePartAndTheRestPlaysWhereItWas) {
    EXPECT_EQ(badSamples(renderPartEdit(Edit::Delete), {{0.0, 0.5}, {1.25, 2.0}}), 0);
}

TEST(AudioClipEditorSelectionAudio, KeepOnlyThisPlaysThePartWhereItWasAndNothingElse) {
    EXPECT_EQ(badSamples(renderPartEdit(Edit::KeepOnly), {{0.5, 1.25}}), 0);
}

TEST(AudioClipEditorSelectionAudio, SplitAtEdgesChangesNothingYouHear) {
    EXPECT_EQ(badSamples(renderPartEdit(Edit::SplitAtEdges), {{0.0, 2.0}}), 0);
}

} // namespace audio_editor_tests
