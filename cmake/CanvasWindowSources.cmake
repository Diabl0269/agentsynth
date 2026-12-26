# The canvas in its own window: the controller and MainComponent's wiring of it. Split out of AppUISources.cmake, which
# is at the file-size cap.
target_sources(AppUI PRIVATE
    Source/MainComponent/MainComponentCanvasWindow.cpp
    Source/UI/Layout/CanvasWindow/CanvasWindowController.cpp
    Source/UI/Layout/CanvasWindow/CanvasWindowController.h
)

# The live scope beside the cable being looked at (docs/layout/cables.md#cable-scope).
target_sources(AppUI PRIVATE
    Source/UI/Graph/CableScope/CableScopeController.h
    Source/UI/Graph/CableScope/CableScopeController.cpp
    Source/UI/Graph/CableScope/CableScopePopup.h
    Source/UI/Graph/CableScope/CableScopePopup.cpp
)
