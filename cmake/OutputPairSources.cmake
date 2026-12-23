# Output pairs (docs/mixer/output-pairs.md): the Core routing past Main (the strip's
# Output chip lives in MixerColumnMidiLearn.cpp). Included
# from MixerRowSources.cmake because CMakeLists.txt is at the file-size cap.
target_sources(Core PRIVATE
    Source/Mixer/OutputPair.h
    Source/Mixer/OutputPair.cpp
    Source/AudioEngine/DirectOutBus.h
    Source/AudioEngine/DirectOutBus.cpp
    Source/AudioEngine/AudioEngineOutputRouting.cpp
    Source/Modules/ChannelStripModuleOutput.cpp
)
