# Project templates (docs/architecture/project-bundle.md): the template store, the Save as Template window and the
# MainComponent wiring. Chained from UndoHistorySources.cmake because CMakeLists.txt is at the file-size cap.
target_sources(Core PRIVATE
    Source/Project/ProjectTemplates.h
    Source/Project/ProjectTemplates.cpp
)
target_sources(AppUI PRIVATE
    Source/UI/Chrome/SaveTemplateDialog.h
    Source/UI/Chrome/SaveTemplateDialog.cpp
    Source/MainComponent/MainComponentProjectTemplates.h
    Source/MainComponent/MainComponentProjectTemplates.cpp
)
