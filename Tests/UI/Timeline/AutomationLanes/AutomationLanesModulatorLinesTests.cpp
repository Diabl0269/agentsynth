// AutomationLanesModulatorLinesTests.cpp -- the two lines of an LFO's modulator row: Sync cross-fades the note menu and
// the Hz bar in one slot and moves nothing else, the row's height is all that hides the second line, a hidden control
// takes no click and no focus, Tab / Return / Left / Right, and rows from older projects. Headless, against a stub
// host; motion is stepped by hand.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AutomationLanesModulatorHost.h"
#include "Modules/LfoRateDivisions.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/RowTabWalk.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRateLine.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"
#include <algorithm>
#include <map>

using namespace modulator_rows_test;
using synth::TrackKind;
using synth::ui::ModulatorRateLine;
using synth::ui::ModulatorRow;

namespace {

constexpr int kLfoRow = synth::ui::ModulatorRow::baseHeight(true);

// "Bass" with an open cutoff lane carrying `count` LFO rows.
struct LineScene : HostedLanes {
    synth::TrackId bass;
    synth::LaneId cutoff;

    explicit LineScene(int count = 1) {
        for (int i = 1; i <= count; ++i) {
            const auto n = juce::String(i);
            host.modulators.push_back(lfoInfo(n));
            host.values["lfo-" + n + ".mode"] = 1.0f;
            host.values["lfo-" + n + ".rateHz"] = 1.0f;
            host.values["atten-" + n + ".amount"] = 0.5f;
        }
        bass = f.doc.addTrack(TrackKind::Midi, "Bass");
        cutoff = f.addLane(bass, "cutoff");
        f.panel.setTrackAutomationExpanded(bass, true);
    }

    ModulatorRow& row(int i = 0) { return *f.panel.modulatorRowForTest(cutoff, i); }
    synth::ui::TimelineAutomationLanes& lanes() { return f.panel.getAutomationLanes(); }
    int height(int i = 0) { return f.panel.modulatorRowBoundsForTest(cutoff, i).getHeight(); }
    void setHeight(int px, int i = 0) {
        f.doc.setModulatorHeightScale(cutoff, "atten-" + juce::String(i + 1), (double)px / (double)kLfoRow);
        lanes().stepBlockMotionForTest(1.0f);
        f.panel.resized();
    }
    bool press(int keyCode, int i = 0) { return row(i).keyPressed(juce::KeyPress(keyCode)); }
    bool pressAlt(int keyCode, int i = 0) {
        return row(i).keyPressed(juce::KeyPress(keyCode, juce::ModifierKeys::altModifier, 0));
    }

    // The bounds of every part of the row, in the row's coordinates.
    std::map<juce::String, juce::Rectangle<int>> partBounds(int i = 0) {
        auto& r = row(i);
        return {{"marker", r.getMarkerIcon().getBounds()},
                {"name", r.getNameButton().getBounds()},
                {"chips", r.getControlStrip().getBounds()},
                {"shape", r.getShapeCombo().getBounds()},
                {"sync", r.getLocalArea(&r.getRateLine(), r.getSyncToggle().getBounds())},
                {"note", r.getLocalArea(&r.getRateLine(), r.getSyncRateCombo().getBounds())},
                {"hz", r.getLocalArea(&r.getRateLine(), r.getRateSlider().getBounds())}};
    }
    // What a click at `part`'s centre lands on, through every hitTest on the way.
    juce::Component* hit(juce::Component& part) {
        return f.panel.getComponentAt(f.panel.getLocalPoint(&part, part.getLocalBounds().getCentre()));
    }
    std::vector<juce::String> tabStops(int i = 0) {
        std::vector<juce::String> titles;
        for (auto* c : juce::KeyboardFocusTraverser().getAllComponents(&row(i)))
            titles.push_back(c->getTitle());
        return titles;
    }
};

bool contains(const std::vector<juce::String>& all, const juce::String& one) {
    return std::find(all.begin(), all.end(), one) != all.end();
}

int indexIn(const std::vector<juce::String>& all, const juce::String& one) {
    return (int)(std::find(all.begin(), all.end(), one) - all.begin());
}

int textWidth(const juce::Font& font, const juce::String& text) {
    return juce::GlyphArrangement::getStringWidthInt(font, text);
}

// Every part inside the row's width and none over another, but the two rate controls, which share the slot.
void expectPartsApart(LineScene& s) {
    const auto parts = s.partBounds();
    for (const auto& [a, first] : parts) {
        EXPECT_FALSE(first.isEmpty()) << a;
        EXPECT_GE(first.getX(), 0) << a;
        EXPECT_LE(first.getRight(), s.row().getWidth()) << a;
        for (const auto& [b, second] : parts)
            if (a < b && !(a == "hz" && b == "note"))
                EXPECT_FALSE(first.intersects(second)) << a << " overlaps " << b;
    }
    EXPECT_LE(parts.at("shape").getBottom(), ModulatorRow::kMinHeight) << "the wave stays at the smallest height";
}

// A row too short for its second line carries the amount beside the name, so only the chips give way.
template <class Parts>
Parts withoutChips(Parts parts) {
    parts.erase("chips");
    return parts;
}

} // namespace

