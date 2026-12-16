# The macro fold motion tests (docs/layout/macro-fold-motion.md), kept in their own list so Tests/CMakeLists.txt
# stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldTimelineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldPackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldNestedTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldDeepNestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldCableSlideTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/MacroFold/MacroFoldOpenNeighbourTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Macros/MacroContainer/CustomModuleDropTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/SnippetManager/SnippetManagerShareTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/SnippetManager/SnippetSoundsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/SnippetManager/SnippetSoundsBundleTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/SnippetSoundCardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Library/ModuleLibraryCustomModuleTests.cpp
)

# Macro-related AI tests (routing through macro ports, collapsed request context), chained here to keep
# Tests/CMakeLists.txt under the file-size cap.
include(${CMAKE_CURRENT_SOURCE_DIR}/AIContextTests.cmake)

# A Macros controller's (and an LFO's) bipolar mark on its control and jack.
include(${CMAKE_CURRENT_SOURCE_DIR}/PolarityMarkTests.cmake)

# A macro's designed face, its data and validator (docs/macros/custom-module-design.md); its snippet and undo tests
# sit in those suites' files.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Macros/MacroFaceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Macros/MacroFaceValidatorTests.cpp
)

# The assistant's custom module: the "module" request's gate, the service's plan, and the real host's one undo step
# (docs/ai/patch-format.md#the-module-request).
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/ModuleRequestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServiceProjectEditModuleTests.cpp
)
