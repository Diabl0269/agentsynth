# Mixer units added alongside the lists' split: the shared Space-claiming button and the insert/send row
# helpers. Split out of AppUISources.cmake to keep that list under the file-size cap.
target_sources(AppUI PRIVATE
    Source/UI/Layout/SpaceClaimingButton.h
    Source/UI/Layout/SpaceClaimingButton.cpp
    Source/UI/Mixer/MixerColumnHeader.cpp
    Source/UI/Mixer/MixerInsertList/MixerInsertListDrag.cpp
    Source/UI/Mixer/MixerInsertList/MixerInsertListSelection.cpp
    Source/UI/Mixer/MixerRowWash.h
    Source/UI/Mixer/MixerRowWash.cpp
    Source/UI/Mixer/MixerPanelComponent/MixerPanelRowSelection.cpp
    Source/UI/Mixer/MixerHeader/PluginOffBadge.h
    Source/UI/Mixer/MixerHeader/PluginOffBadge.cpp
)
include(${CMAKE_CURRENT_LIST_DIR}/OutputPairSources.cmake)