// Guards the layout-overlap and label-cut kinds on the two-line row, with the longest name, note value and rate.
TEST(AutomationLanesModulatorLinesTest, NothingOverlapsOrIsCutAtAnyHeightInAnyTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        LineScene s;
        s.f.panel.setLookAndFeel(&lf);
        s.host.modulators[0].sourceTitle = "Wobble LFO 12";
        s.host.values["lfo-1.rateSync"] = (float)synth::lfoRateDivisions().indexOf("1/128D");
        s.host.values["lfo-1.rateHz"] = 20.0f;
        s.host.values["lfo-1.shape"] = 2.0f;
        s.host.values["atten-1.amount"] = -1.0f;
        s.f.panel.refreshModulators();
        for (const bool synced : {true, false}) {
            s.host.values["lfo-1.mode"] = synced ? 1.0f : 0.0f;
            s.row().refreshValues();
            for (const int px : {22, 27, 33, 40, 160}) {
                SCOPED_TRACE(theme.name + (synced ? ", synced, " : ", Hz, ") + juce::String(px) + " px");
                s.setHeight(px);
                ASSERT_EQ(s.row().getHeight(), px);
                expectPartsApart(s);
            }
        }
        auto& note = s.row().getSyncRateCombo();
        auto& hz = s.row().getRateSlider();
        EXPECT_EQ(note.getText(), "1/128D");
        EXPECT_LE(textWidth(lf.getComboBoxFont(note), "1/128D"), note.getWidth() - note.getHeight());
        EXPECT_EQ(hz.getTextFromValue(hz.getValue()), "20.0 Hz");
        EXPECT_LE(textWidth(juce::Font(juce::FontOptions(9.5f)), "20.0 Hz"), ModulatorRateLine::kReadoutWidth);
        s.f.panel.setLookAndFeel(nullptr);
    }
}

TEST(AutomationLanesModulatorLinesTest, SyncMovesNothingAndCrossFadesTheRateInItsSlot) {
    LineScene s;
    FadeAnimateGuard animate;
    auto& line = s.row().getRateLine();
    auto& note = s.row().getSyncRateCombo();
    auto& hz = s.row().getRateSlider();
    const auto before = s.partBounds();
    ASSERT_TRUE(note.isVisible());
    ASSERT_FALSE(hz.isVisible());

    clickButton(s.row().getSyncToggle());
    EXPECT_FLOAT_EQ(s.host.values["lfo-1.mode"], 0.0f);
    EXPECT_TRUE(line.isFading());
    line.stepFadeForTest(60.0);
    EXPECT_GT(note.getAlpha(), 0.0f);
    EXPECT_LT(note.getAlpha(), 1.0f);
    EXPECT_NEAR(note.getAlpha() + hz.getAlpha(), 1.0f, 0.01f);
    EXPECT_EQ(s.partBounds(), before) << "mid-fade";
    EXPECT_FALSE(note.getWantsKeyboardFocus()) << "the one going is not usable";
    EXPECT_TRUE(hz.getWantsKeyboardFocus());

    line.stepFadeForTest(160.0);
    EXPECT_FALSE(line.isFading());
    EXPECT_FALSE(note.isVisible());
    EXPECT_EQ(hz.getAlpha(), 1.0f);
    EXPECT_EQ(s.partBounds(), before);
}

