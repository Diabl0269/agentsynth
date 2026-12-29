# The Drum Kit card's pads area: the count stepper, the pad grid and the picked pad's controls. Split out of
# AppUISources.cmake to keep that list under the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSection.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSectionSound.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumKitPadsSectionKey.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadSoundMenu.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadSoundMenu.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadControls.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadControls.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadControlsGlide.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadControlsFollow.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadGridNotes.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadKeyRow.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadTargetMark.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadTargetMark.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadsCaption.h
    Source/UI/Layout/MarkFade.h
    Source/UI/Graph/AccentGlow.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadTargetCable.h
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadTargetCable.cpp
    Source/UI/Graph/ModuleComponent/DrumKitPads/PadTargetCableSetting.h
)
