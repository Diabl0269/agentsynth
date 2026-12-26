# Recording audio from each track's own input: the capture core shared with the Rec Tap, the engine's input
# recorder and input switch-on, and MainComponent's take list, and rendering a selection to an audio track. Split out of the root lists, both at the file-size cap.
target_sources(Core PRIVATE
    Source/Timeline/TakeCaptureWriter.cpp
    Source/Timeline/TakeCaptureWriter.h
    Source/Timeline/RenderEdgeDeclick.cpp
    Source/Timeline/RenderEdgeDeclick.h
    Source/Transport/RenderPreRoll.cpp
    Source/Transport/RenderPreRoll.h
    Source/AudioEngine/AudioEngineInputRecording.cpp
    Source/AudioEngine/InputTakeRecorder.cpp
    Source/AudioEngine/InputTakeRecorder.h
    Source/AudioEngine/DeviceInputEnable.cpp
    Source/AudioEngine/DeviceInputEnable.h
    Source/AudioEngine/AudioEngineTrackMonitoring.cpp
    Source/Timeline/TrackAudioInput.h
    Source/Timeline/TrackInputMonitor.h
    Source/Transport/MonitorGuardReports.h
)
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentAudioTakes.cpp
    Source/MainComponent/MainComponentRenderToAudio.cpp
    Source/MainComponent/MainComponentRenderToAudio.h
    Source/MainComponent/MainComponentMakeASound.h
    Source/MainComponent/MakeASoundSlices.cpp
    Source/MainComponent/MakeASoundSlices.h
    Source/MainComponent/MakeASoundSampler.cpp
    Source/MainComponent/MakeASoundSampler.h
    Source/UI/Timeline/MakeASoundPanel.cpp
    Source/UI/Timeline/MakeASoundPanel.h
    Source/MainComponent/MainComponentRenderToAudioFreeze.cpp
    Source/MainComponent/MainComponentRenderToAudioPlan.h
    Source/UI/Chrome/RenderProgressDialog.cpp
    Source/UI/Chrome/RenderProgressDialog.h
    Source/UI/Timeline/RenderSpan.h
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneRenderToAudio.cpp
    Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneMakeSound.cpp
    Source/UI/Timeline/TimelineClipLaneArea/ClipRenderDrop.cpp
    Source/MainComponent/MainComponentAudioInputSurface.cpp
    Source/MainComponent/MainComponentAudioInputSurface.h
    Source/UI/Timeline/TrackAudioInputSurface.h
    Source/UI/Timeline/TrackMonitorButton.cpp
    Source/UI/Timeline/TrackMonitorButton.h
    Source/UI/Timeline/TimelineRoutingPane/AudioInputMenu.cpp
    Source/UI/Timeline/TimelineRoutingPane/AudioInputMenu.h
    Source/UI/Timeline/TimelineRoutingPane/BluetoothMicNote.cpp
    Source/UI/Timeline/TimelineRoutingPane/BluetoothMicNote.h
    Source/UI/Timeline/TimelineRoutingPane/InputLevelMeter.cpp
    Source/UI/Timeline/TimelineRoutingPane/InputLevelMeter.h
    Source/UI/Timeline/TimelineRoutingPane/TimelineRoutingPaneAudioInput.cpp
)
include(${CMAKE_CURRENT_LIST_DIR}/AudioSettingsSources.cmake) # the Audio settings tab and its input layout store
include(${CMAKE_CURRENT_LIST_DIR}/MidiImportSources.cmake)
