# Bringing files onto the timeline: Import MIDI and the clip lanes' file drop. Split out of the root lists, which are at
# the file-size cap.
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentImportMidi.cpp
    Source/MainComponent/MainComponentMidiImport.h
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFileDrop.cpp
)
