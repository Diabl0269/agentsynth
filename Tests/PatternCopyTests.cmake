# Copying a sequencer card's pattern into a timeline clip and back, kept out of Tests/CMakeLists.txt so it stays under the
# file-size cap: the conversions, then the cards' button and the clip's menu in the real window, and the lane's drags.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/PatternCopy/DrumPatternCopyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/PatternCopy/StepPatternCopyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentPutInSongTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentCopyToSequencerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/PutInSongButtonTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Timeline/TimelineClipLane/ClipSequencerLinkTests.cpp
)
