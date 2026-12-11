# The fade in, fade out and gain handles of a selected audio clip (docs/timeline/clips.md, "Fade and gain handles"). Split
# out of AppUISources.cmake, which is at the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandlesPaint.cpp
)
include(cmake/AudioClipEditorSources.cmake) # the audio clip editor, which draws the same handles larger