TEST(AutomationLanesModulatorLinesTest, SyncSwapsAtOnceUnderReduceMotion) {
    LineScene s;
    FadeAnimateGuard reduced(synth::ui::AnimationMode::reduced);
    clickButton(s.row().getSyncToggle());
    EXPECT_FALSE(s.row().getRateLine().isFading());
    EXPECT_FALSE(s.row().getSyncRateCombo().isVisible());
    EXPECT_EQ(s.row().getRateSlider().getAlpha(), 1.0f);
}

TEST(AutomationLanesModulatorLinesTest, TheHeightOnlyFadesTheSecondLine) {
    LineScene s;
    const auto whole = s.partBounds();
    ASSERT_EQ(s.height(), kLfoRow);
    const std::pair<int, float> looks[] = {{40, 1.0f}, {33, 0.55f}, {27, 0.15f}, {22, 0.0f}, {80, 1.0f}};
    for (const auto& [px, opacity] : looks) {
        s.setHeight(px);
        EXPECT_NEAR(s.row().getRateLine().getLineOpacity(), opacity, 0.001f) << px;
        EXPECT_EQ(withoutChips(s.partBounds()), withoutChips(whole)) << px << " px: nothing else moves";
        EXPECT_TRUE(s.row().getShapeCombo().isVisible()) << px;
        EXPECT_EQ(s.row().getAmountText(), "+50%") << px;
    }
}

TEST(AutomationLanesModulatorLinesTest, AFadedControlTakesNoClickAndNoFocusAndComesBack) {
    LineScene s(2);
    auto& sync = s.row().getSyncToggle();
    EXPECT_EQ(s.hit(sync), &sync);
    EXPECT_TRUE(contains(s.tabStops(), "Cutoff LFO sync"));

    s.setHeight(30); // still drawn, too faint to use
    EXPECT_TRUE(sync.isVisible());
    EXPECT_NE(s.hit(sync), &sync);
    EXPECT_FALSE(contains(s.tabStops(), "Cutoff LFO sync"));
    s.setHeight(22);
    EXPECT_FALSE(sync.isVisible());
    EXPECT_FALSE(s.row().getSyncRateCombo().isVisible());
    const auto stops = s.tabStops();
    EXPECT_FALSE(contains(stops, "Cutoff LFO sync"));
    EXPECT_FALSE(contains(stops, "Cutoff LFO sync rate"));
    EXPECT_TRUE(contains(stops, "Cutoff LFO shape")) << "the top line keeps its stops";
    EXPECT_EQ(s.hit(s.row().getShapeCombo()), &s.row().getShapeCombo());

    s.setHeight(40);
    EXPECT_EQ(s.hit(sync), &sync);
    EXPECT_TRUE(contains(s.tabStops(), "Cutoff LFO sync rate"));
}

// The last row's strip is lifted off the track's own, right over the second line: the controls win there.
TEST(AutomationLanesModulatorLinesTest, TheResizeStripNeverCoversAControlAndIsAlwaysThere) {
    LineScene s(2);
    for (int i = 0; i < 2; ++i)
        for (const int px : {22, 40}) {
            SCOPED_TRACE("row " + juce::String(i) + ", " + juce::String(px) + " px");
            s.setHeight(px, i);
            EXPECT_EQ(s.hit(s.row(i).getShapeCombo()), &s.row(i).getShapeCombo());
            if (px == 40)
                EXPECT_EQ(s.hit(s.row(i).getSyncToggle()), &s.row(i).getSyncToggle());
            auto* strip = s.lanes().heightHandleFor(s.cutoff, i);
            ASSERT_NE(strip, nullptr);
            const juce::Point<int> clear(4, strip->getHeight() - 2); // in the indent, left of every control
            EXPECT_EQ(s.f.panel.getComponentAt(s.f.panel.getLocalPoint(strip, clear)), strip);
        }
}

