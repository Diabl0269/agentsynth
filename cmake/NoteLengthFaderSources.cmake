# The note-division fader and knob with their S | T | D pickers (docs/layout/module-card.md), appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardWidgets/NoteLengthFader.h
    Source/UI/Graph/CardWidgets/NoteLengthFader.cpp
    Source/UI/Graph/CardWidgets/NoteLengthKnob.h
    Source/UI/Graph/CardWidgets/NoteLengthKnob.cpp
    Source/UI/Graph/CardWidgets/NoteLengthSteps.h
)
