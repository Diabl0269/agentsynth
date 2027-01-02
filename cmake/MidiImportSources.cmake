# Bringing files onto the timeline: Import MIDI and the clip lanes' file drop. Split out of the root lists, which are at
# the file-size cap.
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentImportMidi.cpp
    Source/MainComponent/MainComponentMidiImport.h
    Source/MainComponent/MainComponentClipToSequencer.cpp # a clip copied onto a sequencer card
    Source/MainComponent/MainComponentSequencerClips.cpp # a sequencer's pattern put in the song
    Source/MainComponent/MainComponentSequencerClips.h
    Source/MainComponent/SequencerCardValues.h
    Source/UI/Layout/PatternDrag.h
    Source/UI/Timeline/TimelineClipLaneArea/ClipSequencerLink.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipSequencerLink.h
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFileDrop.cpp
)
