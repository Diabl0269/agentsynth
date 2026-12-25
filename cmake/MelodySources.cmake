# Hum-to-melody: the DSP (pitch tracking, note cutting, quantising; no document types) and the host operation behind
# the clip menu's Convert to melody. Included from cmake/SongKeySources.cmake because CMakeLists.txt is at the
# file-size cap.
target_sources(Core PRIVATE
    Source/Timeline/Melody/HumToMelody.cpp
    Source/Timeline/Melody/HumToMelody.h
    Source/Timeline/Melody/LiveHumFollower.cpp
    Source/Timeline/Melody/LiveHumFollower.h
    Source/Timeline/Melody/MelodyQuantize.cpp
    Source/Timeline/Melody/MelodyQuantize.h
    Source/Timeline/Melody/NoteCutter.cpp
    Source/Timeline/Melody/NoteCutter.h
    Source/Timeline/Melody/PitchTracker.cpp
    Source/Timeline/Melody/PitchTracker.h
    Source/Timeline/Melody/VoiceTakeMelody.cpp
    Source/Timeline/Melody/VoiceTakeMelody.h
)
list(APPEND APPUI_SOURCES
    Source/MainComponent/MainComponentConvertToMelody.cpp
    Source/MainComponent/MainComponentGivenMelody.cpp
    Source/MainComponent/MainComponentGivenMelody.h
)
# The live hum monitor: a MIDI track with a voice input plays an instrument from the voice.
target_sources(Core PRIVATE
    Source/AudioEngine/LiveHumMonitor.cpp
    Source/AudioEngine/LiveHumMonitor.h
    Source/Timeline/TrackInVoice.h
    Source/Transport/VoiceNoteTable.h
)
