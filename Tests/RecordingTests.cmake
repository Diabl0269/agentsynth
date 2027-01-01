# Recording tests. MIDI: the recorder, its per-input filters and lanes, and the track field they read. Audio: each
# track's own input (the track field, the shared capture core, the engine's input recorder, the record flow that
# runs every armed audio track at once) and hearing the input live (Monitor). Render to audio track: the session options it drives and the command. Kept in
# their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/MidiRecorderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/PunchRecordingTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/PunchRollTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentPunchRecordTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/MidiRecorderLivePreviewTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/TimelineClipLane/LiveMidiTakeLayerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/TimelineClipLane/LiveSurfaceTrackColourTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/MidiRecorderInputFilterTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/CanvasMidiRecordingTests.cpp # a track recording a sequencer or the on-screen keyboard
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentCanvasMidiInputTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/MidiInputPickerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/TimelineDoc/TimelineDocTrackMidiInputTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/TimelineDoc/TimelineDocTrackAudioInputTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/TakeCaptureWriterTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/InputTakeRecorderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/RtMidiCollectorTests.cpp # the lock-free MIDI input collector
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/MidiClockGeneratorTests.cpp # MIDI clock out (docs/control/midi-clock.md)
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/MidiClockOutTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentAudioTakesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentAudioTakesLimitsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/TimelineDoc/TimelineDocTrackMonitorTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/TrackInputMonitoringTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/TrackInputMonitorClipTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/StemRenderOptionsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentRenderToAudioTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentRenderToAudioColdStartTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/RenderPreRollTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/RenderEdgeDeclickTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentMakeASoundTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentPeaksBackfillTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Chrome/RenderProgressDialogTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/TimelineRoutingPaneAudioInputTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/AudioInputMenuTrackSourceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/TimelineTrackHeaderMonitorTests.cpp
)
include(${CMAKE_CURRENT_LIST_DIR}/AudioSettingsTests.cmake) # Settings > Audio sections, the input layout store, inputs found by name