TEST(AutomationLanesModulatorLinesTest, TabGoesNameChipsShapeSyncRate) {
    LineScene s;
    s.host.values["lfo-1.mode"] = 0.0f;
    s.row().refreshValues();
    s.row().getNameButton().setEnabled(true); // the stub host cannot swap a source
    const auto stops = s.tabStops();
    const int name = indexIn(stops, s.row().getNameButton().getTitle());
    const int shape = indexIn(stops, "Cutoff LFO shape");
    const int sync = indexIn(stops, "Cutoff LFO sync");
    const int rate = indexIn(stops, "Cutoff LFO rate");
    ASSERT_LT(rate, (int)stops.size());
    EXPECT_EQ(name, 0);
    EXPECT_GT(shape, name + 1) << "the chips stand between the name and the shape";
    EXPECT_EQ(sync, shape + 1);
    EXPECT_EQ(rate, sync + 1);
    EXPECT_FALSE(contains(stops, "Cutoff LFO sync rate")) << "the hidden rate control is no stop";
}

// Tab is the app's step to its next area: only the row's own walk makes its controls reachable.
TEST(AutomationLanesModulatorLinesTest, TabWalksTheRowsControlsThenLeavesIt) {
    LineScene s;
    auto& row = s.row();
    std::vector<juce::Component*> forward;
    for (juce::Component* at = &row; at != nullptr; at = synth::ui::rowTabTarget(row, at, true))
        forward.push_back(at);
    ASSERT_GE(forward.size(), 5u);
    EXPECT_EQ(forward.front(), &row);
    EXPECT_EQ(forward[forward.size() - 3], &row.getShapeCombo());
    EXPECT_EQ(forward[forward.size() - 2], &row.getSyncToggle());
    EXPECT_EQ(forward.back(), &row.getSyncRateCombo());
    std::vector<juce::Component*> back;
    for (juce::Component* at = forward.back(); at != nullptr; at = synth::ui::rowTabTarget(row, at, false))
        back.insert(back.begin(), at);
    EXPECT_EQ(back, forward) << "Shift+Tab is the way back, to the row and then out";

    s.setHeight(22);
    EXPECT_EQ(synth::ui::rowTabTarget(row, &row.getShapeCombo(), true), nullptr) << "a faded control is no stop";
}

TEST(AutomationLanesModulatorLinesTest, ReturnPressesSync) {
    LineScene s;
    auto& sync = static_cast<juce::Component&>(s.row().getSyncToggle());
    sync.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    synth::test::waitUntil([&] { return s.host.values["lfo-1.mode"] == 0.0f; }); // a button's key press is posted
    EXPECT_FLOAT_EQ(s.host.values["lfo-1.mode"], 0.0f);
}

TEST(AutomationLanesModulatorLinesTest, LeftGoesToTheSmallestAndRightBackAsUndoSteps) {
    LineScene s(2);
    s.setHeight(60);
    EXPECT_FALSE(s.press(juce::KeyPress::rightKey)) << "nothing to go back to";
    EXPECT_TRUE(s.press(juce::KeyPress::leftKey));
    EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
    EXPECT_EQ(s.height(1), kLfoRow) << "only this row";
    EXPECT_FALSE(s.press(juce::KeyPress::leftKey)) << "already there";
    EXPECT_TRUE(s.press(juce::KeyPress::rightKey));
    EXPECT_EQ(s.height(), 60) << "the height it had";
    ASSERT_TRUE(s.f.undo.undo());
    EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
    ASSERT_TRUE(s.f.undo.undo());
    EXPECT_EQ(s.height(), 60);
}

