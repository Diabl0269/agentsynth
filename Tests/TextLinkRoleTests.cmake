# The shared chip and text button pill tests and the text button role guard, kept in their own list so Tests/CMakeLists.txt
# stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/SharedChipControlsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/TextLinkRoleGuardTests.cpp
)

target_sources(Tests PRIVATE UI/Theme/ButtonStylesTests.cpp)
