# The bipolar mark tests (docs/layout/polarity-mark.md): what the mark paints, and the mark end to end on real cards;
# and a Macros controller's settings panel, where the polarity is set by name.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Theme/BipolarMarkPaintTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardBody/PolarityMarkTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/MacroControllerPanelTests.cpp
)
include(${CMAKE_CURRENT_SOURCE_DIR}/CardBodyFaceTests.cmake)
