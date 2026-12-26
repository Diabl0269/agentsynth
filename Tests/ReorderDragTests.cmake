# The Edit Layout reorder-drag animator, session and viewport follower tests, and the lane grid's geometry and
# lane-cell reorder tests, kept in their own list so
# Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/ReorderDrag/ReorderDragAnimatorTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/ReorderDrag/ReorderDragSessionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/ReorderDrag/ViewportDragFollowerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardBody/CardBodyLaneGeometryTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardBody/DefaultLayouts/EnvelopeSyncOnTitleTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardLaneMoveTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardLaneDragTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardLaneSyncTravelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardLaneChromeGlideTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardDragMarksTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardLayoutEditor/OnCard/OnCardEditorEveryControlTests.cpp
)
