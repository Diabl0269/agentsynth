# MainComponent's command table rows kept outside MainComponentCommandTable.cpp, appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/MainComponent/MainComponentFocusCommandRows.cpp
    Source/MainComponent/MainComponentTransportCommandRows.cpp
    Source/MainComponent/MainComponentViewSwapCommandRows.cpp
)
include(cmake/CommandPaletteSources.cmake)
include(cmake/SearchPillFieldSources.cmake)
include(cmake/StopButtonSources.cmake)
# How an op's effect inserts meet a new instrument track's default stages (docs/ai/timeline-ops.md#default-stages-and-inserts).
list(APPEND APPUI_SOURCES Source/MainComponent/MainComponentTrackDefaultStages.cpp)
