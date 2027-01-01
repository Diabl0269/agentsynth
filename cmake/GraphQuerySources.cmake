# The shared per-pass graph lookups, the undo history's graph snapshot cache and the mixer model built on them
# (docs/architecture/graph-queries.md), added to Core outside the main list in CMakeLists.txt, which sits at the
# repository's file-size cap. The Poly voice-graph switch (docs/modules/modulation.md#the-poly-toggle) is a graph query
# plus its change, so it lives here too, and so does the lookup of the Pitch cable that feeds a voice chain.
target_sources(Core PRIVATE
    Source/AudioEngine/ConnectionIndex.h
    Source/AudioEngine/ConnectionIndex.cpp
    Source/AudioEngine/ModulationPortReading.h
    Source/AudioEngine/ModulationPortReading.cpp
    Source/AudioEngine/HeardVoiceSources.h
    Source/AudioEngine/HeardVoiceSources.cpp
    Source/AudioEngine/TrackCut.h
    Source/AudioEngine/TrackCut.cpp
    Source/AudioEngine/GraphSnapshotCache.h
    Source/AudioEngine/GraphSnapshotCache.cpp
    Source/AudioEngine/NodeUuidCache.h
    Source/AudioEngine/NodeUuidCache.cpp
    Source/MacroOwnerIndex.h
    Source/MacroOwnerIndex.cpp
    Source/Mixer/ChannelFlows/PolyVoiceGraph.h
    Source/Mixer/ChannelFlows/PolyVoiceGraph.cpp
    Source/Mixer/ChannelFlows/UpstreamPitchSource.h
    Source/Mixer/ChannelFlows/UpstreamPitchSource.cpp
    Source/Mixer/MixerModel/MixerModel.h
    Source/Mixer/StereoPanMode.h
    Source/Modules/ChannelStripModulePan.cpp
    Source/Modules/FrozenPlayback.cpp
    Source/AudioEngine/AudioEngineFrozenTracks.cpp
    Source/Mixer/FreezeChain.cpp
    Source/Mixer/FreezeChain.h
    Source/Modules/FrozenPlayback.h
    Source/Mixer/MixerModel/MixerModelInternal.h
    Source/Mixer/MixerModel/MixerModelColumns.cpp
    Source/Mixer/MixerModel/MixerModelGraphView.cpp
    Source/Mixer/MixerModel/MixerModelInserts.cpp
    Source/Mixer/MixerModel/MixerModelSends.cpp
    Source/Mixer/MixerSends/MixerBusHead.h
    Source/Mixer/MixerSends/MixerBusHead.cpp
)

# The multi-core render: the track cut above rendered as jobs on a real-time worker pool
# (docs/architecture/audio-engine.md#multi-core-render-track-workers).
target_sources(Core PRIVATE
    Source/AudioEngine/AudioEngineTrackWorkers.cpp
    Source/AudioEngine/TrackJobRunner.h
    Source/AudioEngine/TrackJobRunner.cpp
    Source/AudioEngine/TrackRenderPlan.h
    Source/AudioEngine/TrackRenderPlanSteps.h
    Source/AudioEngine/TrackRenderPlan.cpp
    Source/AudioEngine/TrackRenderPlanBuild.cpp
    Source/AudioEngine/RenderCores.h
    Source/AudioEngine/TrackWorkerRender.h
    Source/AudioEngine/TrackWorkerRender.cpp
)

# The live signal of the one cable being looked at (docs/architecture/audio-engine.md#cable-probe).
target_sources(Core PRIVATE
    Source/AudioEngine/CableProbe.h
    Source/AudioEngine/CableProbe.cpp
)
