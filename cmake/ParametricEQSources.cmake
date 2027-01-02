# The Parametric EQ: 24 band slots, their filter design (types, cut slopes) and rendering. Part of Core; its own
# list so the root file stays under the line cap.
target_sources(Core PRIVATE
    Source/Modules/FX/ParametricEQModule.h
    Source/Modules/FX/ParametricEQ/ParametricEQBandTypes.h
    Source/Modules/FX/ParametricEQ/ParametricEQDynamics.h
    Source/Modules/FX/ParametricEQ/ParametricEQDynamics.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQModuleDynamics.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQFilterDesign.h
    Source/Modules/FX/ParametricEQ/ParametricEQFilterDesign.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQModule.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQModuleProcess.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQPreview.h
    Source/Modules/FX/ParametricEQ/ParametricEQPreview.cpp
    Source/Modules/FX/ParametricEQ/ParametricEQSoloBank.h
    Source/Modules/FX/ParametricEQ/ParametricEQSuggest.h
    Source/Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h
    Source/Modules/FX/ParametricEQ/ParametricEQSuggest.cpp
    # Choosing the channel a band listens to.
    Source/Mixer/EqKeySource/EqKeySource.h
    Source/Mixer/EqKeySource/EqKeySource.cpp
)
