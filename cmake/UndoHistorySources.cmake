# The Undo History panel (every recorded step, newest on top; a click jumps there) and its MainComponent wiring.
# Chained from ToastHostSources.cmake because CMakeLists.txt is at the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Chrome/UndoHistory/UndoHistoryPanel.h
    Source/UI/Chrome/UndoHistory/UndoHistoryPanel.cpp
    Source/UI/Chrome/UndoHistory/UndoHistoryRows.h
    Source/UI/Chrome/UndoHistory/UndoHistoryRows.cpp
    Source/MainComponent/MainComponentUndoHistory.h
)
include(cmake/ProjectTemplateSources.cmake) # project templates, chained for the same reason
