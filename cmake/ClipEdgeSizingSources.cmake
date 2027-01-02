# Clip edge sizing (docs/timeline/clips.md): the sizing rule a clip edge drag previews and commits with, the clip
# lanes' drag-time half, and the edit-tool strip's Sizing field, plus the curve editors' Snap mode picker (the same
# menu-button pattern; AppUI because its test-mode probe comes from the automation lanes). Split out of the root and AppUI lists, both at the
# file-size cap.
target_sources(Core PRIVATE
    Source/Timeline/TimelineDoc/ClipEdgeSizing.cpp
    Source/Timeline/TimelineDoc/ClipEdgeSizing.h
    Source/Timeline/AudioClipProcess.cpp
    Source/Timeline/AudioClipProcess.h
    Source/Timeline/ZeroCrossing.cpp
    Source/Timeline/ZeroCrossing.h
)
target_sources(AppUI PRIVATE
    Source/UI/Timeline/ClipSizingButton.cpp
    Source/UI/Timeline/ClipSizingButton.h
    Source/UI/Chrome/ToolbarButton/SnapMode.h
    Source/UI/Chrome/ToolbarButton/SnapModeButton.h
    Source/UI/Chrome/ToolbarButton/SnapModeButton.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneSizing.cpp
    Source/MainComponent/MainComponentClipProcess.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcessPaint.cpp
    Source/UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h
    Source/UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.cpp
)
include(cmake/ClipFadeGainHandlesSources.cmake) # the fade and gain handles, in the same lane
include(cmake/MidiControllerSources.cmake)     # controller curves under a clip's notes
