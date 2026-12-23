# The chord symbol style setting (docs/modules/sequencer-design.md#poly-sequencer-chords): its header and the
# Preferences row, appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/ModuleViews/StepGrid/ChordSymbolStyle.h
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabChordSymbolStyle.cpp
)
