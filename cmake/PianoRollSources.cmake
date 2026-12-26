# The piano roll's units. Split out of AppUISources.cmake to keep that list under the file-size cap; appended to
# APPUI_SOURCES.
list(APPEND APPUI_SOURCES
    Source/UI/PianoRoll/PianoRollComponent/PianoRollComponent.h
    Source/UI/PianoRoll/PianoRollComponent/PianoRollComponent.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollScaleAssist.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollHeaderOverflow.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollPainting.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollEditTools.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollAccessibility.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollAudition.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollClipboardAndKeys.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollGroove.cpp
    Source/UI/PianoRoll/GrooveFeelPanel.h
    Source/UI/PianoRoll/GrooveFeelPanel.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollMouse.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollVelocity.cpp
    Source/UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h
    Source/UI/PianoRoll/VelocityLane/PianoRollVelocityLane.cpp
    Source/UI/PianoRoll/VelocityLane/PianoRollVelocityLaneGestures.cpp
    Source/UI/PianoRoll/VelocityLane/PianoRollVelocityLanePainting.cpp
    Source/UI/PianoRoll/VelocityLane/VelocityLaneMath.h
    Source/UI/PianoRoll/VelocityLane/VelocityLaneMath.cpp
    Source/UI/PianoRoll/VelocityLane/VelocityLaneSlide.h
    Source/UI/PianoRoll/VelocityLane/VelocityLaneSlide.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollZoom.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollTestState.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollCopyDrag.cpp
    Source/UI/PianoRoll/NoteSelectionModel.h
    Source/UI/PianoRoll/PianoRollComponent/PianoRollMidiFunctions.cpp
    Source/UI/PianoRoll/NoteGlide.h
    Source/UI/PianoRoll/NoteGlide.cpp
    Source/UI/PianoRoll/NotePresence.h
    Source/UI/PianoRoll/NotePresence.cpp
)
