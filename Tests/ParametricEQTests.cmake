# The Parametric EQ (docs/modules/fx-modules.md#parametric-eq-module): engine, CV, audibility, the saved model
# the goldens of what the AI sees and the channel listening behind Compare (docs/architecture/channel-listening.md), kept in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQModuleTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQCVTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQAudibleTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQSavedModelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQResponseTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQHiddenSurfaceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQSuggestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQPreviewTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/FX/ParametricEQ/ParametricEQAuditionExportTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIStateMapper/AIStateMapperEqBandsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/ModuleComponentEqBandRowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/ModuleComponentEqChipOpenTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCurveBandsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCurveStackOrderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQDotNumberCentringTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQBandTypeGlyphSurfacesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQBandStripOffBandTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCurveShortcutTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCurveDeleteSelectionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQChipKeysTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCurveReadoutVisibilityTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQDotSizeTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQHintLineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCompare/EQCompareLabelsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCompare/EQCompareTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQCompare/EQCompareProjectTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQSuggest/EQSuggestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/EQSuggest/EQSuggestGraphTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Listening/ListenTapTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Listening/ChannelSpectrumTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Listening/ClashDetectorTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Listening/ChannelListenerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Listening/ListenPointTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Mixer/CompareChannelsTests.cpp
)
