# The bipolar mark of a source whose polarity is a switch (docs/layout/polarity-mark.md): the fade, the card body's
# glue, the jack's sign, the chip on the control and the right-click "Bipolar" item. Appended to APPUI_SOURCES by CardXYPadSources.cmake.
list(APPEND APPUI_SOURCES
    Source/UI/Theme/BipolarMark.h
    Source/UI/Graph/CardBody/PolarityMarks.h
    Source/UI/Graph/CardBody/PolarityMarks.cpp
    Source/UI/Graph/CardBody/PolarityChip.h
    Source/UI/Graph/CardBody/PolarityChip.cpp
    Source/UI/Graph/CardBody/PolarityMenuItem.h
    Source/UI/Graph/CardBody/PolarityMenuItem.cpp
    Source/UI/Graph/ModuleComponent/PolarityJackMark.h
    Source/UI/Graph/ModuleComponent/PolarityJackMark.cpp
)
