# Moving and duplicating points from the keyboard (docs/layout/animation.md#motion-rules, docs/control/point-editing.md):
# the shared point model both point editors run on (PointEditing/: selection, box select, group move, clipboard, keys), the shared
# glide model, the hold's frame glue, the eased drawn offsets, the keyboard drags of the automation lane and
# the curve editor, where Cmd+D puts the copies, and the units that glide moved things back on undo and redo
# (RestoreWatch and the per-surface RestoreGlide files). Appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the
# file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Layout/KeyGlide/KeyGlide.h
    Source/UI/Layout/KeyGlide/KeyGlide.cpp
    Source/UI/Layout/KeyGlide/KeyGlideHost.h
    Source/UI/Layout/KeyGlide/KeyGlideHost.cpp
    Source/UI/Layout/KeyGlide/KeyHold.h
    Source/UI/Layout/KeyGlide/KeyHold.cpp
    Source/UI/Layout/KeyGlide/KeyedTween.h
    Source/UI/Layout/KeyGlide/KeyedTween.cpp
    Source/UI/Layout/KeyGlide/RestoredColourGlide.cpp
    Source/UI/Layout/KeyGlide/KeyedColourTween.h
    Source/UI/Layout/KeyGlide/KeyedPointTween.h
    Source/UI/Layout/KeyGlide/RestoreGlidingSlider.h
    Source/UI/Layout/KeyGlide/SliderValueGlide.h
    Source/UI/Layout/KeyGlide/SliderValueGlide.cpp
    Source/UI/Layout/KeyGlide/RestoredColourGlide.h
    Source/UI/ModuleViews/EQCurveGlide.cpp
    Source/UI/ModuleViews/EQCurveHoldState.h
    Source/UI/ModuleViews/EQCurveKeyGlide.cpp
    Source/UI/ModuleViews/EQCurveSelection.cpp
    Source/UI/ModuleViews/EqBandGlide.h
    Source/UI/ModuleViews/EqBandGlide.cpp
    Source/UI/Layout/PointEditing/PointSelectionModel.h
    Source/UI/Layout/PointEditing/PointSelectionModel.cpp
    Source/UI/Layout/PointEditing/PointGroupMove.h
    Source/UI/Layout/PointEditing/PointBoxSelect.h
    Source/UI/Layout/PointEditing/PointBoxSelect.cpp
    Source/UI/Layout/PointEditing/PointGroupMove.cpp
    Source/UI/Layout/PointEditing/PointScale.h
    Source/UI/Layout/PointEditing/PointScale.cpp
    Source/UI/Layout/PointEditing/SegmentBendDrag.h
    Source/UI/Layout/PointEditing/SegmentBendDrag.cpp
    Source/UI/Layout/PointEditing/LineMorph.h
    Source/UI/Layout/PointEditing/LineMorph.cpp
    Source/UI/Layout/PointEditing/DrawCountGlide.h
    Source/UI/Layout/PointEditing/DrawCountGlide.cpp
    Source/UI/Layout/PointerChip/DragReadout.h
    Source/UI/Layout/PointerChip/DragReadout.cpp
    Source/UI/Layout/PointerChip/PointerChip.h
    Source/UI/Layout/PointerChip/PointerChip.cpp
    Source/UI/Layout/PointerChip/PointerChipPlacement.h
    Source/UI/Layout/PointerChip/PointerChipPlacement.cpp
    Source/UI/Timeline/AutomationLaneEditorBendDrag.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorBoxSelect.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorScale.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorShown.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorReadOnly.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorReferenceLine.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorStateProbe.h
    Source/UI/ModuleViews/CurveEditor/CurveEditorStateProbe.cpp
    Source/UI/Layout/PointEditing/PointClipboard.h
    Source/UI/Layout/PointEditing/PointEditorKeys.h
    Source/UI/Layout/PointEditorDuplicate.h
    Source/UI/Layout/PointEditorDuplicate.cpp
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabDuplicatePoints.cpp
    Source/UI/Timeline/AutomationLaneEditorKeyGlide.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorKeyGlide.cpp
    Source/UI/ModuleViews/CurveEditor/CurveMarkerStyle.cpp
    Source/UI/ModuleViews/CurveEditor/PlayheadFollower.cpp
    Source/UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h
    Source/UI/Layout/KeyGlide/RestoreWatch.h
    Source/UI/ModuleViews/MorphMap/MorphMapRestoreGlide.cpp
    Source/UI/ModuleViews/CurveEditor/CurveEditorRestoreGlide.cpp
    Source/UI/Timeline/AutomationLaneEditorRestoreGlide.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneRestoreGlide.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneSectionGlide.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneDragGlide.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipColourGlide.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.cpp
)