TEST(AutomationLanesModulatorLinesTest, TheOptionKeysReachTheSmallestAndLeaveItOnTheFirstPress) {
    LineScene s;
    for (int i = 0; i < 8; ++i)
        s.pressAlt('-');
    EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
    EXPECT_TRUE(s.pressAlt('='));
    EXPECT_GT(s.height(), ModulatorRow::kMinHeight);
    EXPECT_TRUE(s.pressAlt('0'));
    EXPECT_EQ(s.height(), kLfoRow);
}

// The smallest is the smallest at every vertical zoom, and Right goes back to the row's own height at that zoom.
TEST(AutomationLanesModulatorLinesTest, TheSmallestHoldsAtEveryZoomAndRightShowsBothLines) {
    for (const double zoom : {0.5, 1.0, 3.0}) {
        SCOPED_TRACE("zoom " + juce::String(zoom));
        LineScene s;
        s.f.doc.setModulatorHeightScale(s.cutoff, "atten-1", 0.0); // saved at its smallest: no earlier height known
        s.f.panel.getViewState().rowHeightScale = 1.0;
        s.f.panel.zoomTimelineVertical(zoom);
        s.f.panel.resized();
        ASSERT_NEAR(s.f.panel.getViewState().rowHeightScale, zoom, 1.0e-6);
        EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
        s.f.doc.setModulatorHeightScale(s.cutoff, "atten-1", 0.0);
        EXPECT_TRUE(s.press(juce::KeyPress::rightKey));
        const int back = juce::roundToInt((double)kLfoRow * zoom);
        EXPECT_EQ(s.height(), back);
        if (back >= ModulatorRow::kBaseHeight)
            EXPECT_EQ(s.row().getRateLine().getLineOpacity(), 1.0f);
    }
}

TEST(AutomationLanesModulatorLinesTest, ShrinkingAndItsUndoEaseThroughTheHeightsBetween) {
    LineScene s(2);
    FadeAnimateGuard animate;
    const auto parts = s.partBounds();
    const auto midway = [&](const char* what, float eased) {
        SCOPED_TRACE(what);
        EXPECT_TRUE(s.lanes().isBlockMotionAnimating());
        s.lanes().stepBlockMotionForTest(eased); // to a height where the rate line is half faded
        EXPECT_GT(s.height(), ModulatorRow::kMinHeight);
        EXPECT_LT(s.height(), kLfoRow);
        const float opacity = s.row().getRateLine().getLineOpacity();
        EXPECT_GT(opacity, 0.0f);
        EXPECT_LT(opacity, 1.0f);
        EXPECT_NEAR(opacity, ModulatorRateLine::opacityAt(s.height()), 0.001f) << "the fade follows the height";
        EXPECT_EQ(withoutChips(s.partBounds()), withoutChips(parts));
        s.lanes().stepBlockMotionForTest(1.0f);
        EXPECT_FALSE(s.lanes().isBlockMotionAnimating());
    };
    ASSERT_TRUE(s.press(juce::KeyPress::leftKey));
    EXPECT_EQ(s.height(), kLfoRow) << "it starts where it was";
    midway("shrink", 0.6f);
    EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
    ASSERT_TRUE(s.f.undo.undo());
    midway("undo", 0.3f);
    EXPECT_EQ(s.height(), kLfoRow);
    EXPECT_EQ(s.row().getRateLine().getLineOpacity(), 1.0f);
}

TEST(AutomationLanesModulatorLinesTest, ShrinkingLandsAtOnceUnderReduceMotion) {
    LineScene s;
    FadeAnimateGuard reduced(synth::ui::AnimationMode::reduced);
    ASSERT_TRUE(s.press(juce::KeyPress::leftKey));
    EXPECT_FALSE(s.lanes().isBlockMotionAnimating());
    EXPECT_EQ(s.height(), ModulatorRow::kMinHeight);
    EXPECT_EQ(s.row().getRateLine().getLineOpacity(), 0.0f);
}

