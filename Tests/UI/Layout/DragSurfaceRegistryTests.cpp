// DragSurfaceRegistryTests.cpp -- every class in Source that overrides mouseDrag is named below, with the guard that
// checks its preview against its commit (a drag shows a preview and the release writes the same thing), or the
// reason it has no preview/commit split. A new dragging class that is in neither list fails here by name, so a new
// drag surface cannot ship without choosing its guard. Gaps that are known and ticketed live in kKnownGaps; the list
// may only shrink (docs/layout/undo-glide.md, "Registration").
//
// The second test holds the other drag rule, every drag follows the view (docs/layout/layout.md, "Every drag follows
// the view"): each of the same classes names the test that proves its drag scrolls the view along, or why it cannot
// leave a view; the ones still missing it live in kFollowGaps, which may only shrink.
#include "../SourceScan.h"
#include "PointMarkers/PointMarkerSurfaceNames.h"
#include "TestPaths.h"
#include "UndoGlideSurfaces.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

using synth::test::source_scan::classesOverridingMouseDrag;
using synth::test::source_scan::sourceTexts;

namespace {

// A guard is one of:
//   "clip-edge"                dragEdgeExpectingPreviewEqualsCommit (TimelineClipLaneTestFixture.h)
//   "point-markers:<name>"     an entry of pointSurfaces() (PointMarkers/)
//   "undo-glide:<name>"        an entry of undo_glide_test::surfaces()
//   "test:<Suite.Name>"        another registered test that checks preview == commit for the class
//   "exempt: <reason>"         a drag with no preview/commit split
struct Registered {
    const char* cls;
    std::vector<const char*> guards;
};

struct KnownGap {
    const char* cls;
    const char* ticket;
    const char* what;
};

const char* const kOnCardRows = "test:OnCardEditorRows.TheCommittedLayoutEqualsTheLastPreview";

const std::vector<Registered> kRegistered = {
    // Preview and commit checked by a shared guard.
    {"TimelineClipLaneArea", {"clip-edge"}},
    {"TimelineSectionStrip", {"test:TimelineSectionStripDragFollowTest.ThePreviewIsTheCommitForEveryModeAndPosition"}},
    {"CurveEditorComponent",
     {"undo-glide:Curve editor point", "point-markers:Curve editor point",
      "test:ShapeDrawGesture.PreviewAtTheLastDragEqualsTheCommit"}},
    {"MorphMap", {"undo-glide:Morph map dot", "point-markers:Morph map dot"}},
    {"AutomationLaneEditor",
     {"undo-glide:Automation lane point", "point-markers:Automation lane point",
      "test:AutomationLanesDragKeepsDots.ThePreviewAtTheLastDragFrameIsWhatTheDropCommits",
      "test:AutomationLaneBendDrag.TheLastDrawnFrameIsWhatEveryReleaseCommits"}},
    // Preview and commit checked by a test of their own.
    {"PianoRollComponent",
     {"test:PianoRollDragPreviewCommitTest.ANoteMoveCommitsTheStartsAndPitchesItLastShowed",
      "test:PianoRollDragPreviewCommitTest.ARightEdgeResizeCommitsTheLengthsItLastShowed",
      "test:PianoRollDragPreviewCommitTest.AnOptionDragCopyCommitsTheNotesItsGhostsLastShowed",
      "test:PianoRollNewNoteCellTest.DrawToolStartsInTheClickedCellAndItsPreviewIsWhatIsCommitted"}},
    {"PianoRollVelocityLane",
     {"test:PianoRollVelocityDragPreviewCommitTest.AStickDragCommitsTheVelocitiesItLastShowed",
      "test:PianoRollVelocityDragPreviewCommitTest.AShiftRampCommitsTheVelocitiesItLastShowed"}},
    {"NoteRangePicker",
     {"test:NoteRangeDragPreviewCommit.AnEdgeDragCommitsTheRangeTheLastDragEventDrew",
      "test:NoteRangeDragPreviewCommit.AnEdgeDragWithAScaleCommitsTheScaleNotesTheLastDragEventDrew",
      "test:NoteRangeDragPreviewCommit.ABandDragCommitsTheRangeTheLastDragEventDrew"}},
    {"MixerZonesRow",
     {"test:MixerZonesDragPreviewCommit.AWithinGroupDropCommitsTheOrderTheLastDragEventShowed",
      "test:MixerZonesDragPreviewCommit.ACrossGroupDropCommitsTheZoneAndSlotTheLastDragEventShowed"}},
    {"TimelineRulerComponent",
     {"test:TimelineRulerMarkerDragPreviewCommit.ASnappedMarkerDropWritesTheBeatTheLastDragEventDrew"}},
    {"CardLayoutOutline", {kOnCardRows}},
    {"CardLayoutAddRow", {kOnCardRows}},
    {"CardLayoutGroupHandle", {"test:OnCardGroupMoveEditor.WhatTheDragShowsIsWhatTheDropWrites"}},
    {"DrumMachineComponent",
     {"test:DrumMachineEdgeDragTest.DraggingPreviewsTheGhostsAndCommitsExactlyThePreviewAsOneUndoStep",
      "test:DrumMachineLinkTest.AHitDragMovesItsBarAndReleaseCommitsWhatBothShowed"}},
    {"DrumHitLane",
     {"test:DrumMachineLanesTest.ADragAcrossAnyLaneSetsARampAsOneUndoStepAndCommitsWhatItPreviewed",
      "test:DrumMachineLinkTest.ALaneDragShowsOnTheGridBeforeReleaseInEveryLane"}},
    {"AudioClipEditorComponent",
     {"test:TimelinePanelAudioClipEditor.AFadeInDragInTheEditorChangesTheDocumentOnReleaseAsOneUndoStep",
      "test:AudioClipEditorSelection.ADragSelectsSnappedAndTheStripGrowsOnRelease"}},
    {"MixerInsertList",
     {"test:MixerInsertListReorderTests.ARealDragReordersAsOneUndoStepAndThePreviewIsWhatTheDropCommits"}},
    {"CardLayoutEditorGrip", {"test:CardLayoutEditorGripPreviewCommit.ADropCommitsTheRowOrderTheLastDragEventShowed"}},
    {"DockTabButton", {"test:ReorderDragPreviewCommit.ADockTabDropCommitsTheOrderTheLastDragEventShowed"}},
    {"MixerColumnHeader", {"test:ReorderDragPreviewCommit.AMixerColumnDropCommitsTheOrderTheLastDragEventShowed"}},
    {"MixerSendList", {"test:ReorderDragPreviewCommit.ASendRowDropCommitsTheOrderTheLastDragEventShowed"}},
    {"TimelineTrackHeaderComponent",
     {"test:ReorderDragPreviewCommit.ATrackRowDropCommitsTheOrderTheLastDragEventShowed"}},
    {"AutomationLaneHeaderComponent",
     {"test:AutomationLanesReorderPreviewCommit.ALaneHeaderDropCommitsTheOrderTheLastDragEventShowed"}},
    {"LaneControlChip",
     {"test:AutomationLanesReorderPreviewCommit.AControlChipDropCommitsTheOrderTheLastDragEventShowed"}},
    {"ModulatorRow",
     {"test:AutomationLanesReorderPreviewCommit.AModulatorRowDropCommitsTheOrderTheLastDragEventShowed"}},
    {"DragHandle", {"test:MacroPortConfigDialogTest.DraggingAcrossTwoRowsCommitsOnceOnReleaseWithTheFinalIndex"}},
    {"ControllerSurfaceCell", {"test:ControllerSurfaceComponentTest.MultiStepDragLandsExactlyOnOriginPlusDelta"}},
    // No preview/commit split.
    {"SaturationBrightnessField",
     {"exempt: the colour is written live through one selector change, the release only ends the drag"}},
    {"SamplerMapBlocks", {"exempt: the drag only moves which key sounds, there is no preview to commit"}},
    {"SamplerKeyStrip", {"exempt: the drag only moves which key sounds, there is no preview to commit"}},
    {"TakeHeader", {"test:TimelineTakeLanesTests.ALaneHeaderDropCommitsTheOrderTheLastDragEventShowed"}},
    {"HueBar", {"exempt: the hue is written live through one selector change, the release only ends the drag"}},
    {"SelectableChatText",
     {"exempt: a drag selects text as the text editor always did; a press on a name link only "
      "waits to see whether it becomes that selection"}},
    {"PointOverlay", {"exempt: a drag only draws the box; the release commits that same box, no second geometry"}},
    {"RangeSlider", {"exempt: a slider that writes its value live while it drags"}},
    {"SampleRegionHandle", {"exempt: the value is written live inside one open gesture, Esc writes it back"}},
    {"CardFader", {"exempt: a fader that writes its value live while it drags"}},
    {"CardXYPad", {"exempt: a pad that writes both values live inside one open gesture while it drags"}},
    {"CardStepper", {"exempt: the value is written live inside one open gesture, the release only closes it"}},
    {"CardKnobSlider", {"exempt: a knob that writes its value live while it drags"}},
    {"FineDragSlider", {"exempt: a slider that writes its value live while it drags"}},
    {"MixerFaderSlider", {"exempt: a fader that writes its value live while it drags"}},
    {"ModCurveRangeHandle", {"exempt: the range is written live inside one open gesture, the release only closes it"}},
    {"ModDotAmountBar", {"exempt: the amount is written live inside one open gesture, the release only closes it"}},
    {"ModulatorBand", {"exempt: the amount knob writes live inside one open gesture"}},
    {"EQCurveComponent", {"exempt: a band is written live inside one open gesture"}},
    {"MeterColourStopsEditor", {"exempt: the stop is written live, the committed change repeats the same value"}},
    {"BpmDragLabel", {"exempt: the tempo is written live while the label drags"}},
    {"FrameStrip", {"test:FrameStripDrag.AFrameLandsWhereTheDragLastShowedIt"}},
    {"HarmonicBars", {"exempt: each drag event sets the bars it passes; the release only closes the undo step"}},
    {"StepGridComponent", {"exempt: paints the cells live; the release only closes the undo step"}},
    {"EdgeResizeHandle", {"exempt: resizes the panel live, the release adds nothing"}},
    {"PanelResizeHandle", {"exempt: resizes the panel live, the release only stores the size already shown"}},
    {"GrabEdge", {"exempt: resizes the side pane live, the release only stores the width already shown"}},
    {"MixerSectionDivider", {"exempt: resizes the sections live, the release only stores the heights shown"}},
    {"MinimapComponent", {"exempt: scrolls the view, nothing to commit"}},
    {"CanvasEdgeScrollDriver",
     {"exempt: only listens to where the pointer is while another drag runs, it has none of its own"}},
    {"ControllerSurfaceComponent", {"exempt: a selection marquee, nothing to commit"}},
    {"TopBar", {"exempt: moves the help window, nothing to commit"}},
    {"CommandPaletteComponent", {"exempt: moves the search bar, the release only stores the position shown"}},
    {"GraphEditor",
     {"test:CardMoveDragPreviewCommit.AModuleCardLandsWhereTheDragShowedIt",
      "test:CardMoveDragPreviewCommit.AMacroCardLandsWhereTheDragShowedIt"}},
    {"ModuleComponent", {"test:CardMoveDragPreviewCommit.AModuleCardLandsWhereTheDragShowedIt"}},
    {"MacroCardComponent", {"test:CardMoveDragPreviewCommit.AMacroCardLandsWhereTheDragShowedIt"}},
    {"ModuleLibraryComponent", {"exempt: starts a drag-and-drop, the drop target owns the preview"}},
    {"SoundBrowserComponent", {"exempt: starts a drag-and-drop, the drop target owns the preview"}},
    {"AiCardDragSource", {"exempt: starts a drag-and-drop, the drop target owns the preview"}},
    {"StepGridTools", {"exempt: starts a drag-and-drop, the drop target owns the preview"}},
    {"DrawPenButton", {"exempt: a drag only cancels the press-and-hold timer"}},
    {"MetronomeButton", {"exempt: a drag only cancels the press-and-hold timer"}},
    {"ShapeDrawPenButton", {"exempt: a drag only cancels the press-and-hold timer"}},
    {"ColourPickerPopup", {"exempt: a listener on its sliders, whose value each slider writes; it commits nothing"}},
    {"ClipSizingButton", {"exempt: a drag only cancels the press-and-hold timer"}},
    {"SnapModeButton", {"exempt: a drag only cancels the press-and-hold timer"}},
    {"MixerColourDot", {"exempt: forwards the drag to MixerColumnHeader (guarded there)"}},
    {"HeaderChip", {"exempt: a drag moves nothing; the override only leaves a right press to the card's menu"}},
    {"PolarityChip", {"exempt: a drag moves nothing; the override only keeps a right press from lighting the chip"}},
    {"SwatchButton", {"exempt: forwards the drag to TimelineTrackHeaderComponent (guarded there)"}},
    {"ContextMenuForwardingLabel", {"exempt: forwards the drag to TimelineTrackHeaderComponent (guarded there)"}},
    {"DrumLaneScrollBar", {"exempt: a scroll bar; the drag scrolls the lanes, nothing to commit"}},
};

// A real preview/commit split with no guard that compares the two. Each needs one; the list may only shrink.
const std::vector<KnownGap> kKnownGaps = {};

// Every drag follows the view. A class is one of:
//   "follow:<Suite.Name>"      a registered test that parks the pointer at the edge and sees the view and the thing
//   move "follow-exempt: <reason>"  its drag cannot carry anything out of a view that scrolls
// A class with two drags that each scroll has a row for each.
struct Follows {
    const char* cls;
    const char* guard;
};

const char* const kValueInRange = "follow-exempt: sets a value inside a fixed range, nothing moves across a view";
const char* const kResizer = "follow-exempt: resizes a panel or pane, nothing is carried";
const char* const kForwarder = "follow-exempt: forwards the drag to its parent, whose entry decides";
const char* const kDragAndDrop = "follow-exempt: starts a drag-and-drop, the drop target scrolls";
const char* const kCanvasCards =
    "follow:CanvasEdgeScroll.ACardHeldAtTheRightEdgeScrollsTheCanvasAndKeepsTrackingUnderThePointer";

const std::vector<Follows> kFollow = {
    {"AiCardDragSource", kDragAndDrop},
    {"StepGridTools", kDragAndDrop},
    {"SamplerMapBlocks", "follow-exempt: the keyboard is a fixed strip, the drag never scrolls or zooms the view"},
    {"SamplerKeyStrip", "follow-exempt: the card's key strip is fixed, the drag never scrolls or zooms the view"},
    {"PointOverlay", "follow-exempt: a box drawn over the work area, which the wheel still scrolls and zooms; the box "
                     "is cut to the area"},
    {"SelectableChatText", "follow-exempt: a text selection inside one chat message, which is sized to its whole text"},
    {"TimelineClipLaneArea", "follow:TimelineClipLaneAutoScrollTimerTest.GatedOnDragAndEdgeZoneOnly"},
    {"PianoRollComponent",
     "follow:PianoRollAutoScrollTest.EachTickAdvancesTheViewAndReDerivesThePreviewFromTheLastPointer"},
    {"AutomationLaneEditor",
     "follow:AutomationLanesEdgeScroll.ADotHeldAtTheRightEdgeScrollsTheViewAndStaysUnderThePointer"},
    {"TimelineSectionStrip",
     "follow:TimelineSectionStripDragFollowTest.HoldingABlockAtTheRightEdgeScrollsTheViewAndTheDropFollows"},
    // Beat-axis drags on their own edge timer (UI/Timeline/EdgeScrollTimer.h).
    {"TimelineRulerComponent",
     "follow:TimelineRulerEdgeScroll.AMarkerHeldAtTheRightEdgeScrollsTheViewAndStaysUnderThePointer"},
    {"PianoRollVelocityLane",
     "follow:PianoRollVelocityLaneEdgeScroll.ARampHeldAtTheRightEdgeScrollsTheRollAndReachesTheNotesThatScrollIn"},
    {"DrumMachineComponent",
     "follow:DrumMachineEdgeScroll.AStrokeHeldAtTheRightEdgeScrollsTheGridAndPaintsTheCellsThatScrollIn"},
    {"DrumHitLane", "follow:DrumMachineEdgeScroll.ALaneRampHeldAtTheRightEdgeScrollsTheGridAndSetsTheHitsThatScrollIn"},
    {"AudioClipEditorComponent", "follow:AudioClipEditorView.AFadeDragHeldAtAnEdgeScrollsTheView"},
    {"AudioClipEditorComponent", "follow:AudioClipEditorSelection.ADragHeldAtAnEdgeScrollsTheViewAndSelectsOn"},
    {"ModuleComponent", kCanvasCards},
    {"MacroCardComponent", kCanvasCards},
    {"MorphMap", "follow-exempt: the dot is clamped inside a pad that is drawn whole"},
    {"SaturationBrightnessField", kValueInRange},
    {"HueBar", kValueInRange},
    {"RangeSlider", kValueInRange},
    {"SampleRegionHandle", kValueInRange},
    {"CardFader", kValueInRange},
    {"CardXYPad", "follow-exempt: the dot is clamped inside a pad that is drawn whole"},
    {"CardStepper", kValueInRange},
    {"CardKnobSlider", kValueInRange},
    {"FineDragSlider", kValueInRange},
    {"MixerFaderSlider", kValueInRange},
    {"ModCurveRangeHandle", kValueInRange},
    {"ModDotAmountBar", kValueInRange},
    {"ModulatorBand", kValueInRange},
    {"EQCurveComponent", kValueInRange},
    {"MeterColourStopsEditor", kValueInRange},
    {"BpmDragLabel", kValueInRange},
    {"EdgeResizeHandle", kResizer},
    {"PanelResizeHandle", kResizer},
    {"PolarityChip", "follow-exempt: a button on its control, a drag moves nothing"},
    {"GrabEdge", kResizer},
    {"MixerSectionDivider", kResizer},
    {"MinimapComponent", "follow-exempt: the drag is the scroll itself"},
    {"TopBar", "follow-exempt: moves the help window on screen"},
    {"CommandPaletteComponent", "follow-exempt: moves the search bar on screen"},
    {"DrawPenButton", "follow-exempt: a drag only cancels the press-and-hold timer"},
    {"MetronomeButton", "follow-exempt: a drag only cancels the press-and-hold timer"},
    {"ShapeDrawPenButton", "follow-exempt: a drag only cancels the press-and-hold timer"},
    {"HeaderChip", "follow-exempt: a button: a drag moves nothing, the override only ignores the right mouse button"},
    {"ColourPickerPopup", "follow-exempt: a listener on sliders, whose value is within their range"},
    {"ClipSizingButton", "follow-exempt: a drag only cancels the press-and-hold timer"},
    {"SnapModeButton", "follow-exempt: a drag only cancels the press-and-hold timer"},
    {"ModuleLibraryComponent", kDragAndDrop},
    {"SoundBrowserComponent", kDragAndDrop},
    {"CurveEditorComponent", "follow-exempt: a card on the canvas with no scroll or zoom of its own; the point clamps "
                             "to a range frozen for the drag"},
    {"FrameStrip", "follow:FrameStripDrag.AFrameHeldAtTheEdgeScrollsTheRowAndStaysUnderThePointer"},
    {"HarmonicBars", "follow-exempt: 32 bars drawn whole, a height inside a fixed range"},
    {"StepGridComponent", "follow-exempt: a fixed page, paging is explicit; a paint stroke cannot leave the page"},
    {"DockTabButton",
     "follow-exempt: a fixed-width tab strip with no overflow scroll; the drag only reorders within it"},
    {"MixerColourDot", kForwarder},
    {"SwatchButton", kForwarder},
    {"ContextMenuForwardingLabel", kForwarder},
    // Reorders in a scrolling list: the list follows a row held at its edge
    // (UI/Layout/ReorderDrag/ViewportDragScroll.h).
    {"TimelineTrackHeaderComponent",
     "follow:TimelineListDragFollow.ATrackRowHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"TakeHeader", "follow:TimelineListDragFollow.ATakeLaneHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"AutomationLaneHeaderComponent",
     "follow:TimelineListDragFollow.ALaneHeaderHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"ModulatorRow",
     "follow:TimelineListDragFollow.AModulatorRowHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"MixerInsertList",
     "follow:MixerListDragFollow.AnInsertRowHeldAtTheSectionEdgeScrollsTheSectionAndStaysUnderThePointer"},
    {"MixerSendList",
     "follow:MixerListDragFollow.ASendRowHeldAtTheSectionEdgeScrollsTheSectionAndStaysUnderThePointer"},
    {"MixerZonesRow", "follow:MixerListDragFollow.AZonesRowHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"MixerColumnHeader", "follow:MixerListDragFollow.AColumnHeldAtThePanelEdgeScrollsTheMixerAndStaysUnderThePointer"},
    {"DragHandle", "follow:DialogListDragFollow.APortRowHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"CardLayoutEditorGrip",
     "follow:DialogListDragFollow.ACardLayoutRowHeldAtTheListEdgeScrollsTheListAndStaysUnderThePointer"},
    {"NoteRangePicker",
     "follow:NoteRangePickerDragFollow.AnEdgeHeldAtTheStripsEndScrollsTheStripAndStaysOnTheKeyUnderThePointer"},
    {"LaneControlChip",
     "follow-exempt: a chip lands only on its own lane header or its tray, anywhere else it goes "
     "back (AutomationLanesControlChipsTest.AChipDroppedOnAnotherLaneOrDownTheListGoesBackAndChangesNothing)"},
    {"GraphEditor",
     "follow:CanvasEdgeScrollEveryDrag.TheCanvasScrollsAndTheGestureFollowsWhileThePointerIsHeldAtTheEdge"},
    {"CanvasEdgeScrollDriver",
     "follow-exempt: only listens to where the pointer is while another drag runs, it is the follow itself"},
    {"ControllerSurfaceComponent",
     "follow:ControllerSurfaceEdgeScroll.AMarqueeHeldAtTheRightEdgePansTheSurfaceAndSelectsWhatScrolledIn"},
    {"ControllerSurfaceCell",
     "follow:ControllerSurfaceEdgeScroll.ACellHeldAtTheRightEdgePansAndStaysUnderThePointerAndCommitsOnce"},
    {"CardLayoutOutline",
     "follow:OnCardEditorEdgeScroll.AControlHeldAtTheViewEdgeScrollsTheCanvasDownToTheHideAreaAndTheDropIsOneUndo"},
    {"CardLayoutAddRow",
     "follow:OnCardEditorEdgeScroll.ARowFromTheAddPanelHeldAtTheViewEdgeScrollsAndItsGhostFollowsDownTheCard"},
    {"CardLayoutGroupHandle", "follow:OnCardEditorEdgeScroll.AGroupHeldAtTheViewEdgeScrollsTheCanvasAndEscapeStopsIt"},
    {"DrumLaneScrollBar", "follow-exempt: it is the scroll bar, the drag itself moves the view"},
};

// A drag that can carry something out of a view that scrolls and does not follow yet. The list may only shrink: each
// one is built as a follow (a registered test) or moved to kFollow with an exemption.
const std::vector<KnownGap> kFollowGaps = {};
// What kFollowGaps holds today; it may only go down. Every drag now follows or is exempt, so it stays empty.
constexpr std::size_t kFollowGapCeiling = 0;

// ---------------------------------------------------------------------------------------------------------------------
// Scanning
// ---------------------------------------------------------------------------------------------------------------------

bool testIsRegistered(const std::string& fullName) {
    const auto* unit = ::testing::UnitTest::GetInstance();
    for (int s = 0; s < unit->total_test_suite_count(); ++s) {
        const auto* suite = unit->GetTestSuite(s);
        for (int t = 0; t < suite->total_test_count(); ++t)
            if (std::string(suite->name()) + "." + suite->GetTestInfo(t)->name() == fullName)
                return true;
    }
    return false;
}

bool fixtureHasEdgeGuard() {
    const auto fixture =
        juce::File(TESTS_ROOT_DIR).getChildFile("UI/Timeline/TimelineClipLane/TimelineClipLaneTestFixture.h");
    return fixture.loadFileAsString().contains("dragEdgeExpectingPreviewEqualsCommit");
}

// Empty when `guard` is real, else what is wrong with it.
std::string checkGuard(const std::string& guard) {
    const auto colon = guard.find(':');
    const auto kind = guard.substr(0, colon);
    const auto arg = colon == std::string::npos ? std::string() : guard.substr(colon + 1);
    if (kind == "clip-edge")
        return fixtureHasEdgeGuard() ? "" : "dragEdgeExpectingPreviewEqualsCommit is gone from the clip lane fixture";
    if (kind == "undo-glide") {
        for (const auto& entry : undo_glide_test::surfaces())
            if (arg == entry.name)
                return "";
        return "no undo glide surface is named '" + arg + "'";
    }
    if (kind == "point-markers") {
        const auto names = pointMarkerSurfaceNames();
        return std::find(names.begin(), names.end(), arg) != names.end() ? ""
                                                                         : "no point editor is named '" + arg + "'";
    }
    if (kind == "test")
        return testIsRegistered(arg) ? "" : "no test is named '" + arg + "'";
    if (kind == "exempt")
        return arg.size() > 12 ? "" : "an exemption needs a reason";
    return "unknown guard '" + guard + "'";
}

} // namespace

TEST(DragSurfaces, EveryMouseDragOverrideIsRegistered) {
    const auto found = classesOverridingMouseDrag();
    ASSERT_GT(found.size(), 40u) << "the scan found almost nothing: has the mouseDrag signature changed?";

    std::set<std::string> registered, gaps;
    for (const auto& entry : kRegistered) {
        EXPECT_TRUE(registered.insert(entry.cls).second) << entry.cls << " is registered twice";
        EXPECT_FALSE(entry.guards.empty()) << entry.cls << ": needs a guard or an exemption";
        for (const auto* guard : entry.guards) {
            const auto problem = checkGuard(guard);
            EXPECT_TRUE(problem.empty()) << entry.cls << ": " << problem;
        }
        if (!found.count(entry.cls))
            ADD_FAILURE() << "stale: " << entry.cls << " no longer overrides mouseDrag - remove it from kRegistered";
    }
    for (const auto& gap : kKnownGaps) {
        gaps.insert(gap.cls);
        EXPECT_EQ(registered.count(gap.cls), 0u)
            << "fixed - remove " << gap.cls << " from kKnownGaps (" << gap.ticket << ")";
        if (!found.count(gap.cls))
            ADD_FAILURE() << "stale: " << gap.cls << " no longer overrides mouseDrag - remove it from kKnownGaps";
    }
    for (const auto& [cls, file] : found)
        if (!registered.count(cls) && !gaps.count(cls))
            ADD_FAILURE() << "not registered: " << cls << " (" << file
                          << ") overrides mouseDrag - add it to kRegistered in DragSurfaceRegistryTests.cpp with "
                             "the guard that checks its preview against its commit, or an exemption with a reason";
}

TEST(DragSurfaces, EveryMouseDragSaysWhetherItFollowsTheView) {
    const auto found = classesOverridingMouseDrag();
    ASSERT_GT(found.size(), 40u) << "the scan found almost nothing: has the mouseDrag signature changed?";
    EXPECT_LE(kFollowGaps.size(), kFollowGapCeiling) << "kFollowGaps may only shrink: a new drag follows the view";

    std::set<std::string> named, gaps;
    std::set<std::pair<std::string, std::string>> rows;
    for (const auto& entry : kFollow) {
        named.insert(entry.cls);
        EXPECT_TRUE(rows.insert({entry.cls, entry.guard}).second) << entry.cls << " is named twice";
        const std::string guard = entry.guard;
        if (guard.rfind("follow:", 0) == 0)
            EXPECT_TRUE(testIsRegistered(guard.substr(7)))
                << entry.cls << ": no test is named '" << guard.substr(7) << "'";
        else if (guard.rfind("follow-exempt:", 0) == 0)
            EXPECT_GT(guard.size(), 26u) << entry.cls << ": an exemption needs a reason";
        else
            ADD_FAILURE() << entry.cls << ": unknown guard '" << guard << "'";
        if (!found.count(entry.cls))
            ADD_FAILURE() << "stale: " << entry.cls << " no longer overrides mouseDrag - remove it from kFollow";
    }
    for (const auto& gap : kFollowGaps) {
        EXPECT_TRUE(gaps.insert(gap.cls).second) << gap.cls << " is listed twice";
        EXPECT_EQ(named.count(gap.cls), 0u)
            << "fixed - remove " << gap.cls << " from kFollowGaps (" << gap.ticket << ")";
        if (!found.count(gap.cls))
            ADD_FAILURE() << "stale: " << gap.cls << " no longer overrides mouseDrag - remove it from kFollowGaps";
    }
    for (const auto& [cls, file] : found)
        if (!named.count(cls) && !gaps.count(cls))
            ADD_FAILURE() << "not named: " << cls << " (" << file
                          << ") overrides mouseDrag - add it to kFollow in DragSurfaceRegistryTests.cpp with the test "
                             "that proves its drag follows the view, or an exemption with a reason";
}

namespace {

// The body of the test `Suite.Name` in Tests/ (from its TEST line to the next one), or empty when none is found.
std::string testBody(const std::string& fullName) {
    const auto dot = fullName.find('.');
    const std::string suite = fullName.substr(0, dot), name = fullName.substr(dot + 1);
    const std::regex head("TEST(_F)?\\(\\s*" + suite + ",\\s*" + name + "\\s*\\)");
    for (const auto& file : juce::File(TESTS_ROOT_DIR).findChildFiles(juce::File::findFiles, true, "*.cpp")) {
        const auto text = file.loadFileAsString().toStdString();
        std::smatch m;
        if (!std::regex_search(text, m, head))
            continue;
        const auto start = (size_t)m.position(0);
        const auto next = text.find("\nTEST", start + 1);
        return text.substr(start, next == std::string::npos ? std::string::npos : next - start);
    }
    return {};
}

} // namespace

// Regression test for FRO1774: a press inside an edge zone scrolled before the pointer moved. Every follow test proves
// the rule as well: its body holds the still press through the shared helper (ViewportDragFollow.h), directly or
// through the list checklist, so a new follow test cannot leave it out.
TEST(DragSurfaces, EveryFollowTestProvesAPressInTheEdgeZoneHoldsStill) {
    int checked = 0;
    for (const auto& entry : kFollow) {
        const std::string guard = entry.guard;
        if (guard.rfind("follow:", 0) != 0)
            continue;
        const auto body = testBody(guard.substr(7));
        ASSERT_FALSE(body.empty()) << entry.cls << ": cannot find the source of " << guard.substr(7);
        ++checked;
        EXPECT_TRUE(body.find("expectPressInZoneHoldsStill") != std::string::npos ||
                    body.find("expectFollows(") != std::string::npos)
            << entry.cls << ": " << guard.substr(7)
            << " does not show that a press inside the edge zone held still scrolls nothing (call "
               "viewport_drag_follow::expectPressInZoneHoldsStill in it)";
    }
    EXPECT_GT(checked, 20) << "the scan found almost no follow tests";
}

// Regression test for FRO2083: with a real mouse a cable, a controller control and a list row went out of the window
// with the pointer while every follow test passed, because none of them dragged past the edge of the view. Every follow
// test now drags the pointer past the edge (and flicks there in one event) through the shared helper
// (ViewportDragFollow.h), directly or through the list checklist, so a new follow test cannot leave it out.
TEST(DragSurfaces, EveryFollowTestProvesAPointerPastTheWindowEdgeKeepsFollowing) {
    int checked = 0;
    for (const auto& entry : kFollow) {
        const std::string guard = entry.guard;
        if (guard.rfind("follow:", 0) != 0)
            continue;
        const auto body = testBody(guard.substr(7));
        ASSERT_FALSE(body.empty()) << entry.cls << ": cannot find the source of " << guard.substr(7);
        ++checked;
        EXPECT_TRUE(body.find("expectPastWindowFollows") != std::string::npos ||
                    body.find("expectFollows(") != std::string::npos)
            << entry.cls << ": " << guard.substr(7)
            << " does not show that a pointer dragged past the edge of the view (out of the window, as a real mouse "
               "can) keeps the view scrolling and the dragged thing inside it (call "
               "viewport_drag_follow::expectPastWindowFollows in it)";
    }
    EXPECT_GT(checked, 20) << "the scan found almost no follow tests";
}
