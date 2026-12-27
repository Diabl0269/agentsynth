# The audio clip editor a double-click on an audio clip opens (docs/timeline/clips.md, "The audio clip editor"), and the
# timeline panel's half of opening and closing it. Split out of AppUISources.cmake, which is at the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorComponent.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorCutFade.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorCutFade.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorHost.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorTools.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorNavigation.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorPaint.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorSelection.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorSelection.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorSelectionEdits.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorPartEdits.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorZeroSnap.cpp
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorStrip.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorStrip.cpp
    Source/UI/Timeline/RangeWash.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorSpan.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorSpan.cpp
    Source/UI/Timeline/SplitPreviewLine.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h
    Source/UI/Timeline/AudioClipEditor/AudioClipEditorViewport.cpp
    Source/UI/Timeline/AudioClipEditor/ClipPitchField.h
    Source/UI/Timeline/AudioClipEditor/ClipPitchField.cpp
    Source/UI/Timeline/TimelinePanelComponent/TimelinePanelAudioClipEditor.cpp
)
