# Project templates: the store, a save that leaves the open project alone, and New from Template. Chained from
# CommandPaletteTests.cmake because Tests/CMakeLists.txt is at the file-size cap. Also the clips' audio following a
# project after a factory preset.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/ProjectTemplatesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentPresetAssetsTests.cpp
)
