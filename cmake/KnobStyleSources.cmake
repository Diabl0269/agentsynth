# Knob styles (Settings > Appearance > Controls): the style model and the five painters, plus the Depth level model and what a card paints at each level (CardDepth) an icon tile (IconTileDepth) and a knob or fader cap (ControlDepth). In Core because
# AppLookAndFeel, whose rotary slider calls paintKnob, is compiled into Core.
target_sources(Core PRIVATE
    Source/UI/Theme/KnobStyle.h
    Source/UI/Theme/KnobStyle.cpp
    Source/UI/Theme/DepthLevel.h
    Source/UI/Theme/DepthLevel.cpp
    Source/UI/Theme/CardDepth.h
    Source/UI/Theme/CardDepth.cpp
    Source/UI/Theme/PopoverTheme.cpp
    Source/UI/Theme/IconTileDepth.h
    Source/UI/Theme/IconTileDepth.cpp
    Source/UI/Theme/ControlDepth.h
    Source/UI/Theme/ControlDepth.cpp
    Source/UI/Theme/ControlStyleOverride.h
    Source/UI/Theme/ControlStyleOverride.cpp
    Source/UI/Theme/AppLookAndFeel/KnobPainter.h
    Source/UI/Theme/AppLookAndFeel/KnobPainterInternal.h
    Source/UI/Theme/AppLookAndFeel/AppLookAndFeelKnobStyles.cpp
    Source/UI/Theme/AppLookAndFeel/AppLookAndFeelKnobStylesAnalog.cpp
    Source/UI/Theme/AppLookAndFeel/AppLookAndFeelKnobStylesChunky.cpp
)
