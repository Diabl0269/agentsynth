# The clip-to-events expansion the timeline plays from. Part of Core; its own list so the root file stays under the cap.
target_sources(Core PRIVATE
    Source/Timeline/ClipNoteEvents.cpp
    Source/Timeline/ClipNoteEvents.h
)
