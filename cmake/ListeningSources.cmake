# Listening to mixer channels and finding where they clash (docs/architecture/channel-listening.md), part of Core. The
# test and harness targets link Core, so they need no list of their own.
target_sources(Core PRIVATE
    Source/AudioEngine/Listening/ListenTap.h
    Source/AudioEngine/Listening/ListenTap.cpp
    Source/AudioEngine/Listening/ClashDetector.h
    Source/AudioEngine/Listening/ClashDetector.cpp
    Source/AudioEngine/Listening/ClashPlace.h
    Source/AudioEngine/Listening/ClashPlaces.h
    Source/AudioEngine/Listening/ClashPlaces.cpp
    Source/AudioEngine/Listening/ClashScanResult.h
    Source/AudioEngine/Listening/ClashScanResult.cpp
    Source/Transport/ClashScanRunner.cpp
    Source/Transport/ClashScanRunner.h
    Source/Transport/ClashScanSession.cpp
    Source/Transport/ClashScanSession.h
    Source/AudioEngine/Listening/ChannelSpectrum.h
    Source/AudioEngine/Listening/ChannelSpectrum.cpp
    Source/AudioEngine/Listening/ChannelListener.h
    Source/AudioEngine/Listening/ListenHub.h
    Source/AudioEngine/Listening/ListenHub.cpp
    Source/AudioEngine/Listening/ListenPointLookup.h
    Source/AudioEngine/Listening/ListenPointLookup.cpp
    Source/Mixer/CompareChannels.h
    Source/Mixer/CompareChannels.cpp
)
