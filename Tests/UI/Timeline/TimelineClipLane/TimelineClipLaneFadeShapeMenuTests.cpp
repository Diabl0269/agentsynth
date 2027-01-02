// TimelineClipLaneFadeShapeMenuTests.cpp -- the preset fade shapes: which menu a right-click and Shift+F10 reach, the
// tick on the current one, one undo step per choice and the curve gliding to it. No real menu window is ever opened:
// the handles' show hook takes the built menu.
#include "../TimelinePanel/AudioClipEditorTestBed.h"
#include "Timeline/FadeCurve.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include <gtest/gtest.h>

using synth::ui::ClipFadeGainHandles;

namespace {

struct ShapeBed : audio_editor_tests::AudioEditorBed {
    juce::PopupMenu shown;
    int shows = 0;

    ShapeBed() {
        doc.setClipFades(audio, 2.0, 2.0);
        panel.getClipSelection().setSelection({audio});
    }
    ClipFadeGainHandles& handles() { return lane().getHandlesForTest(); }
    void hook(ClipFadeGainHandles& h) {
        h.setShowMenuHookForTest([this](const juce::PopupMenu& menu) {
            shown = menu;
            ++shows;
        });
    }
    void rightClick(juce::Component& on, juce::Point<float> at) {
        const juce::ModifierKeys right(juce::ModifierKeys::rightButtonModifier);
        on.mouseDown(makeTimelineMouseEvent(on, at, right, false, at));
    }
};

juce::String rows(const juce::PopupMenu& menu) {
    juce::StringArray out;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        out.add((it.getItem().isTicked ? "*" : "") + it.getItem().text + (it.getItem().isEnabled ? "" : " (off)"));
    return out.joinIntoString(",");
}

const juce::PopupMenu::Item* find(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        if (it.getItem().text == text)
            return &it.getItem();
    return nullptr;
}

} // namespace

TEST(FadeShapeMenu, ListsTheShapesWithATickOnTheCurrentOne) {
    ShapeBed bed;
    EXPECT_EQ(rows(bed.handles().buildShapeMenu(bed.audio, true)),
              "*Straight,Fast start,Slow start,Gentle fast (+25%),Gentle slow (-25%)");
    bed.doc.setClipFadeCurves(bed.audio, -0.25, 0.25);
    EXPECT_EQ(rows(bed.handles().buildShapeMenu(bed.audio, true)),
              "Straight,Fast start,Slow start,Gentle fast (+25%),*Gentle slow (-25%)");
    EXPECT_EQ(rows(bed.handles().buildShapeMenu(bed.audio, false)),
              "Straight,Fast start,Slow start,Gentle fast (-25%),*Gentle slow (+25%)");
    bed.doc.setClipFades(bed.audio, 0.0, 2.0);
    EXPECT_TRUE(rows(bed.handles().buildShapeMenu(bed.audio, true)).contains("Fast start (off)"));
}

// The names are about time: "fast start" has moved more than half way by a quarter of the fade, "slow start" less
// than a quarter of the way, whichever end of the clip the fade is on.
TEST(FadeShapeMenu, TheNamesAreTrueInTimeForBothFades) {
    ShapeBed bed;
    for (const bool fadeIn : {true, false}) {
        for (const auto* name : {"Fast start", "Slow start"}) {
            bed.doc.setClipFadeCurves(bed.audio, 0.0, 0.0);
            const auto menu = bed.handles().buildShapeMenu(bed.audio, fadeIn);
            ASSERT_NE(find(menu, name), nullptr);
            find(menu, name)->action();
            const double curve = fadeIn ? bed.stored().fadeInCurve : bed.stored().fadeOutCurve;
            // How far the level has travelled a quarter of the way through the fade's own time.
            const double travelled =
                fadeIn ? synth::fadeCurveGain(0.25, curve) : 1.0 - synth::fadeCurveGain(0.75, curve);
            if (juce::String(name) == "Fast start")
                EXPECT_GT(travelled, 0.4) << fadeIn;
            else
                EXPECT_LT(travelled, 0.15) << fadeIn; // a straight fade is at 0.25
        }
    }
}

