# The Macros card's button widget (docs/layout/module-card-layout.md#the-button), appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardWidgets/CardButton.h
    Source/UI/Graph/CardWidgets/CardButton.cpp
)

# Writing a macro's designed face as one undo step (docs/macros/custom-module-design.md).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/MacroGroupController/MacroGroupControllerFace.cpp
    Source/UI/Graph/MacroGroupController/MacroGroupControllerCustomModule.cpp
    Source/UI/Graph/MacroGroupController/MacroGroupControllerQuickControls.cpp
)
