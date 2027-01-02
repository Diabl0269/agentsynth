# The Drum Sequencer and what makes drum clips follow the Drum Kit's Density and Variation: the clip-to-events expansion it shares with the timeline, the Density rule and its candidates,
# and the module. Part of Core; its own list so the root file stays under the line cap.
target_sources(Core PRIVATE
    Source/Timeline/ClipNoteEvents.cpp
    Source/Timeline/ClipNoteEvents.h
    Source/Timeline/DrumCandidates.cpp
    Source/Timeline/DrumCandidates.h
    Source/Timeline/DrumDensity.cpp
    Source/Timeline/DrumDensity.h
    Source/Timeline/TimelineDoc/ClipVar.cpp
    Source/Timeline/TimelineDoc/ClipVar.h
    Source/Modules/DrumHitChooser.cpp
    Source/Modules/DrumHitChooser.h
    Source/Modules/DrumKit/DrumClipControls.h
    Source/AudioEngine/DrumKitClipLinks.cpp
    Source/AudioEngine/DrumKitClipLinks.h
    Source/Modules/DrumSequencer/DrumSequencerBank.cpp
    Source/Modules/DrumSequencer/DrumSequencerBank.h
    Source/Modules/DrumSequencer/DrumSequencerModule.cpp
    Source/Modules/DrumSequencer/DrumSequencerModule.h
    Source/Modules/DrumSequencer/DrumSequencerPlayer.cpp
    Source/Modules/DrumSequencer/DrumSequencerPlayer.h
)
