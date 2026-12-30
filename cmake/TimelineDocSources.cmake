# The timeline document's units (Core), split out of CMakeLists.txt for the 1,000-line file-size cap.
target_sources(Core PRIVATE
    Source/AudioEngine/TimelineAudition.cpp
    Source/AudioEngine/TimelineAudition.h
    Source/Timeline/DrumCellGrid.cpp
    Source/Timeline/DrumCellGrid.h
    Source/Timeline/TimelineDoc/TimelineDoc.h
    Source/Timeline/TimelineDoc/TimelineDocAutomation.cpp
    Source/Timeline/TimelineDoc/TimelineDocClips.cpp
    Source/Timeline/TimelineDoc/TimelineDocCore.cpp
    Source/Timeline/TimelineDoc/TimelineDocDrumStep.cpp
    Source/Timeline/TimelineDoc/TimelineDocInternal.h
    Source/Timeline/TimelineDoc/TimelineDocLinkedClips.cpp
    Source/Timeline/TimelineDoc/TimelineDocMarkers.cpp
    Source/Timeline/TimelineDoc/TimelineDocNotes.cpp
    Source/Timeline/TimelineDoc/TimelineDocRanges.cpp
    Source/Timeline/TimelineDoc/TimelineDocScaleSerialization.cpp
    Source/Timeline/TimelineDoc/TimelineDocSerialization.cpp
    Source/Timeline/TimelineDoc/TimelineDocHumTakeSerialization.cpp
    Source/Timeline/TimelineDoc/TimelineDocStretchOriginSerialization.cpp
    Source/Timeline/TimelineDoc/TimelineDocTracks.cpp
)
