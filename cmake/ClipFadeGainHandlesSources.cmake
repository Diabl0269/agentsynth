# The fade in and fade out handles and the volume line of a selected or hovered audio clip (docs/timeline/clip-fades.md). Split
# out of AppUISources.cmake, which is at the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesPaint.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesGlide.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesHover.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesCurve.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesPreview.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesShapes.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesGlideState.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipLoudMark.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipLoudMark.cpp
)
include(cmake/AudioClipEditorSources.cmake) # the audio clip editor, which draws the same handles larger
