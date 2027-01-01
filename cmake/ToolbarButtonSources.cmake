# The top bar's button (docs/layout/chrome.md#toolbar): its state and art, and the look-and-feel unit
# that paints it. In Core because AppLookAndFeel, whose drawToolbarButton paints it, is compiled there.
target_sources(Core PRIVATE
    Source/UI/Chrome/ToolbarButton/ToolbarButton.h
    Source/UI/Chrome/ToolbarButton/ToolbarButton.cpp
    Source/UI/Chrome/ToolbarButton/ToolbarButtonArt.cpp
    Source/UI/Chrome/ToolbarButton/ToolbarButtonNeutral.cpp
    Source/UI/Chrome/ToolbarButton/SideMenuMark.h
    Source/UI/Chrome/ToolbarButton/SideMenuMark.cpp
    Source/UI/Chrome/ToolbarButton/ToolbarMenuNotch.h
    Source/UI/Chrome/ToolbarButton/ToolbarMenuNotch.cpp
    Source/UI/Chrome/ToolbarButton/ToolbarAiSpark.h
    Source/UI/Chrome/ToolbarButton/ToolbarAiSpark.cpp
    Source/UI/Theme/AppLookAndFeel/AppLookAndFeelToolbarButton.cpp
    Source/UI/Theme/AppLookAndFeel/AppLookAndFeelNeutralButton.cpp
)

# The switch-styled toggle's painter, a second look-and-feel unit in Core (the root CMakeLists.txt is at its line cap).
target_sources(Core PRIVATE Source/UI/Theme/AppLookAndFeel/AppLookAndFeelSwitchToggle.cpp)

# The shared button styles (docs/layout/theming.md#buttons).
target_sources(Core PRIVATE Source/UI/Theme/ButtonStyles.h Source/UI/Theme/ButtonStyles.cpp
                            Source/UI/Theme/ControlEdge.h Source/UI/Theme/ControlEdge.cpp)