TEST(AutomationLanesModulatorLinesTest, ARowWithNoLfoHasTheTopLineAloneAndLinesItsAmountUp) {
    LineScene s(2);
    s.host.modulators[1].isLfo = false;
    s.host.modulators[1].isEnvelope = true;
    s.host.modulators[1].sourceTitle = "ADSR";
    s.f.panel.setTrackAutomationExpanded(s.bass, false);
    s.f.panel.setTrackAutomationExpanded(s.bass, true);
    EXPECT_FALSE(s.row(1).getRateLine().isVisible());
    EXPECT_FALSE(s.row(1).getShapeCombo().isVisible());
    EXPECT_EQ(s.row(1).getControlStrip().getRight(), s.row(0).getControlStrip().getRight());
    EXPECT_EQ(s.row(1).getNameButton().getY(), s.row(0).getNameButton().getY());
}

TEST(AutomationLanesModulatorLinesTest, TheShapeMenuNamesEveryShapeBesideItsPicture) {
    LineScene s;
    auto& shape = s.row().getShapeCombo();
    juce::StringArray names;
    for (int i = 0; i < shape.getNumItems(); ++i)
        names.add(shape.getItemText(i));
    EXPECT_EQ(names, (juce::StringArray{"Sine", "Triangle", "Sawtooth", "Square", "S&H", "Custom"}));
    juce::PopupMenu::MenuItemIterator it(*shape.getRootMenu());
    while (it.next())
        EXPECT_NE(it.getItem().customComponent.get(), nullptr) << it.getItem().text;
}

TEST(AutomationLanesModulatorLinesTest, TheShapeMenuMarksTheCurrentShapeAndOpensUnderTheWave) {
    LineScene s;
    auto& shape = s.row().getShapeCombo();
    shape.showShape(2);
    shape.refreshMenu();
    EXPECT_EQ(shape.getSelectedId(), 3) << "making the rows afresh keeps the choice";
    juce::StringArray marked;
    for (juce::PopupMenu::MenuItemIterator it(*shape.getRootMenu()); it.next();)
        if (it.getItem().isTicked)
            marked.add(it.getItem().text);
    EXPECT_EQ(marked, juce::StringArray{"Sawtooth"});
    const auto options = shape.menuOptions();
    EXPECT_EQ(options.getTargetComponent(), &shape);
    EXPECT_EQ(options.getItemThatMustBeVisible(), 0) << "that would line the current row up over the button";
}

// Rows of a project from before the two-line row: 54 px at scale 1, never saved below a scale of 0.5. The scales load
// as they are, against
// the row's own height: a small one shows its top line and at most a faint rate line, a tall one stays taller.
TEST(AutomationLanesModulatorLinesTest, AnOlderProjectsSmallAndTallRowsOpenAndRoundTrip) {
    LineScene s(2);
    s.f.doc.setModulatorHeightScale(s.cutoff, "atten-1", 0.5);
    s.f.doc.setModulatorHeightScale(s.cutoff, "atten-2", 2.0);
    auto saved = s.f.doc.toVar();
    saved.getProperty("tracks", {})[0].getProperty("lanes", {})[0].getDynamicObject()->setProperty("collapsed", true);
    LineScene fresh(2); // a session that never saw the rows at another height
    for (int trip = 0; trip < 2; ++trip) {
        SCOPED_TRACE(trip);
        ASSERT_TRUE(fresh.f.doc.fromVar(saved));
        fresh.cutoff = fresh.f.doc.getTracks()[0].lanes[0].id;
        fresh.bass = fresh.f.doc.getTracks()[0].id;
        fresh.f.panel.setTrackAutomationExpanded(fresh.bass, false);
        fresh.f.panel.setTrackAutomationExpanded(fresh.bass, true);
        EXPECT_EQ(fresh.height(0), kLfoRow / 2);
        EXPECT_EQ(fresh.height(1), kLfoRow * 2);
        EXPECT_LT(fresh.row(0).getRateLine().getLineOpacity(), 0.5f);
        EXPECT_EQ(fresh.row(1).getRateLine().getLineOpacity(), 1.0f);
        saved = fresh.f.doc.toVar();
    }
    EXPECT_TRUE(fresh.pressAlt('0'));
    EXPECT_EQ(fresh.height(0), kLfoRow);
}
