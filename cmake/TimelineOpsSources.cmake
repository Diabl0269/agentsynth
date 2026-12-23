# The timelineOps tools (validate, preview, apply): the op batch, the addInstrumentTrack field reader, and the
# setTempo / addMarker readers, the makeSection / placeSection ops, and the sections units (model ops, sync, file format, validator). Split out of the root list to keep CMakeLists.txt under the file-size cap.
target_sources(Core PRIVATE
    Source/Mixer/ChannelGainStaging/ChannelGainStaging.h
    Source/Mixer/ChannelGainStaging/ChannelGainStaging.cpp
    Source/Mixer/ChannelGainStaging/ChannelStagingRun.h
    Source/Mixer/ChannelGainStaging/ChannelStagingRun.cpp
    Source/Mixer/ChannelGainStaging/ChannelStagingController.h
    Source/Mixer/ChannelGainStaging/ChannelStagingController.cpp
    Source/Timeline/ClipResample.h
    Source/Timeline/InstrumentTrackOpReader.cpp
    Source/Timeline/InstrumentTrackOpReader.h
    Source/Timeline/TimelineOps.cpp
    Source/Timeline/TimelineOpsClear.cpp
    Source/Timeline/TimelineOpsClear.h
    Source/Timeline/TimelineOps.h
    Source/Timeline/TimelineOpsLaneRepair.cpp
    Source/Timeline/TimelineOpsLaneRepair.h
    Source/Timeline/TimelineOpsNotes.cpp
    Source/Timeline/TimelineOpsNotes.h
    Source/Timeline/TimelineOpsSections.cpp
    Source/Timeline/TimelineOpsSections.h
    Source/Timeline/TimelineOpsTempoMarkers.cpp
    Source/Timeline/TimelineOpsTempoMarkers.h
    Source/Timeline/TimelineDoc/SectionPalette.h
    Source/Timeline/TimelineDoc/TimelineDocSections.cpp
    Source/Timeline/TimelineDoc/TimelineDocSectionSync.cpp
    Source/Timeline/TimelineDoc/TimelineDocSectionVariations.cpp
    Source/Timeline/TimelineDoc/TimelineDocSectionSerialization.cpp
    Source/Timeline/TimelineValidatorSections.cpp
    Source/Timeline/TimelineValidatorSections.h
    Source/Timeline/TimelineDoc/TimelineDocFolders.cpp
    Source/Timeline/TimelineDoc/TimelineDocFreeze.cpp
    Source/Timeline/TrackFolders.h
    Source/Timeline/TakeComp.cpp
    Source/Timeline/TakeComp.h
    Source/Timeline/TimelineDoc/TimelineDocTakes.cpp
)
