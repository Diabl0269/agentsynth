# Controller curves under a clip's notes (docs/timeline/controller-lanes.md): the curve edits, the clip write and
# the MIDI CC module, plus the piano roll's lane. Split out of the root and AppUI lists, both at the file-size cap.
target_sources(Core PRIVATE
    Source/Modules/MidiCcModule.h
    Source/Modules/TimelineControllerSender.h
    Source/Timeline/ControllerLanes.cpp
    Source/Timeline/ControllerLanes.h
    Source/Timeline/MidiControllers.h
    Source/Timeline/TimelineDoc/TimelineDocControllers.cpp
)
target_sources(AppUI PRIVATE
    Source/UI/PianoRoll/ControllerLane/PianoRollControllerLane.cpp
    Source/UI/PianoRoll/ControllerLane/PianoRollControllerLane.h
    Source/UI/PianoRoll/ControllerLane/ControllerLaneSet.cpp
    Source/UI/PianoRoll/ControllerLane/ControllerLaneSet.h
    Source/UI/PianoRoll/VelocityLane/PianoRollVelocityLaneRows.cpp
)
