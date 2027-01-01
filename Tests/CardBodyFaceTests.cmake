# A card body on a plain host with a per-item parameter source (a macro face's plan and body), and the chip row
# over a card's picture.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardBody/CardBodyFaceSourceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardWidgets/CardIconToggleMouseTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/CardWidgets/PictureChipRowTests.cpp
)
