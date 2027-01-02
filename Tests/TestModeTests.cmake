# The in-app test mode's tests (docs/development/test-mode.md), kept in their own list so Tests/CMakeLists.txt stays
# under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeProtocolTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeLaunchTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeParentWatchTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeComponentsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeInputTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/PointerStateTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/PopupMenuPointerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeServerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeCommandsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeScreenFrameTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeCardStateTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeFeedVisualTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeLevelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeAudioDeviceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModeAudioPumpTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModePopWatchTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/TestModePresentedFrameTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/StandInMidiOutTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/SilentAudioDeviceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/SilentAudioEngineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/UiVerifyFixtureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/UiVerifyModDotFixtureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/UiVerifyLaneRowsFixtureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/UiVerifyPatchLanesFixtureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/UiVerifyCrossTrackLanesFixtureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Account/TestAccountStubTests.cpp
)
# Hidden automation windows, checked on the NSWindow itself, and the peer-destroyed-during-VBlank crash (macOS only).
if(APPLE)
    target_sources(Tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/AutomationHidingMacTests.mm)
    target_sources(Tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/TestMode/VBlankPeerDestroyedMacTests.mm)
endif()
