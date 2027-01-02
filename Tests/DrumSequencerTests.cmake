# The Drum Sequencer tests, kept out of Tests/CMakeLists.txt so it stays under the file-size cap: the Density rule and
# its candidates, playback, the match with a drum clip, saved patterns, and the card (docs/modules/drum-sequencer.md);
# then the same rule on drum clips and the Drum Kit card's two knobs.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/DrumSequencer/DrumDensityTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/DrumSequencer/DrumSequencerPlaybackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/DrumSequencer/DrumSequencerControlTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/DrumSequencer/DrumSequencerClipMatchTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/DrumSequencer/DrumSequencerStateTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/DrumSequencer/DrumSequencerCardEditTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/DrumSequencer/DrumSequencerCardKitTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/DrumSequencer/DrumSequencerCardKeysTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/DrumClipAmountsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/TimelineMidiSource/TimelineMidiSourceDrumClipTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/DrumKitClipLinkTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/DrumKitClipKnobsTests.cpp
)