TEST(FadeShapeMenu, ChoosingAShapeIsOneUndoStepAndTheCurveGlides) {
    ShapeBed bed;
    bed.handles().syncGlide();
    bed.handles().forceGlideForTest(true);
    const int serial = bed.undo.getEditSerial();
    const auto menu = bed.handles().buildShapeMenu(bed.audio, true);
    find(menu, "Fast start")->action();
    EXPECT_EQ(bed.stored().fadeInCurve, 0.6);
    EXPECT_EQ(bed.stored().fadeInBeats, 2.0);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    bed.handles().syncGlide();
    EXPECT_TRUE(bed.handles().isGliding());
    bed.handles().stepGlideForTest(40.0);
    const double drawn = bed.handles().valuesFor(bed.stored()).fadeInCurve;
    EXPECT_GT(drawn, 0.0);
    EXPECT_LT(drawn, 0.6);
    bed.handles().stepGlideForTest(400.0);

    find(menu, "Fast start")->action(); // already set
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
}

TEST(FadeShapeMenu, ARightClickOnAFadeOpensItsShapesOnTheLaneAndInTheEditor) {
    for (const bool inEditor : {false, true}) {
        ShapeBed bed;
        if (inEditor) {
            bed.panel.openAudioClipEditor(bed.audio);
            bed.panel.resized();
        }
        auto& handles = inEditor ? bed.editor().getHandles() : bed.handles();
        juce::Component& surface = inEditor ? (juce::Component&)bed.editor() : (juce::Component&)bed.lane();
        bed.hook(handles);
        bed.doc.setClipFadeCurves(bed.audio, 0.0, 0.25);
        const auto r = handles.rectsForClipForTest(bed.audio);
        bed.rightClick(surface, r.fadeIn.getCentre().toFloat());
        EXPECT_EQ(bed.shows, 1) << inEditor;
        EXPECT_TRUE(rows(bed.shown).startsWith("*Straight")) << rows(bed.shown);
        bed.rightClick(surface, r.curveOut.getCentre().toFloat());
        EXPECT_EQ(bed.shows, 2) << inEditor;
        EXPECT_TRUE(rows(bed.shown).contains("*Gentle slow (+25%)")) << rows(bed.shown);
    }
}

// Only the fade itself: under its slope the clip keeps its own menu, so a clip faded end to end can still be split.
TEST(FadeShapeMenu, UnderTheSlopeIsNotTheFade) {
    ShapeBed bed;
    bed.doc.setClipFades(bed.audio, 8.0, 0.0);
    const auto rect = bed.lane().getClipRect(bed.audio);
    EXPECT_TRUE(bed.handles().fadeAt({rect.getX() + 40, rect.getY() + 16}).has_value()) << "shaded, above the slope";
    EXPECT_FALSE(bed.handles().fadeAt({rect.getRight() - 40, rect.getBottom() - 6}).has_value()) << "below it";
}

// Shift+F10 opens the clip's menu (the lane's, the editor's part menu or the selection menu): all carry the shapes.
TEST(FadeShapeMenu, TheKeyboardMenusCarryBothSubmenus) {
    ShapeBed bed;
    const auto lane = bed.lane().buildClipContextMenu(bed.audio, bed.lane().getClipRect(bed.audio).getCentre());
    bed.panel.openAudioClipEditor(bed.audio);
    for (const auto& menu : {lane, bed.editor().buildPieceMenu(bed.audio, 3.0), bed.editor().buildSelectionMenu()}) {
        EXPECT_NE(find(menu, "Fade in shape"), nullptr);
        EXPECT_NE(find(menu, "Fade out shape"), nullptr);
        EXPECT_NE(find(menu, "Gentle fast (+25%)"), nullptr);
    }
}
